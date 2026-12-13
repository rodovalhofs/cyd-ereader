#include "ui/EpubBook.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include <atomic>
#include <new>

#include "epub/BookCache.h"
#include "hal/SdFileSystem.h"
#include "store/BookFiles.h"
#include "ui/CoverThumb.h"
#include "ui/Strings.h"

namespace cyd::ui {
namespace {

// Workspace do EPUB (~10 KB): alocado uma vez, no 1º livro EPUB, e nunca liberado (não fragmenta o heap a cada
// livro). Uso exclusivo: a conversão em primeiro plano só começa com a tarefa parada (stopWorker).
epub::Workspace* s_ws = nullptr;

epub::Workspace* workspace() {
  if (!s_ws) s_ws = new (std::nothrow) epub::Workspace();
  return s_ws;
}

// Janela do inflate: 4 blocos de 8 KB independentes (cabem num heap fragmentado), só durante a conversão.
struct InflateWindow {
  inflate::Window w{};
  bool alloc() {
    for (size_t i = 0; i < inflate::kSegments; ++i) {
      w.seg[i] = static_cast<uint8_t*>(malloc(inflate::kSegmentSize));
      if (!w.seg[i]) {
        release();
        return false;
      }
    }
    return true;
  }
  void release() {
    for (auto& s : w.seg) {
      free(s);
      s = nullptr;
    }
  }
  ~InflateWindow() { release(); }
};

uint32_t clockMs() { return millis(); }

// ---- tarefa de preparação de capítulo (núcleo 0) ---------------------------------------------------------
class ChapterWorker {
 public:
  static constexpr uint32_t kStack = 8192;  // FatFs + VFS + conversão (o laço do Arduino também usa 8 KB)

  bool started() const { return task_ != nullptr; }
  bool ensureStarted() {
    if (task_) return true;
    return xTaskCreatePinnedToCore(&ChapterWorker::main, "capitulo", kStack, this, 1, &task_, 0) == pdPASS;
  }
  bool busy() const { return state_.load() != kIdle; }
  bool busyWith(store::BookId id, uint16_t ch) const {
    return busy() && jobId_ == id && jobChapter_ == ch;
  }
  // Agenda um capítulo (só com a tarefa ociosa).
  bool submit(hal::SdFileSystem& sd, store::BookId id, const char* path, uint16_t ch, bool images) {
    if (busy() || !ensureStarted()) return false;
    sd_ = &sd;
    jobId_ = id;
    jobChapter_ = ch;
    jobImages_ = images;
    strlcpy(path_, path, sizeof path_);
    cancel_.store(false);
    state_.store(kPending);
    xTaskNotifyGive(task_);
    return true;
  }
  // Espera a tarefa ficar ociosa (cancel: faz a conversão em andamento falhar já na próxima leitura).
  void wait(bool cancel) {
    if (cancel) cancel_.store(true);
    while (busy()) vTaskDelay(1);
    cancel_.store(false);
  }
  // Resultado da última preparação, para o laço registrar no log: a tarefa NÃO escreve na serial (uma linha
  // dela no meio de um "OTA ACK"/"PUT ACK" quebraria o protocolo do console).
  void reportIfAny() {
    if (!report_.load() || busy()) return;
    report_.store(false);
    if (rep_.noMemory) {
      log_w("capitulo %u: sem memoria para preparar antes da hora", unsigned(rep_.chapter));
      return;
    }
    log_i("capitulo %u preparado em segundo plano: status=%u %lu ms (pilha livre %u B)", unsigned(rep_.chapter),
          unsigned(rep_.status), (unsigned long)rep_.ms, unsigned(rep_.stackFree));
  }

 private:
  enum : int { kIdle = 0, kPending = 1, kRunning = 2 };

  static bool hook(void* self, uint32_t, bool) {
    auto* w = static_cast<ChapterWorker*>(self);
    if (w->cancel_.load()) return false;
    const uint32_t now = millis();
    if (now - w->lastYieldMs_ >= 20) {  // cede o núcleo 0 (IDLE0 e o cão de guarda das tarefas)
      vTaskDelay(1);
      w->lastYieldMs_ = millis();
    }
    return true;
  }

  void run() {
    const uint32_t t0 = millis();
    epub::Workspace* ws = workspace();
    epub::SpineItem item;
    if (!ws || epub::spineItemOf(*sd_, jobId_, jobChapter_, item) != Status::Ok) return;
    if (epub::chapterReady(*sd_, jobId_, jobChapter_, item, jobImages_)) return;
    std::unique_ptr<store::File> f = sd_->open(path_, store::OpenMode::Read);
    if (!f) return;
    InflateWindow win;
    if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 2 * inflate::kSegmentSize || !win.alloc()) {
      rep_ = Report{jobChapter_, Status::NoMemory, 0, 0, true};
      report_.store(true);
      return;
    }
    lastYieldMs_ = millis();
    epub::HookedFile hf(*f, &ChapterWorker::hook, this);
    const epub::ChapterResult r =
        epub::buildChapter(*sd_, jobId_, hf, jobChapter_, item, *ws, win.w, jobImages_, &clockMs);
    rep_ = Report{jobChapter_, r.status, millis() - t0, uint32_t(uxTaskGetStackHighWaterMark(nullptr)), false};
    report_.store(true);
  }

