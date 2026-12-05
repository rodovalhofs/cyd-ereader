#include "ui/ReaderScreen.h"

#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

#include "hal/CydDisplay.h"
#include "hal/NvsStore.h"
#include "hal/SdFileSystem.h"
#include "library/FolderListing.h"
#include "reader/TapZone.h"
#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "text/Encoding.h"
#include "ui/ReadingFont.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

alignas(4) uint8_t s_flowBuf[ReaderScreen::kFlowBufBytes];
constexpr size_t kSampleBytes = 16384;  // amostra para codificação e modo de parágrafo (§10)
constexpr const char* kLastBookPath = "/.cyd/last.txt";

constexpr Rect kMenuBox{16, 44, 208, 236};
constexpr Rect kMenuBtns[4] = {
    {28, 84, 184, 42},
    {28, 132, 184, 42},
    {28, 180, 184, 42},
    {28, 228, 184, 42},
};
enum MenuItem : uint8_t { kMiContinue, kMiLibrary, kMiDiag, kMiSleep };

uint32_t usToMs(uint32_t us) { return (us + 500) / 1000; }

}  // namespace

ReaderScreen::ReaderScreen(UiContext& ctx) : ctx_(ctx), renderer_(ctx.display, ctx.readingFont) {}

void ReaderScreen::buildParams() {
  const store::Settings& s = ctx_.settings;
  params_.width = hal::CydDisplay::kW;
  params_.height = hal::CydDisplay::kH;
  params_.marginL = s.marginPx;
  params_.marginR = s.marginPx;
  params_.marginT = 8;
  params_.marginB = 0;
  params_.footerHeight = 22;
  params_.lineSpacingPct = s.lineSpacingPct;
  params_.indentPx = s.indentPx;
  params_.paragraphGapPx = 0;
  params_.justify = s.justify;
}

uint32_t ReaderScreen::offset() const { return session_ ? session_->position().offset : 0; }

Status ReaderScreen::open(const char* path, bool useOffset, uint32_t offset, const char** errMsg,
                          bool refuseProblem) {
  close();
  err_ = nullptr;
  auto fail = [&](Status st, const char* msg) {
    err_ = msg;
    if (errMsg) *errMsg = msg;
    session_.reset();
    flow_.reset();
    file_.reset();
    ctx_.nvs.clearBootGuard();
    log_w("abrir '%s' falhou: status=%u", path, unsigned(st));
    return st;
  };

  if (!ctx_.readingFont.loaded()) return fail(Status::NotFound, str::kErrFontMissing);
  if (library::formatFromName(path) != library::BookFormat::Txt) return fail(Status::Unsupported, str::kErrUnsupported);
  if (strlen(path) >= sizeof path_) return fail(Status::Unsupported, str::kErrOpenFile);

  file_ = ctx_.sd.open(path, store::OpenMode::Read);
  if (!file_) return fail(ctx_.sd.exists(path) ? Status::IoError : Status::NotFound, str::kErrOpenFile);
  const uint32_t size = file_->size();
  if (size == 0) return fail(Status::Empty, str::kErrEmptyFile);

  Status st = store::computeBookId(*file_, id_);
  if (st != Status::Ok) return fail(st, str::kErrReadSd);

  // Progresso salvo (posição e marca de livro problemático, RNF-08).
  store::BookProgress prog{};
  const bool haveProg = store::loadProgress(ctx_.sd, id_, prog) == Status::Ok;
  problem_ = haveProg && prog.problem;
  if (problem_ && refuseProblem) return fail(Status::Unsupported, str::kProblemText);

  store::BookMeta meta{};
  if (store::loadMeta(ctx_.sd, id_, meta) != Status::Ok ||
      meta.paragraphMode > uint8_t(flow::ParagraphMode::LinePerParagraph)) {
    // Sem meta.txt: detecta na amostra e grava (troca segura).
    uint8_t* sample = static_cast<uint8_t*>(malloc(kSampleBytes));
    size_t cap = kSampleBytes;
    if (!sample) {
      sample = s_flowBuf;  // sem bloco de 16 KB: amostra menor no buffer do fluxo (ainda livre)
      cap = sizeof s_flowBuf;
    }
    size_t n = 0;
    bool ioErr = !file_->seek(0);
    while (!ioErr && n < cap) {
      const int32_t r = file_->read(sample + n, cap - n);
      if (r < 0) ioErr = true;
      if (r <= 0) break;
      n += size_t(r);
    }
    if (!ioErr) {
      meta.encoding = text::detectEncoding(sample, n, n >= size);
      meta.paragraphMode = uint8_t(flow::detectParagraphMode(sample, n));
    }
    if (sample != s_flowBuf) free(sample);
    if (ioErr) return fail(Status::IoError, str::kErrReadSd);
    if (store::saveMeta(ctx_.sd, id_, meta) != Status::Ok) log_w("meta.txt nao gravado");
  }

  uint32_t startAt = useOffset ? offset : (haveProg ? prog.offset : 0);
  if (startAt >= size) startAt = 0;

  flow_.emplace(*file_, meta.encoding, flow::ParagraphMode(meta.paragraphMode), s_flowBuf, sizeof s_flowBuf);
  buildParams();
  session_.emplace(*flow_, ctx_.readingFont.metrics(), params_, hyph_);

  ctx_.nvs.setBootGuard(id_);  // RNF-08: se travar daqui em diante, o próximo boot não reabre este livro
  const uint32_t t0 = micros();
  st = session_->openAt(startAt);
  if (st != Status::Ok && st != Status::Empty && st != Status::IoError && startAt != 0) st = session_->openAt(0);
  const uint32_t layoutUs = micros() - t0;
  if (st == Status::Empty) return fail(st, str::kErrEmptyFile);
  if (st == Status::IoError) return fail(st, str::kErrReadSd);
  if (st != Status::Ok) return fail(st, str::kErrOpenFile);

  strcpy(path_, path);
  store::writeAtomically(ctx_.sd, kLastBookPath, reinterpret_cast<const uint8_t*>(path_), strlen(path_));
  saver_ = reader::ProgressSaver();
  menuOpen_ = false;
  renderCurrent(layoutUs);
  saver_.onPageShown(session_->position(), session_->permille(), millis());
  log_i("aberto '%s' enc=%u par=%u off=%lu", path_, unsigned(meta.encoding), unsigned(meta.paragraphMode),
        (unsigned long)session_->position().offset);
  return Status::Ok;
}