  static void main(void* p) {
    auto* w = static_cast<ChapterWorker*>(p);
    for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      if (w->state_.load() != kPending) continue;
      w->state_.store(kRunning);
      w->run();
      w->state_.store(kIdle);
    }
  }

  struct Report {
    uint16_t chapter;
    Status status;
    uint32_t ms;
    uint32_t stackFree;
    bool noMemory;
  };
  TaskHandle_t task_ = nullptr;
  Report rep_{};
  std::atomic<bool> report_{false};
  std::atomic<int> state_{kIdle};
  std::atomic<bool> cancel_{false};
  hal::SdFileSystem* sd_ = nullptr;
  store::BookId jobId_ = 0;
  uint16_t jobChapter_ = 0;
  bool jobImages_ = false;
  uint32_t lastYieldMs_ = 0;
  char path_[EpubBook::kPathMax] = {0};
};
ChapterWorker s_worker;

// Progresso da conversão em primeiro plano: posição de leitura no ZIP dentro da entrada do capítulo.
struct FgProgress {
  ProgressFn fn;
  void* ctx;
  uint32_t start, size;
  uint32_t lastMs;
  int lastPct;
};
bool fgHook(void* p, uint32_t pos, bool) {
  auto* g = static_cast<FgProgress*>(p);
  const uint32_t now = millis();
  // Fora do trecho do capítulo (diretório do ZIP, imagens): a barra não volta nem trava.
  if (!g->fn || pos < g->start || pos - g->start > g->size || now - g->lastMs < 120) return true;
  g->lastMs = now;
  int pct = 0;
  if (g->size > 0 && pos > g->start) pct = int(uint64_t(pos - g->start) * 100u / g->size);
  if (pct > 100) pct = 100;
  if (pct != g->lastPct) {
    g->lastPct = pct;
    g->fn(g->ctx, str::kPreparingChapter, pct);
  }
  return true;
}

const char* indexError(const epub::IndexResult& r) {
  switch (r.problem) {
    case epub::Problem::Drm: return str::kErrDrm;
    case epub::Problem::Io: return str::kErrReadSd;
    default: return str::kErrEpubInvalid;
  }
}

}  // namespace

bool EpubBook::workerBusy() const { return s_worker.busy(); }