void ReaderScreen::close() {
  if (!session_) return;
  flushProgress();
  ctx_.nvs.clearBootGuard();
  session_.reset();
  flow_.reset();
  file_.reset();
  menuOpen_ = false;
  path_[0] = '\0';
}

void ReaderScreen::renderCurrent(uint32_t layoutUs) {
  const RenderTimes t = renderer_.render(session_->page(), *flow_, params_, session_->permille());
  ctx_.metrics.layoutMs.add(usToMs(layoutUs));
  ctx_.metrics.drawMs.add(usToMs(t.drawUs));
  ctx_.metrics.sendMs.add(usToMs(t.sendUs));
}

void ReaderScreen::redraw() {
  if (!session_) return;
  menuOpen_ = false;
  renderCurrent(0);
}

Status ReaderScreen::turn(bool forward, uint32_t tapMs) {
  const uint32_t t0 = micros();
  const Status st = forward ? session_->next() : session_->prev();
  const uint32_t layoutUs = micros() - t0;
  if (st == Status::End) return st;  // 1ª/última página: nada muda
  if (st != Status::Ok) return st;
  renderCurrent(layoutUs);
  ctx_.metrics.turn.add(millis() - tapMs);
  saver_.onPageShown(session_->position(), session_->permille(), millis());
  return Status::Ok;
}

Nav ReaderScreen::onTap(int16_t x, int16_t y, uint32_t tapMs) {
  if (!session_) return Nav::Library;
  if (menuOpen_) return menuTap(x, y);
  const reader::TapZone zone = reader::classifyTap(x, y, hal::CydDisplay::kW, hal::CydDisplay::kH);
  if (zone == reader::TapZone::Menu) {
    menuOpen_ = true;
    drawMenu();
    return Nav::None;
  }
  const Status st = turn(zone == reader::TapZone::Next, tapMs);
  if (st == Status::Ok || st == Status::End) return Nav::None;
  err_ = str::kErrReadSd;
  return Nav::CardError;
}

void ReaderScreen::drawMenu() {
  auto& g = ctx_.display.gfx();
  g.fillRoundRect(kMenuBox.x, kMenuBox.y, kMenuBox.w, kMenuBox.h, 8, color::kBg);
  g.drawRoundRect(kMenuBox.x, kMenuBox.y, kMenuBox.w, kMenuBox.h, 8, color::kFg);
  useUiFont(g);
  drawCentered(g, str::kMenuTitle, kMenuBox.y + 10);
  drawButton(g, kMenuBtns[kMiContinue], str::kMenuContinue);
  drawButton(g, kMenuBtns[kMiLibrary], str::kMenuLibrary);
  drawButton(g, kMenuBtns[kMiDiag], str::kMenuDiag);
  drawButton(g, kMenuBtns[kMiSleep], str::kMenuSleep);
}

Nav ReaderScreen::menuTap(int16_t x, int16_t y) {
  if (kMenuBtns[kMiLibrary].contains(x, y)) {
    close();
    return Nav::Library;
  }
  if (kMenuBtns[kMiDiag].contains(x, y)) {
    menuOpen_ = false;
    return Nav::Diagnostic;
  }
  if (kMenuBtns[kMiSleep].contains(x, y)) {
    menuOpen_ = false;
    return Nav::Sleep;
  }
  if (kMenuBtns[kMiContinue].contains(x, y) || !kMenuBox.contains(x, y)) redraw();
  return Nav::None;
}

void ReaderScreen::saveProgressNow() {
  const reader::Position p = saver_.pending();
  // problem_ preservado: gravar a posição não pode apagar a marca de livro problemático (RNF-08).
  store::BookProgress prog{p.chapter, p.offset, saver_.pendingPermille(), 0, problem_};
  if (store::saveProgress(ctx_.sd, id_, prog) == Status::Ok) {
    saver_.markSaved();
  } else {
    log_w("progresso nao gravado");
    saver_.markSaved();  // não insiste a cada laço; a próxima virada tenta de novo
  }
}

void ReaderScreen::tick(uint32_t nowMs) {
  if (session_ && saver_.due(nowMs)) saveProgressNow();
}

void ReaderScreen::flushProgress() {
  if (session_ && saver_.dirty()) saveProgressNow();
}

Status ReaderScreen::autoTurnStep() {
  if (!session_) return Status::NotFound;
  const uint32_t t0 = micros();
  Status st = session_->next();
  if (st == Status::End) st = session_->openAt(0);  // fim do livro: volta ao início (§16.7 item 8)
  const uint32_t layoutUs = micros() - t0;
  if (st != Status::Ok) return st;
  const uint32_t r0 = millis();
  renderCurrent(layoutUs);
  ctx_.metrics.turn.add(usToMs(layoutUs) + (millis() - r0));
  saver_.onPageShown(session_->position(), session_->permille(), millis());
  return Status::Ok;
}

}  // namespace cyd::ui