void EpubBook::reserveEarly() {
  if (s_ws && s_worker.started()) return;
  const size_t before = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  // Segura o maior bloco: o allocator põe o Workspace e a pilha da tarefa nos blocos menores, se couberem.
  void* hold = nullptr;
  for (size_t sz = before; !hold && sz > 32 * 1024; sz -= 1024) hold = heap_caps_malloc(sz, MALLOC_CAP_8BIT);
  workspace();
  s_worker.ensureStarted();
  free(hold);
  // Não coube fora do maior bloco: aloca nele mesmo (ainda no boot, no começo do bloco).
  if (!s_ws) workspace();
  if (!s_worker.started()) s_worker.ensureStarted();
  log_i("epub: reservado no boot ws=%u tarefa=%d maior bloco %u -> %u B", unsigned(sizeof(epub::Workspace)),
        int(s_worker.started()), unsigned(before), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
}

bool EpubBook::chapterImageOnly() const {
  return flow_ && (flow_->header().flags & epub::kFlagImageOnly) != 0;
}

bool EpubBook::hasCoverImage() {
  if (!open_) return false;
  char path[store::kBookPathMax];
  store::bookCoverPath(id_, path);
  return sd_.exists(path);
}

Status EpubBook::anchorOffset(uint16_t ch, uint32_t fragment, uint32_t& off) {
  return epub::anchorOffset(sd_, id_, ch, fragment, off);
}

int32_t EpubBook::locateToc(uint16_t ch, uint32_t pos) {
  if (!open_) return -1;
  auto* a = static_cast<epub::Anchor*>(malloc(sizeof(epub::Anchor) * epub::kMaxAnchors));  // 2 KB, passageiro
  if (!a) return -1;
  uint16_t n = 0;
  if (epub::loadAnchors(sd_, id_, ch, a, epub::kMaxAnchors, n) != Status::Ok) n = 0;
  int32_t r = -1;
  char path[store::kBookPathMax];
  store::bookIndexPath(id_, path);
  std::unique_ptr<store::File> f = sd_.open(path, store::OpenMode::Read);
  if (f) {
    epub::BookIndex bi;
    epub::BookInfo info;
    if (bi.open(*f, info) == Status::Ok) r = epub::locateToc(bi, ch, pos, a, n);
  }
  free(a);
  return r;
}

bool EpubBook::tocTitle(int32_t idx, char* out, size_t cap) {
  if (idx < 0 || cap == 0) return false;
  struct Ctx {
    int32_t want, i;
    char* out;
    size_t cap;
    bool found;
  } c{idx, 0, out, cap, false};
  forEachToc(
      [](const epub::TocEntry& e, void* p) {
        auto* c = static_cast<Ctx*>(p);
        if (c->i++ != c->want) return true;
        strlcpy(c->out, e.title, c->cap);
        c->found = e.title[0] != 0;
        return false;
      },
      &c);
  return c.found;
}

void EpubBook::stopWorker(bool cancel) { s_worker.wait(cancel); }

Status EpubBook::open(const char* path, store::BookId id, ProgressFn fn, void* ctx, const char** errMsg) {
  close();
  const char* msg = nullptr;
  auto fail = [&](Status st, const char* m) {
    if (errMsg) *errMsg = m;
    close();
    return st;
  };
  if (strlen(path) >= sizeof path_) return fail(Status::Unsupported, str::kErrOpenFile);
  epub::Workspace* ws = workspace();
  win_ = static_cast<uint8_t*>(malloc(kFlowWindow));
  if (!ws || !win_) return fail(Status::NoMemory, str::kErrNoMemory);
  strlcpy(path_, path, sizeof path_);
  id_ = id;

  const uint32_t t0 = micros();
  Status st = epub::loadIndex(sd_, id_, info_);
  if (st != Status::Ok) {
    if (fn) fn(ctx, str::kPreparingBook, -1);
    std::unique_ptr<store::File> f = sd_.open(path_, store::OpenMode::Read);
    if (!f) return fail(Status::IoError, str::kErrOpenFile);
    InflateWindow win;
    if (!win.alloc()) return fail(Status::NoMemory, str::kErrNoMemory);
    bool created = false;
    const epub::IndexResult r = epub::ensureIndex(sd_, id_, *f, *ws, win.w, info_, created);
    if (r.status != Status::Ok) {
      log_w("epub: indice falhou status=%u problema=%u", unsigned(r.status), unsigned(r.problem));
      msg = indexError(r);
      return fail(r.problem == epub::Problem::Io ? Status::IoError : r.status, msg);
    }
    indexedNow_ = created;
    if (r.warnings) log_w("epub: indice com avisos 0x%02x", unsigned(r.warnings));
    // Miniatura da capa (só JPEG baseline): uma vez, logo depois de indexar; falha não impede a leitura.
    if (info_.coverType == epub::CoverType::Jpeg) {
      const Status ts = makeCoverThumb(sd_, id_, *f, info_, *ws, win.w);
      if (ts != Status::Ok) log_i("epub: sem miniatura da capa (status=%u)", unsigned(ts));
    }
  }
  indexUs_ = micros() - t0;
  if (info_.spineCount == 0) return fail(Status::Corrupt, str::kErrEpubInvalid);

  cum_ = static_cast<uint32_t*>(malloc((size_t(info_.spineCount) + 1) * sizeof(uint32_t)));
  if (!cum_) return fail(Status::NoMemory, str::kErrNoMemory);
  st = epub::spineSizes(sd_, id_, cum_ + 1, info_.spineCount);  // tamanhos em cum_[1..n], somados abaixo
  if (st != Status::Ok) return fail(st == Status::IoError ? st : Status::Corrupt, str::kErrReadSd);
  cum_[0] = 0;
  for (uint16_t i = 1; i <= info_.spineCount; ++i) cum_[i] += cum_[i - 1];
  open_ = true;
  log_i("epub: '%s' '%s' lingua=%s spine=%u sumario=%u capa=%u", info_.title, info_.author, info_.language,
        unsigned(info_.spineCount), unsigned(info_.tocCount), unsigned(info_.coverType));
  return Status::Ok;
}

void EpubBook::close() {
  stopWorker(true);
  flow_.reset();
  file_.reset();
  free(win_);
  win_ = nullptr;
  free(cum_);
  cum_ = nullptr;
  open_ = false;
  indexedNow_ = false;
  indexUs_ = 0;
  info_ = epub::BookInfo{};
  cur_ = 0;
  nextQueued_ = prevQueued_ = false;
}

Status EpubBook::prepare(uint16_t i, epub::ChapterIssue& issue, ProgressFn fn, void* ctx, uint32_t* convUs) {
  issue = epub::ChapterIssue::None;
  if (convUs) *convUs = 0;
  if (!open_ || i >= info_.spineCount) return Status::NotFound;
  if (s_worker.busyWith(id_, i)) {
    if (fn) fn(ctx, str::kPreparingChapter, -1);
    stopWorker(false);  // a tarefa já está neste capítulo: espera terminar
  } else if (s_worker.busy()) {
    stopWorker(true);  // outro capítulo: cancela (a memória e o Workspace são de uso exclusivo)
  }
  epub::SpineItem item;
  Status st = epub::spineItemOf(sd_, id_, i, item);
  if (st != Status::Ok) return st == Status::IoError ? st : Status::Corrupt;
  if (epub::chapterReady(sd_, id_, i, item, images_)) return Status::Ok;

  const uint32_t t0 = micros();
  epub::Workspace* ws = workspace();
  if (!ws) return Status::NoMemory;
  std::unique_ptr<store::File> f = sd_.open(path_, store::OpenMode::Read);
  if (!f) return Status::IoError;
  InflateWindow win;
  if (!win.alloc()) return Status::NoMemory;
  if (fn) fn(ctx, str::kPreparingChapter, 0);
  FgProgress prog{fn, ctx, item.entry.localOffset, item.entry.compressedSize, millis(), 0};
  epub::HookedFile hf(*f, &fgHook, &prog);
  const epub::ChapterResult r = epub::buildChapter(sd_, id_, hf, i, item, *ws, win.w, images_, &clockMs);
  if (convUs) *convUs = micros() - t0;
  issue = r.issue;
  if (r.status != Status::Ok) log_w("capitulo %u indisponivel: status=%u motivo=%u", unsigned(i), unsigned(r.status),
                                   unsigned(r.issue));
  return r.status;
}

Status EpubBook::chapterImages(epub::ChapterImage* out, uint16_t cap, uint16_t& n) {
  return epub::loadImages(sd_, id_, cur_, out, cap, n);
}

Status EpubBook::switchTo(uint16_t i) {
  flow_.reset();
  file_.reset();
  if (!open_ || i >= info_.spineCount) return Status::NotFound;
  char path[store::kBookPathMax];
  store::chapterFlowPath(id_, epub::kFlowVersion, i, path);
  file_ = sd_.open(path, store::OpenMode::Read);
  if (!file_) return Status::IoError;
  flow_.emplace(*file_, win_, kFlowWindow);
  const Status st = flow_->open();
  if (st != Status::Ok) {
    flow_.reset();
    file_.reset();
    return st;
  }
  cur_ = i;
  nextQueued_ = prevQueued_ = false;
  return Status::Ok;
}

uint16_t EpubBook::permille(flow::Offset pos) const {
  if (!open_ || !cum_ || !flow_) return 0;
  const uint32_t total = cum_[info_.spineCount];
  if (total == 0) return uint16_t(uint32_t(cur_) * 1000u / info_.spineCount);
  const uint32_t chBytes = cum_[cur_ + 1] - cum_[cur_];
  const uint32_t body = flow_->size() > epub::kFlowHeaderSize ? flow_->size() - epub::kFlowHeaderSize : 0;
  const uint32_t p = pos > epub::kFlowHeaderSize ? pos - epub::kFlowHeaderSize : 0;
  const uint64_t frac = body ? uint64_t(chBytes) * (p < body ? p : body) / body : 0;
  const uint64_t v = (uint64_t(cum_[cur_]) + frac) * 1000u / total;
  return v > 1000 ? 1000 : uint16_t(v);
}

void EpubBook::pausePrefetch() {
  stopWorker(true);
  nextQueued_ = prevQueued_ = false;
}

void EpubBook::prefetchTick() {
  s_worker.reportIfAny();
  if (!open_ || !flow_ || s_worker.busy()) return;
  if (!nextQueued_) {
    nextQueued_ = true;
    if (cur_ + 1 < info_.spineCount) s_worker.submit(sd_, id_, path_, uint16_t(cur_ + 1), images_);
    return;
  }
  if (!prevQueued_) {
    prevQueued_ = true;
    if (cur_ > 0) s_worker.submit(sd_, id_, path_, uint16_t(cur_ - 1), images_);
  }
}

Status EpubBook::forEachToc(bool (*visit)(const epub::TocEntry&, void*), void* ctx) {
  if (!open_) return Status::NotFound;
  char path[store::kBookPathMax];
  store::bookIndexPath(id_, path);
  std::unique_ptr<store::File> f = sd_.open(path, store::OpenMode::Read);
  if (!f) return Status::IoError;
  epub::BookIndex bi;
  epub::BookInfo info;
  const Status st = bi.open(*f, info);
  if (st != Status::Ok) return st;
  return bi.forEachToc(visit, ctx);
}

}  // namespace cyd::ui
