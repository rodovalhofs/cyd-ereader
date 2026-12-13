#include "ui/ReaderScreen.h"

#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

#include <new>

#include "diag/ClipBox.h"
#include "hal/CydDisplay.h"
#include "hal/Feedback.h"
#include "hal/NvsStore.h"
#include "hal/SdFileSystem.h"
#include "layout/PageText.h"
#include "library/Catalog.h"
#include "library/FolderListing.h"
#include "perf_flags.h"
#include "reader/TapZone.h"
#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "store/ReadingSizes.h"
#include "text/Encoding.h"
#include "text/Utf8.h"
#include "ui/CoverThumb.h"
#include "ui/ReadingFont.h"
#include "ui/ReadingFonts.h"
#include "ui/SettingsScreen.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

constexpr bool kLegacy = kPerfLegacy;  // build A/B da issue #3: caminho da fase 1 (perf_flags.h)

alignas(4) uint8_t s_flowBuf[ReaderScreen::kFlowBufBytes];
// O BookId sai do começo do arquivo lido neste buffer: menor que o prefixo do hash mudaria o BookId (e o
// progresso salvo se perderia).
static_assert(ReaderScreen::kFlowBufBytes >= store::kBookIdPrefixBytes, "s_flowBuf menor que o prefixo do BookId");
#if !CYD_PERF_LEGACY
layout::PageText s_pageText;  // cache de texto da página atual (~3,3 KB estáticos; arquitetura §5.1)
#endif
constexpr size_t kSampleBytes = 16384;  // amostra para codificação e modo de parágrafo (§10)
constexpr const char* kLastBookPath = "/.cyd/last.txt";

// Menu de leitura (fase 2b): painel na metade de baixo (a página continua visível em cima, onde aparecem
// as mudanças de tamanho e de cores). Toque acima do painel (ou no cabeçalho dele) fecha o menu — por isso
// a fase 5 trocou o "Continuar" por "Marcar". Alvos >= 40x40 (RNF-12). Disposição igual no TXT e no EPUB
// (o Sumário fica desabilitado no TXT): os botões não mudam de lugar entre os formatos.
constexpr int16_t kSheetY = 80;  // múltiplo da faixa (40): a página acima é redesenhada só até aqui
constexpr Rect kSheet{0, kSheetY, 240, 320 - kSheetY};
constexpr Rect kSheetTitle{0, kSheetY, 240, 24};
constexpr int16_t kRow1 = 108, kRow2 = 150, kRow3 = 192, kRow4 = 234, kRow5 = 276;
constexpr Rect kBrightLabel{8, kRow1, 56, 40};
constexpr Rect kBrightSlider{64, kRow1, 168, 40};
constexpr Rect kRowSize{0, kRow2, 240, 40};
constexpr Rect kBtnSmaller{8, kRow2, 48, 40};
constexpr Rect kBtnBigger{116, kRow2, 48, 40};
constexpr Rect kBtnColors{168, kRow2, 64, 40};
constexpr Rect kBtnMark{8, kRow3, 108, 40};        // Marcar | Desmarcar (fase 5)
constexpr Rect kBtnBookmarks{124, kRow3, 108, 40};  // Marcadores
constexpr Rect kBtnToc{8, kRow4, 108, 40};          // Sumário (só EPUB)
constexpr Rect kBtnLibrary{124, kRow4, 108, 40};
constexpr Rect kBtnSettings{8, kRow5, 108, 40};  // Ajustes | Dormir ("Desligar" fica só no menu da biblioteca)
constexpr Rect kBtnSleep{124, kRow5, 108, 40};
// O menu abre sob o dedo: um toque duplo (ou repique) no terço central cairia no botão recém-desenhado.
constexpr uint32_t kMenuSettleMs = 300;
// Botões lado a lado com uma fonte só ("Marcadores" não cabe na normal em alguns temas).
bool markRowSmall(lgfx::LovyanGFX& g) {
  static const char* const k[3] = {str::kMenuMark, str::kMenuUnmark, str::kMenuBookmarks};
  return groupNeedsSmallFont(g, kBtnMark, k, 3);
}
constexpr uint32_t kCatalogDelayMs = 1000;  // o livro entra no catálogo (Recentes) com a página parada por 1 s

const char* colorsName(store::ReadingColors c) {
  switch (c) {
    case store::ReadingColors::Light: return str::kColorLight;
    case store::ReadingColors::Sepia: return str::kColorSepia;
    case store::ReadingColors::Dark: return str::kColorDark;
    case store::ReadingColors::Theme: break;
  }
  return str::kColorTheme;
}

uint32_t usToMs(uint32_t us) { return (us + 500) / 1000; }

}  // namespace

ReaderScreen::ReaderScreen(UiContext& ctx)
    : ctx_(ctx), renderer_(ctx.display, ctx.readingFont), epub_(ctx.sd), toc_(ctx, epub_), marks_(ctx) {
  renderer_.setOverlay(&ReaderScreen::onPageOverlay, this);
}

void ReaderScreen::buildParams() {
  const store::Settings& s = ctx_.settings;
  params_.width = hal::CydDisplay::kW;
  params_.height = hal::CydDisplay::kH;
  params_.marginL = s.marginPx;
  params_.marginR = s.marginPx;
  params_.marginT = 8;
  params_.marginB = 0;  // sem rodapé (0.4.0): o percentual fica no cabeçalho do menu de leitura
  params_.lineSpacingPct = s.lineSpacingPct;
  params_.indentPx = s.indentPx;
  params_.paragraphGapPx = 0;
  params_.justify = s.justify;
  if (illus_.any() && src_) illus_.fit(params_, *src_, ctx_.display.gfx());  // caixas dependem dos Params
}

void ReaderScreen::loadIllustrations() {
  illus_.load(epub_);
  if (illus_.any()) illus_.fit(params_, epub_.flow(), ctx_.display.gfx());
  params_.images = illus_.any() ? &illus_ : nullptr;
}

void ReaderScreen::onPageOverlay(void* self, const layout::Page& page, uint16_t maxY) {
  static_cast<ReaderScreen*>(self)->drawIllustrations(page, maxY);
}

// O PNG precisa de um bloco livre que a preparação do capítulo vizinho ocupa: ela é cancelada e recomeça depois.
void ReaderScreen::makeRoomForPng(bool png) {
  if (png && kind_ == Kind::Epub && epub_.workerBusy()) epub_.pausePrefetch();
}

void ReaderScreen::drawIllustrations(const layout::Page& page, uint16_t maxY) {
  if (!params_.images || !src_) return;
  makeRoomForPng(illus_.pngOn(page));
  illus_.draw(ctx_.display.gfx(), ctx_.sd, epub_.id(), *src_, page, params_, maxY, readingColors(ctx_.settings));
}

uint32_t ReaderScreen::offset() const { return session_ ? session_->position().offset : 0; }

Status ReaderScreen::open(const char* path, bool useOffset, reader::Position pos, const char** errMsg,
                          bool refuseProblem, OpenMode mode) {
  close();
  releaseThemeResources();  // a leitura não usa imagens do tema: a RAM dos ícones volta para o livro
  anchor_.onPageTurned();
  err_ = nullptr;
  bench_ = mode == OpenMode::Bench;
  openTimes_ = OpenTimes{};
  tocOpen_ = false;
  marksOpen_ = false;
  marks_.leave();
  overlayDirty_ = false;
  noticeUntilMs_ = 0;
#if !CYD_PERF_LEGACY
  s_pageText.invalidate();  // outro livro pode ter uma página com os mesmos deslocamentos
#endif
  const uint32_t tOpen = micros();
  const char* msg = nullptr;
  Status st = Status::Ok;
  const library::BookFormat fmt = library::formatFromName(path);
  if (!ctx_.readingFont.loaded()) {
    st = Status::NotFound;
    msg = str::kErrFontMissing;
  } else if (strlen(path) >= sizeof path_) {
    st = Status::Unsupported;
    msg = str::kErrOpenFile;
  } else if (fmt == library::BookFormat::Txt) {
    st = openTxt(path, useOffset, pos, refuseProblem, mode, msg);
  } else if (fmt == library::BookFormat::Epub) {
    st = openEpub(path, useOffset, pos, refuseProblem, msg);
  } else {
    st = Status::Unsupported;
    msg = str::kErrUnsupported;
  }
  if (st != Status::Ok) {
    err_ = msg;
    if (errMsg) *errMsg = msg;
    session_.reset();
    src_ = nullptr;
    flow_.reset();
    file_.reset();
    epub_.close();
    kind_ = Kind::None;
    ctx_.nvs.clearBootGuard();
    log_w("abrir '%s' falhou: status=%u", path, unsigned(st));
    return st;
  }

  strcpy(path_, path);
  saver_ = reader::ProgressSaver();
  turnGate_.reset();
  menuOpen_ = false;
  const bool writeLast = mode == OpenMode::Normal;  // bancada e restauração não mexem no last.txt
  if (kLegacy && writeLast) saveLastBook();  // fase 1: gravava antes da 1ª página
  overlayDirty_ = false;
  st = renderCurrent(openTimes_.first);
  if (st != Status::Ok) {
    path_[0] = '\0';
    err_ = str::kErrReadSd;
    if (errMsg) *errMsg = err_;
    close();
    return st;
  }
  drawNotice();
  if (!bench_) {
    pageShown();
    if (mode == OpenMode::Restore) saver_.markSaved();  // a posição é a que acabou de ser gravada
  }
  if (!kLegacy && writeLast) saveLastBook();  // depois da 1ª página: o usuário não espera por isso
  catalogPending_ = writeLast;  // Recentes: gravado no tick (página parada) ou ao fechar, nunca na abertura
  openTimes_.totalUs = micros() - tOpen;
  log_i("aberto '%s' cap=%u off=%lu", path_, unsigned(curPos().chapter), (unsigned long)curPos().offset);
  return Status::Ok;
}

// Começo do arquivo (4 KB) lido UMA vez em s_flowBuf: serve ao BookId (e, no TXT, à detecção de
// codificação/parágrafo e à 1ª janela do TxtFlow — issue #3).
static Status readPrefix(store::File& f, size_t& prefix) {
  const uint32_t size = f.size();
  const size_t want = size < sizeof s_flowBuf ? size : sizeof s_flowBuf;
  prefix = 0;
  if (!f.seek(0)) return Status::IoError;
  while (prefix < want) {
    const int32_t r = f.read(s_flowBuf + prefix, want - prefix);
    if (r < 0) return Status::IoError;
    if (r == 0) break;
    prefix += size_t(r);
  }
  return Status::Ok;
}

Status ReaderScreen::openTxt(const char* path, bool useOffset, reader::Position pos, bool refuseProblem,
                             OpenMode mode, const char*& msg) {
  (void)mode;
  kind_ = Kind::Txt;
  uint32_t t0 = micros();
  file_ = ctx_.sd.open(path, store::OpenMode::Read);
  if (!file_) {
    msg = str::kErrOpenFile;
    return ctx_.sd.exists(path) ? Status::IoError : Status::NotFound;
  }
  const uint32_t size = file_->size();
  if (size == 0) {
    msg = str::kErrEmptyFile;
    return Status::Empty;
  }
  size_t prefix = 0;
  Status st = Status::Ok;
  if (kLegacy) {
    st = store::computeBookId(*file_, id_);
  } else {
    st = readPrefix(*file_, prefix);
    if (st == Status::Ok) id_ = store::bookIdFromPrefix(s_flowBuf, prefix, size);
  }
  if (st != Status::Ok) {
    msg = str::kErrReadSd;
    return st;
  }
  openTimes_.idUs = micros() - t0;

  // Progresso salvo (posição e marca de livro problemático, RNF-08).
  t0 = micros();
  store::BookProgress prog{};
  const bool haveProg = store::loadProgress(ctx_.sd, id_, prog) == Status::Ok;
  problem_ = haveProg && prog.problem;
  if (problem_ && refuseProblem) {
    msg = str::kProblemText;
    return Status::Unsupported;
  }

  store::BookMeta meta{};
  const bool haveMeta = store::loadMeta(ctx_.sd, id_, meta) == Status::Ok &&
                        meta.paragraphMode <= uint8_t(flow::ParagraphMode::LinePerParagraph);
  openTimes_.progUs = micros() - t0;
  if (!haveMeta) {
    // Sem meta.txt: detecta na amostra e grava (troca segura).
    t0 = micros();
    uint8_t* sample = static_cast<uint8_t*>(malloc(kSampleBytes));
    size_t cap = kSampleBytes;
    if (!sample) {
      sample = s_flowBuf;  // sem bloco de 16 KB: amostra menor no buffer do fluxo (ainda livre)
      cap = sizeof s_flowBuf;
    }
    size_t n = 0;
    if (sample != s_flowBuf && prefix > 0) {
      memcpy(sample, s_flowBuf, prefix);  // o começo já lido não volta ao cartão
      n = prefix;
    } else if (sample == s_flowBuf) {
      n = prefix;
    }
    bool ioErr = n < cap && n < size && !file_->seek(n);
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
    if (ioErr) {
      msg = str::kErrReadSd;
      return Status::IoError;
    }
    if (store::saveMeta(ctx_.sd, id_, meta) != Status::Ok) log_w("meta.txt nao gravado");
    openTimes_.detectUs = micros() - t0;
  }
  // s_flowBuf continua com o começo do arquivo: a amostra sem malloc só usa o próprio prefixo (prefix é
  // min(tamanho, 4 KB) = toda a capacidade do buffer ou o arquivo inteiro).
  const size_t preloaded = kLegacy ? 0 : prefix;

  uint32_t startAt = useOffset ? pos.offset : (haveProg ? prog.offset : 0);
  if (startAt >= size) startAt = 0;

  flow_.emplace(*file_, meta.encoding, flow::ParagraphMode(meta.paragraphMode), s_flowBuf, sizeof s_flowBuf,
                preloaded);
  src_ = &*flow_;
  hyph_ = hyphen::LiangHyphenator(hyphen::patternsForLanguage("pt"));  // TXT não declara idioma: português
  buildParams();
  session_.emplace(*src_, ctx_.readingFont.metrics(), params_, hyph_);
  noteLayout();

  t0 = micros();
  ctx_.nvs.setBootGuard(id_);  // RNF-08: se travar daqui em diante, o próximo boot não reabre este livro
  openTimes_.guardUs = micros() - t0;
  TurnTimes& ft = openTimes_.first;
  t0 = micros();
  st = session_->openAt(startAt);
  if (st != Status::Ok && st != Status::Empty && st != Status::IoError && startAt != 0) st = session_->openAt(0);
  ft.layoutUs = micros() - t0;
  if (st == Status::Empty) msg = str::kErrEmptyFile;
  else if (st == Status::IoError) msg = str::kErrReadSd;
  else if (st != Status::Ok) msg = str::kErrOpenFile;
  if (st == Status::Ok)
    log_i("txt enc=%u par=%u", unsigned(meta.encoding), unsigned(meta.paragraphMode));
  return st;
}

Status ReaderScreen::openEpub(const char* path, bool useOffset, reader::Position pos, bool refuseProblem,
                              const char*& msg) {
  kind_ = Kind::Epub;
  uint32_t t0 = micros();
  {
    std::unique_ptr<store::File> f = ctx_.sd.open(path, store::OpenMode::Read);
    if (!f) {
      msg = str::kErrOpenFile;
      return ctx_.sd.exists(path) ? Status::IoError : Status::NotFound;
    }
    const uint32_t size = f->size();
    if (size == 0) {
      msg = str::kErrEmptyFile;
      return Status::Empty;
    }
    size_t prefix = 0;
    if (readPrefix(*f, prefix) != Status::Ok) {
      msg = str::kErrReadSd;
      return Status::IoError;
    }
    id_ = store::bookIdFromPrefix(s_flowBuf, prefix, size);
  }
  openTimes_.idUs = micros() - t0;

  t0 = micros();
  store::BookProgress prog{};
  const bool haveProg = store::loadProgress(ctx_.sd, id_, prog) == Status::Ok;
  problem_ = haveProg && prog.problem;
  if (problem_ && refuseProblem) {
    msg = str::kProblemText;
    return Status::Unsupported;
  }
  openTimes_.progUs = micros() - t0;

  // A guarda vem ANTES de analisar o ZIP: um EPUB malformado que derrube o firmware não é reaberto no boot.
  t0 = micros();
  ctx_.nvs.setBootGuard(id_);
  openTimes_.guardUs = micros() - t0;

  const char* emsg = nullptr;
  Status st = epub_.open(path, id_, &ReaderScreen::onProgress, this, &emsg);
  if (st != Status::Ok) {
    msg = emsg ? emsg : str::kErrEpubInvalid;
    return st;
  }
  openTimes_.indexUs = epub_.indexUs();
  const epub::BookInfo& info = epub_.info();
  hyph_ = hyphen::LiangHyphenator(hyphen::patternsForLanguage(info.language));  // sem padrões: idioma não suportado
  epub_.setIllustrations(ctx_.settings.illustrations);
  buildParams();
  noteLayout();

  // Posição: a pedida (bancada/restauração/retomada) ou a salva; offset só vale na mesma versão do fluxo.
  uint16_t ch = 0;
  uint32_t off = 0;
  if (useOffset) {
    ch = pos.chapter;
    off = pos.offset;
  } else if (haveProg) {
    ch = prog.chapter;
    off = prog.flowVersion == epub::kFlowVersion ? prog.offset : 0;
  }
  if (ch >= epub_.chapterCount()) {
    ch = 0;
    off = 0;
  }
  t0 = micros();
  uint32_t convUs = 0;
  st = enterChapter(ch, +1, false, off, &convUs);
  if (st == Status::End && ch > 0) st = enterChapter(ch - 1, -1, false, 0, &convUs);  // só há capítulos antes
  openTimes_.first.layoutUs = micros() - t0 - convUs;
  openTimes_.convUs = convUs;
  if (st == Status::End) msg = str::kErrNoChapters;
  else if (st == Status::NoMemory) msg = str::kErrNoMemory;
  else if (st != Status::Ok) msg = str::kErrReadSd;
  return st == Status::End ? Status::Corrupt : st;
}

// ---- EPUB: capítulos --------------------------------------------------------------------------------------
Status ReaderScreen::enterChapter(int ch, int dir, bool atEnd, flow::Offset off, uint32_t* convUs) {
  skipped_ = -1;
  skippedTooLarge_ = false;
  coverPage_ = false;
  const int n = epub_.chapterCount();
  for (; ch >= 0 && ch < n; ch += dir) {
    epub::ChapterIssue issue = epub::ChapterIssue::None;
    uint32_t cu = 0;
    Status st = epub_.prepare(uint16_t(ch), issue, &ReaderScreen::onProgress, this, &cu);
    if (convUs) *convUs += cu;
    if (st == Status::IoError || st == Status::NoMemory) return st;
    bool empty = false;
    if (st == Status::Ok) {
      session_.reset();  // a sessão referencia o fluxo do capítulo que vai ser fechado
      src_ = nullptr;
      illus_.clear();
      params_.images = nullptr;
#if !CYD_PERF_LEGACY
      s_pageText.invalidate();  // outro capítulo: os mesmos deslocamentos são outro texto
#endif
      st = epub_.switchTo(uint16_t(ch));
      if (st == Status::IoError) return st;
      if (st == Status::Ok) {
        empty = epub_.chapterEmpty();
        if (!empty) loadIllustrations();
        // Item só com imagem: no começo do livro é a capa (desenhada inteira no lugar do texto); fora dele, ou
        // sem cover.jpg, é a ilustração (se desenhável) ou é pulado como um capítulo vazio — nunca "[imagem]"
        // sozinho na página.
        bool cover = false;
        if (!empty && epub_.chapterImageOnly()) {
          cover = ch < 2 && epub_.hasCoverImage();
          if (!cover && !illus_.any()) empty = true;
        }
        if (!empty) {
          src_ = &epub_.flow();
          session_.emplace(*src_, ctx_.readingFont.metrics(), params_, hyph_);
          st = atEnd ? session_->openAtEnd() : session_->openAt(off);
          if (st != Status::Ok && st != Status::IoError && !atEnd && off != 0) st = session_->openAt(0);
          if (st == Status::Ok) {
            coverPage_ = cover;
            return Status::Ok;
          }
          if (st == Status::IoError) return st;
          if (st == Status::Empty) empty = true;
        }
      }
    }
    if (!empty && skipped_ < 0) {  // capítulo vazio é pulado em silêncio; indisponível gera o aviso
      skipped_ = int16_t(ch);
      skippedTooLarge_ = issue == epub::ChapterIssue::TooLarge;
    }
    off = 0;
  }
  return Status::End;
}

Status ReaderScreen::crossChapter(bool forward, TurnTimes& t) {
  const uint16_t old = epub_.chapter();
  if (forward ? old + 1 >= epub_.chapterCount() : old == 0) return Status::End;  // 1ª/última página do livro
  const flow::Offset oldStart = session_->page().start;
  uint32_t cu = 0;
  Status st = enterChapter(int(old) + (forward ? 1 : -1), forward ? 1 : -1, !forward, 0, &cu);
  t.convUs = cu;
  if (st == Status::Ok) {
    t.chapter = true;
    return Status::Ok;
  }
  // Nenhum capítulo nessa direção (ou erro): volta à página onde estava.
  const int16_t skipped = skipped_;
  const bool tooLarge = skippedTooLarge_;
  const Status rs = enterChapter(old, +1, false, oldStart, nullptr);
  skipped_ = skipped;
  skippedTooLarge_ = tooLarge;
  if (rs != Status::Ok) return rs == Status::End ? Status::IoError : rs;
  return st;
}

Status ReaderScreen::goToChapter(uint16_t ch, uint32_t fragment) {
  if (kind_ != Kind::Epub || !session_) return Status::NotFound;
  // Entrada com #id: a página começa na âncora (o título do capítulo), não no início do item do spine.
  flow::Offset off = 0;
  if (fragment != 0) {
    epub::ChapterIssue issue = epub::ChapterIssue::None;
    uint32_t a = 0;
    if (epub_.prepare(ch, issue, &ReaderScreen::onProgress, this, nullptr) == Status::Ok &&
        epub_.anchorOffset(ch, fragment, a) == Status::Ok)
      off = a;
  }
  return goToPosition(ch, off);
}

Status ReaderScreen::goToPosition(uint16_t ch, uint32_t off) {
  if (!session_) return Status::NotFound;
  Status st = Status::Ok;
  if (kind_ == Kind::Epub) {
    const uint16_t old = epub_.chapter();
    const flow::Offset oldStart = session_->page().start;
    if (ch >= epub_.chapterCount()) {
      ch = 0;
      off = 0;
    }
    st = enterChapter(ch, +1, false, off, nullptr);
    if (st == Status::End) {
      const int16_t skipped = skipped_;
      const bool tooLarge = skippedTooLarge_;
      st = enterChapter(old, +1, false, oldStart, nullptr);
      skipped_ = skipped;
      skippedTooLarge_ = tooLarge;
    }
  } else {
    st = session_->openAt(off < src_->size() ? off : 0);
    if (st != Status::Ok && st != Status::IoError) st = session_->openAt(0);
  }
  return showJump(st);
}

Status ReaderScreen::showJump(Status st) {
  if (st != Status::Ok) {
    err_ = str::kErrReadSd;
    return st;
  }
  anchor_.onPageTurned();
  TurnTimes t;
  overlayDirty_ = false;
  st = renderCurrent(t);
  if (st != Status::Ok) {
    err_ = str::kErrReadSd;
    return st;
  }
  drawNotice();
  if (!bench_) pageShown();
  return Status::Ok;
}

uint16_t ReaderScreen::bookPermille() const {
  if (!session_) return 0;
  if (kind_ == Kind::Epub) {
    if (session_->page().atEnd && epub_.chapter() + 1 >= epub_.chapterCount()) return 1000;
    return epub_.permille(session_->page().start);
  }
  return session_->permille();
}

uint8_t ReaderScreen::percentShown() const {
  if (!session_) return 0;
  bool atEnd = session_->page().atEnd;
  if (kind_ == Kind::Epub) atEnd = atEnd && epub_.chapter() + 1 >= epub_.chapterCount();
  return reader::footerPercent(bookPermille(), atEnd);
}

reader::Position ReaderScreen::curPos() const {
  if (!session_) return reader::Position{};
  return reader::Position{kind_ == Kind::Epub ? epub_.chapter() : uint16_t(0), session_->page().start};
}

reader::Position ReaderScreen::position() const { return curPos(); }

void ReaderScreen::pageShown() { saver_.onPageShown(curPos(), bookPermille(), millis()); }

void ReaderScreen::onProgress(void* self, const char* label, int pct) {
  static_cast<ReaderScreen*>(self)->drawProgress(label, pct);
}

// Tela de progresso (1ª abertura do EPUB, capítulo ainda não convertido): janela no meio da tela.
void ReaderScreen::drawProgress(const char* label, int pct) {
  constexpr Rect kBox{16, 104, 208, 112};
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  if (!overlayDirty_ || strcmp(progLabel_, label) != 0) {
    strlcpy(progLabel_, label, sizeof progLabel_);
    const Rect in = drawWindow(g, kBox, label);
    g.setFont(uiFontSmall());
    g.setTextColor(p.muted, p.panel);
    drawWrapped(g, str::kPreparingHint, in.x + 8, in.y + 8, in.w - 16, 1);
    overlayDirty_ = true;
  }
  const Rect bar{int16_t(kBox.x + 16), int16_t(kBox.y + kBox.h - 26), int16_t(kBox.w - 32), 12};
  g.drawRect(bar.x, bar.y, bar.w, bar.h, p.panelBorder);
  if (pct >= 0) {
    const int16_t w = int16_t((bar.w - 4) * (pct > 100 ? 100 : pct) / 100);
    g.fillRect(bar.x + 2, bar.y + 2, w, bar.h - 4, p.accent);
    g.fillRect(bar.x + 2 + w, bar.y + 2, bar.w - 4 - w, bar.h - 4, p.panel);
  }
  useUiFont(g);
}

// Aviso de capítulo pulado: faixa no alto da página por ~2,5 s (tick redesenha a faixa 0 depois).
void ReaderScreen::drawNotice() {
  if (skipped_ < 0 || kind_ != Kind::Epub) return;
  snprintf(notice_, sizeof notice_, skippedTooLarge_ ? str::kChapterTooLargeFmt : str::kChapterSkippedFmt,
           unsigned(skipped_ + 1));
  skipped_ = -1;
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  g.fillRoundRect(6, 4, 228, 30, 6, p.panel);
  g.drawRoundRect(6, 4, 228, 30, 6, p.panelBorder);
  g.setFont(uiFontSmall());
  g.setTextColor(p.fg, p.panel);
  drawClipped(g, notice_, 14, 11, 212);
  useUiFont(g);
  noticeUntilMs_ = millis() + 2500;
  if (noticeUntilMs_ == 0) noticeUntilMs_ = 1;
}

// last.txt (abrir o último livro no boot): só grava se mudou — reabrir o mesmo livro não escreve no cartão.
void ReaderScreen::saveLastBook() {
  const uint32_t t0 = micros();
  const size_t len = strlen(path_);
  bool same = false;
  if (!kLegacy) {
    char cur[kPathMax];
    size_t n = 0;
    same = store::readWithRecovery(ctx_.sd, kLastBookPath, reinterpret_cast<uint8_t*>(cur), sizeof cur, n) ==
               Status::Ok &&
           n == len && memcmp(cur, path_, len) == 0;
  }
  if (!same) store::writeAtomically(ctx_.sd, kLastBookPath, reinterpret_cast<const uint8_t*>(path_), len);
  openTimes_.lastUs = micros() - t0;
}

void ReaderScreen::close() {
  if (kind_ == Kind::None && !session_) return;
  flushProgress();  // no-op na bancada (o saver nunca fica sujo)
  if (catalogPending_) touchCatalogNow();
  ctx_.nvs.clearBootGuard();
  session_.reset();
  src_ = nullptr;
  illus_.clear();
  params_.images = nullptr;
  fullImage_ = -1;
  flow_.reset();
  file_.reset();
  epub_.close();  // para a tarefa de preparação (nada dela sobrevive ao livro) e libera a memória
  kind_ = Kind::None;
  tocOpen_ = false;
  marksOpen_ = false;
  marks_.leave();
  catalogPending_ = false;
  coverPage_ = false;
  overlayDirty_ = false;
  noticeUntilMs_ = 0;
#if !CYD_PERF_LEGACY
  s_pageText.invalidate();
#endif
  menuOpen_ = false;
  bench_ = false;
  path_[0] = '\0';
}

void ReaderScreen::drawCoverPage(lgfx::LovyanGFX& g, uint16_t maxY) {
  const int16_t h = int16_t(maxY < hal::CydDisplay::kH ? maxY : hal::CydDisplay::kH);
  // O recorte novo é a INTERSEÇÃO com o que a superfície já tem: no "shot" o sprite da captura só tem
  // memória na faixa recortada, e trocar o recorte pela tela inteira fazia o JPEG escrever fora da faixa
  // (heap corrompido, panic no SPI do SD). Ao terminar, o recorte anterior volta (não clearClipRect).
  diag::ClipBox prev{};
  g.getClipRect(&prev.x, &prev.y, &prev.w, &prev.h);
  const diag::ClipBox clip = diag::intersectClip(prev, diag::ClipBox{0, 0, hal::CydDisplay::kW, h});
  if (clip.empty()) return;
  g.setClipRect(clip.x, clip.y, clip.w, clip.h);
  g.fillRect(0, 0, hal::CydDisplay::kW, h, readingColors(ctx_.settings).bg);
  if (!drawCover(g, ctx_.sd, epub_.id(), 0, 0, hal::CydDisplay::kW, hal::CydDisplay::kH))
    log_w("capa: cover.jpg ilegivel");
  g.setClipRect(prev.x, prev.y, prev.w, prev.h);
}

Status ReaderScreen::renderCurrent(TurnTimes& t) {
  lastShownMs_ = millis();
  noticeUntilMs_ = 0;  // a página inteira é redesenhada: o aviso (se houver) some junto
  if (coverPage_) {
    const uint32_t t0 = micros();
    drawCoverPage(ctx_.display.gfx(), 0xFFFF);
    t.drawUs = micros() - t0;
    return Status::Ok;
  }
  renderer_.setColors(readingColors(ctx_.settings));
  const layout::Page& page = session_->page();
  const layout::PageText* text = nullptr;
#if !CYD_PERF_LEGACY
  // Página decodificada uma vez; as 8 faixas saem do cache (redraw reaproveita se a página é a mesma).
  if (!s_pageText.matches(page)) {
    const uint32_t t0 = micros();
    const Status st = layout::buildPageText(*src_, ctx_.readingFont.metrics(), params_, page, s_pageText);
    t.textUs = micros() - t0;
    if (st != Status::Ok) {
      // Erro de E/S: desenha o que der direto do fluxo (a tela não fica com o quadro anterior) e reporta.
      s_pageText.invalidate();
      renderer_.render(page, nullptr, *src_, params_);
      return st;
    }
  }
  text = &s_pageText;
#endif
  const RenderTimes r = renderer_.render(page, text, *src_, params_);
  t.drawUs = r.drawUs;
  t.sendUs = r.sendUs;
  ctx_.metrics.layoutMs.add(usToMs(t.layoutUs + t.textUs));  // t_layout inclui montar o cache da página
  ctx_.metrics.drawMs.add(usToMs(t.drawUs));
  ctx_.metrics.sendMs.add(usToMs(t.sendUs));
  return Status::Ok;
}

void ReaderScreen::drawCaptureBand(uint8_t k) {
  if (!session_) return;
  const layout::Page& page = session_->page();
  const layout::PageText* text = nullptr;
#if !CYD_PERF_LEGACY
  if (s_pageText.matches(page)) text = &s_pageText;
#endif
  if (tocOpen_) {  // sumário: tela inteira desenhada por gfx() (a captura recorta a faixa)
    toc_.draw();
    return;
  }
  if (marksOpen_) {  // marcadores: idem
    marks_.draw();
    return;
  }
  if (coverPage_) {  // capa: idem
    drawCoverPage(ctx_.display.gfx(), 0xFFFF);
    if (menuOpen_) drawMenu();
    return;
  }
  if (fullImage_ >= 0) {  // ilustração em tela cheia: idem
    makeRoomForPng(illus_.isPng(fullImage_));
    illus_.drawFull(ctx_.display.gfx(), ctx_.sd, epub_.id(), fullImage_, readingColors(ctx_.settings));
    return;
  }
  renderer_.setColors(readingColors(ctx_.settings));
  // A faixa da página vai para o sprite da faixa 0 (o mesmo buffer da captura); o menu, desenhado por
  // gfx() (sprite virtual da captura), cai por cima, recortado na mesma faixa.
  renderer_.drawBand(page, text, *src_, params_, k, ctx_.display.bandSprite(0));
  drawIllustrations(page, 0xFFFF);  // por gfx(), recortadas na faixa, como o menu
  if (menuOpen_) drawMenu();
}

void ReaderScreen::closeOverlays() {
  fullImage_ = -1;
  menuOpen_ = false;
  tocOpen_ = false;
  marksOpen_ = false;
  marks_.leave();
}

Status ReaderScreen::redraw() {
  if (!session_) return Status::NotFound;
  closeOverlays();
  overlayDirty_ = false;
  TurnTimes t;
  const Status st = renderCurrent(t);
  if (st != Status::Ok) err_ = str::kErrReadSd;
  return st;
}

Status ReaderScreen::step(bool forward, TurnTimes& t) {
  t = TurnTimes{};
  const uint32_t t0 = micros();
  Status st = forward ? session_->next() : session_->prev();
  if (st == Status::End && kind_ == Kind::Epub) st = crossChapter(forward, t);  // capítulo seguinte/anterior
  t.layoutUs = micros() - t0;
  if (st != Status::Ok) {
    if (overlayDirty_ && session_) {  // a tela de progresso cobriu a página e nada mudou: redesenha
      overlayDirty_ = false;
      TurnTimes r;
      renderCurrent(r);
      drawNotice();
    }
    return st;  // End (1ª/última página: nada muda) ou erro
  }
  overlayDirty_ = false;
  st = renderCurrent(t);
  if (st == Status::Ok) drawNotice();
  return st;
}

Status ReaderScreen::turn(bool forward, uint32_t tapMs) {
  TurnTimes t;
  const Status st = step(forward, t);
  if (st != Status::Ok) return st;
  ctx_.metrics.turn.add(millis() - tapMs);
  if (!bench_) pageShown();
  return Status::Ok;
}

Status ReaderScreen::benchTurn(bool forward, TurnTimes& out) {
  if (!session_) return Status::NotFound;
  // A bancada tem as próprias estatísticas (não mistura com o M-02 do toque) e não grava o progresso.
  const Status st = step(forward, out);
  if (kind_ == Kind::Epub) epub_.prefetchTick();  // como na leitura: a tarefa prepara o capítulo seguinte
  return st;
}

bool ReaderScreen::onHold(int16_t x, int16_t y) {
  if (!session_ || !params_.images || menuOpen_ || tocOpen_ || marksOpen_ || coverPage_ || fullImage_ >= 0)
    return false;
  const int k = illus_.hit(session_->page(), params_, x, y);
  if (k < 0) return false;
  fullImage_ = int16_t(k);
  makeRoomForPng(illus_.isPng(k));
  illus_.drawFull(ctx_.display.gfx(), ctx_.sd, epub_.id(), k, readingColors(ctx_.settings));
  return true;
}

Nav ReaderScreen::onTap(int16_t x, int16_t y, uint32_t tapMs) {
  if (!session_) return Nav::Library;
  if (fullImage_ >= 0) return redraw() == Status::Ok ? Nav::None : Nav::CardError;  // qualquer toque volta
  if (menuOpen_ && uint32_t(tapMs - menuOpenedMs_) < kMenuSettleMs) return Nav::None;
  const bool inMenu = tocOpen_ || marksOpen_ || menuOpen_;
  if (inMenu && ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Tap);  // na página, quem avisa é a virada
  if (tocOpen_) {
    const int r = toc_.onTap(x, y);
    if (r == TocView::kNone) return Nav::None;
    tocOpen_ = false;
    if (r == TocView::kClose) return redraw() == Status::Ok ? Nav::None : Nav::CardError;
    const Status st = goToChapter(toc_.spineOf(r), toc_.fragmentOf(r));
    return st == Status::Ok ? Nav::None : Nav::CardError;
  }
  if (marksOpen_) {
    const int r = marks_.onTap(x, y);
    if (r == BookmarkView::kNone) return Nav::None;
    if (r == BookmarkView::kClose) return redraw() == Status::Ok ? Nav::None : Nav::CardError;
    const store::Bookmark b = *marks_.at(r);  // cópia: a lista é liberada abaixo
    marksOpen_ = false;
    marks_.leave();
    return goToMark(b) == Status::Ok ? Nav::None : Nav::CardError;
  }
  if (menuOpen_) return menuTap(x, y);
  const reader::TapZone zone = reader::classifyTap(x, y, hal::CydDisplay::kW, hal::CydDisplay::kH);
  if (zone == reader::TapZone::Menu) {
    if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Tap);
    menuOpen_ = true;
    menuOpenedMs_ = tapMs;
    buildMenuHeader();
    menuMarked_ = pageMarked();
    drawMenu();
    return Nav::None;
  }
  // Repique que passou pela confirmação da soltura vira um 2º tap logo depois: descartado (issue #3).
  if (!turnGate_.admit(tapMs)) return Nav::None;
  const bool forward = zone == reader::TapZone::Next;
  const Status st = turn(forward, tapMs);
  if (st == Status::Ok) {
    anchor_.onPageTurned();
    if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Page);
  }
  // Última página: a tela "Fim do livro" (issue #25). Só aqui, depois do End: a virada normal não muda.
  if (st == Status::End && forward && !bench_) return Nav::BookEnd;
  if (st == Status::Ok || st == Status::End) return Nav::None;
  err_ = str::kErrReadSd;
  return Nav::CardError;
}

void ReaderScreen::noteLayout() {
  const store::Settings& s = ctx_.settings;
  layoutSig_.px = s.fontPx;
  layoutSig_.margin = s.marginPx;
  layoutSig_.spacing = s.lineSpacingPct;
  layoutSig_.indent = s.indentPx;
  layoutSig_.justify = s.justify;
  strlcpy(layoutSig_.font, ctx_.readingFont.path(), sizeof layoutSig_.font);
}

Status ReaderScreen::relayout(uint16_t maxY) {
  if (!session_ || !ctx_.readingFont.loaded()) return Status::NotFound;
  // A âncora é o início da página de quando o ajuste começou (não "anda" a cada A+/A-).
  const flow::Offset at = anchor_.anchorFor(session_->page().start);
  buildParams();
#if !CYD_PERF_LEGACY
  s_pageText.invalidate();  // mesmos deslocamentos, outras quebras de linha
#endif
  session_.emplace(*src_, ctx_.readingFont.metrics(), params_, hyph_);
  noteLayout();
  Status st = session_->openAt(at);
  if (st != Status::Ok && st != Status::IoError) st = session_->openAt(0);
  if (st != Status::Ok) {
    err_ = str::kErrReadSd;
    return st;
  }
  TurnTimes t;
  if (maxY == 0xFFFF) {
    st = renderCurrent(t);
  } else if (coverPage_) {
    drawCoverPage(ctx_.display.gfx(), maxY);
  } else {
    // Menu aberto: só a parte de cima da página (o painel fica). Mesmo caminho do renderCurrent, sem métricas.
    renderer_.setColors(readingColors(ctx_.settings));
    const layout::PageText* text = nullptr;
#if !CYD_PERF_LEGACY
    if (layout::buildPageText(*src_, ctx_.readingFont.metrics(), params_, session_->page(), s_pageText) ==
        Status::Ok)
      text = &s_pageText;
    else
      s_pageText.invalidate();
#endif
    renderer_.render(session_->page(), text, *src_, params_, maxY);
  }
  if (st != Status::Ok) err_ = str::kErrReadSd;
  if (!bench_ && st == Status::Ok) pageShown();
  return st;
}

Status ReaderScreen::applySettings() {
  if (!session_) return Status::NotFound;
  const store::Settings& s = ctx_.settings;
  const bool same = layoutSig_.px == s.fontPx && layoutSig_.margin == s.marginPx &&
                    layoutSig_.spacing == s.lineSpacingPct && layoutSig_.indent == s.indentPx &&
                    layoutSig_.justify == s.justify && strcmp(layoutSig_.font, ctx_.readingFont.path()) == 0;
  if (kind_ == Kind::Epub && s.illustrations != epub_.illustrations()) {
    // Ilustrações ligadas/desligadas: reabre o capítulo na mesma posição (o fluxo e os deslocamentos são os
    // mesmos). Ligadas, o capítulo pode ser reconvertido para extrair as imagens: nada aberto nele antes.
    const reader::Position p = curPos();
    epub_.setIllustrations(s.illustrations);
    closeOverlays();
    session_.reset();
    src_ = nullptr;
    illus_.clear();
    params_.images = nullptr;
    epub_.closeChapter();
    buildParams();
    noteLayout();
    Status st = enterChapter(p.chapter, +1, false, p.offset, nullptr);
    if (st == Status::End) st = enterChapter(p.chapter, -1, true, 0, nullptr);  // era só a ilustração, agora vazio
    return showJump(st);
  }
  return same ? redraw() : relayout();
}

Status ReaderScreen::changeFontSize(int dir) {
  store::Settings& s = ctx_.settings;
  const uint8_t prev = s.fontPx;
  const uint8_t next = store::stepReadingSize(prev, dir);
  if (next == prev) return Status::Ok;
  s.fontPx = next;
  if (applyReadingFont(ctx_) != Status::Ok) {  // não deveria acontecer (a embutida sempre existe)
    log_w("fonte: tamanho %u indisponivel", unsigned(next));
    s.fontPx = prev;
    applyReadingFont(ctx_);
  } else {
    ctx_.settingsDirty = true;
  }
  const Status st = relayout(kSheetY);
  if (st == Status::Ok && menuOpen_) {  // a página mudou de tamanho: o percentual do cabeçalho também
    buildMenuHeader();
    drawMenuTitle();
    // A página nova pode conter (ou não) um marcador: o rótulo do botão acompanha.
    const bool marked = pageMarked();
    if (marked != menuMarked_) {
      menuMarked_ = marked;
      drawMenuMark();
    }
  }
  return st;
}

void ReaderScreen::drawMenuBright() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  g.fillRect(kBrightLabel.x, kBrightLabel.y, kBrightLabel.w, kBrightLabel.h, p.panel);
  useUiFont(g, p.fg, p.panel);
  g.drawString(str::kMenuBrightness, kBrightLabel.x, kBrightLabel.y + (kBrightLabel.h - uiLineHeight()) / 2);
  drawSlider(g, kBrightSlider, ctx_.settings.autoBrightness ? ctx_.autoPct : ctx_.settings.brightness, p.panel);
}

void ReaderScreen::drawMenuSize() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  const uint8_t px = ctx_.settings.fontPx;
  g.fillRect(kRowSize.x, kRowSize.y, kRowSize.w, kRowSize.h, p.panel);
  drawButtonOn(g, kBtnSmaller, str::kFontDown, p.panel, store::stepReadingSize(px, -1) != px);
  drawButtonOn(g, kBtnBigger, str::kFontUp, p.panel, store::stepReadingSize(px, +1) != px);
  drawButtonOn(g, kBtnColors, colorsName(ctx_.settings.readingColors), p.panel);
  char buf[12];
  snprintf(buf, sizeof buf, str::kFontPxFmt, unsigned(px));
  useUiFont(g, p.fg, p.panel);
  g.setTextDatum(lgfx::textdatum_t::middle_center);
  g.drawString(buf, (kBtnSmaller.x + kBtnSmaller.w + kBtnBigger.x) / 2, kRow2 + 20);
  g.setTextDatum(lgfx::textdatum_t::top_left);
}

// Rótulo do capítulo (cabeçalho do menu, marcadores): a entrada do sumário em que a página está (sem sumário:
// "Cap. N" do spine). TXT: vazio. Lê o book.idx.
void ReaderScreen::chapterLabel(char* out, size_t cap) {
  if (cap == 0) return;
  out[0] = '\0';
  if (kind_ != Kind::Epub || !session_) return;
  if (epub_.info().tocCount > 0) {
    if (!epub_.tocTitle(epub_.locateToc(epub_.chapter(), session_->page().start), out, cap)) out[0] = '\0';
  } else {
    snprintf(out, cap, str::kChapterShortFmt, unsigned(epub_.chapter() + 1));
  }
}

// Cabeçalho do menu de leitura: o percentual do livro inteiro (antes no rodapé da página) e o capítulo (EPUB) ou
// o nome do arquivo (TXT). Sem relógio (0.7.0: a placa perde a hora sem energia e não tem cristal de 32 kHz,
// então a hora desviaria no sono). Montado ao abrir o menu. Sem barra de status na página: o texto fica com a
// tela inteira.
void ReaderScreen::buildMenuHeader() {
  const int n = snprintf(menuHead_, sizeof menuHead_, str::kPercentFmt, unsigned(percentShown()));
  if (!session_ || n <= 0 || size_t(n) >= sizeof menuHead_) return;
  char name[epub::kMaxTocTitle > 64 ? epub::kMaxTocTitle : 64];
  if (kind_ == Kind::Epub) {
    chapterLabel(name, sizeof name);
  } else {
    const char* slash = strrchr(path_, '/');
    library::stripBookExtension(slash ? slash + 1 : path_, name, sizeof name);
  }
  if (name[0]) snprintf(menuHead_ + n, sizeof menuHead_ - size_t(n), "%s%s", str::kMenuHeadSep, name);
}

void ReaderScreen::drawMenuTitle() {
  auto& g = ctx_.display.gfx();
  drawTitleBar(g, kSheetTitle, menuHead_[0] ? menuHead_ : str::kMenuTitle, nullptr);
  useUiFont(g);
}

void ReaderScreen::drawMenuMark() {
  auto& g = ctx_.display.gfx();
  drawButtonOn(g, kBtnMark, menuMarked_ ? str::kMenuUnmark : str::kMenuMark, pal().panel, true, menuMarked_,
               markRowSmall(g));
}

void ReaderScreen::drawMenu() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  g.fillRect(kSheet.x, kSheet.y, kSheet.w, kSheet.h, p.panel);
  drawMenuTitle();
  drawMenuBright();
  drawMenuSize();
  drawMenuMark();
  drawButtonOn(g, kBtnBookmarks, str::kMenuBookmarks, p.panel, true, false, markRowSmall(g));
  drawButtonOn(g, kBtnToc, str::kMenuToc, p.panel, kind_ == Kind::Epub);
  drawButtonOn(g, kBtnLibrary, str::kMenuLibraryShort, p.panel);
  drawButtonOn(g, kBtnSettings, str::kMenuSettings, p.panel);
  drawButtonOn(g, kBtnSleep, str::kMenuSleep, p.panel);
  useUiFont(g);
}

Nav ReaderScreen::closeMenu() {
  menuOpen_ = false;
  if (ctx_.settingsDirty) ctx_.changes |= chg::kSave;
  if (redraw() != Status::Ok) return Nav::CardError;
  return Nav::None;
}

Nav ReaderScreen::menuTap(int16_t x, int16_t y) {
  if (kind_ == Kind::Epub && kBtnToc.contains(x, y)) {
    menuOpen_ = false;
    if (ctx_.settingsDirty) ctx_.changes |= chg::kSave;
    tocOpen_ = true;
    if (toc_.enter(session_->page().start) != Status::Ok) {
      tocOpen_ = false;
      err_ = str::kErrReadSd;
      return Nav::CardError;
    }
    return Nav::None;
  }
  if (y < kRow1) return closeMenu();  // a página acima do painel ou o cabeçalho dele
  if (kBtnMark.contains(x, y)) {
    bool added = false;
    const Status st = toggleMark(added);
    if (st == Status::Ok) {
      menuMarked_ = added;
      drawMenuMark();
    } else if (st == Status::NoMemory) {  // lista cheia: avisa no cabeçalho até o menu fechar
      drawTitleBar(ctx_.display.gfx(), kSheetTitle, str::kBookmarksFull);
      useUiFont(ctx_.display.gfx());
    } else {
      log_w("marcador: falha ao gravar (status=%u)", unsigned(st));
    }
    return Nav::None;
  }
  if (kBtnBookmarks.contains(x, y)) {
    menuOpen_ = false;
    if (ctx_.settingsDirty) ctx_.changes |= chg::kSave;
    const Status st = marks_.enter(id_);
    if (st != Status::Ok) {
      log_w("marcadores: nao abriu (status=%u)", unsigned(st));
      return redraw() == Status::Ok ? Nav::None : Nav::CardError;
    }
    marksOpen_ = true;
    return Nav::None;
  }
  if (kBrightSlider.contains(x, y)) {
    setBrightness(ctx_, sliderValue(kBrightSlider, x));
    drawMenuBright();
    return Nav::None;
  }
  if (kBtnSmaller.contains(x, y) || kBtnBigger.contains(x, y)) {
    const Status st = changeFontSize(kBtnBigger.contains(x, y) ? +1 : -1);
    if (st == Status::IoError) {
      menuOpen_ = false;
      return Nav::CardError;
    }
    drawMenuSize();
    return Nav::None;
  }
  if (kBtnColors.contains(x, y)) {
    store::Settings& s = ctx_.settings;
    s.readingColors = store::ReadingColors((uint8_t(s.readingColors) + 1) % 4);  // Tema > Claro > Sépia > Escuro
    ctx_.settingsDirty = true;
    renderer_.setColors(readingColors(s));
    const layout::PageText* text = nullptr;
#if !CYD_PERF_LEGACY
    if (s_pageText.matches(session_->page())) text = &s_pageText;
#endif
    if (coverPage_) drawCoverPage(ctx_.display.gfx(), kSheetY);
    else renderer_.render(session_->page(), text, *src_, params_, kSheetY);
    drawMenuSize();
    return Nav::None;
  }
  if (kBtnLibrary.contains(x, y)) {
    if (ctx_.settingsDirty) ctx_.changes |= chg::kSave;
    close();
    return Nav::Library;
  }
  if (kBtnSettings.contains(x, y)) {
    menuOpen_ = false;
    return Nav::Settings;
  }
  if (kBtnSleep.contains(x, y)) {
    menuOpen_ = false;
    return Nav::Sleep;
  }
  return Nav::None;
}

void ReaderScreen::saveProgressNow() {
  const reader::Position p = saver_.pending();
  // problem_ preservado: gravar a posição não pode apagar a marca de livro problemático (RNF-08).
  // EPUB: o offset vale no fluxo desta versão (outra versão do conversor -> início do capítulo).
  const uint32_t flowVersion = kind_ == Kind::Epub ? epub::kFlowVersion : 0;
  store::BookProgress prog{p.chapter, p.offset, saver_.pendingPermille(), flowVersion, problem_};
  if (store::saveProgress(ctx_.sd, id_, prog) == Status::Ok) {
    saver_.markSaved();
  } else {
    log_w("progresso nao gravado");
    saver_.retryLater(millis());  // continua pendente (fechar/dormir tenta de novo), sem insistir a cada laço
  }
}

void ReaderScreen::tick(uint32_t nowMs, bool idle) {
  if (!session_ || bench_) return;
  if (saver_.due(nowMs)) {
    saveProgressNow();
    return;  // uma tarefa de cartão por laço
  }
  if (noticeUntilMs_ && idle && int32_t(nowMs - noticeUntilMs_) >= 0 && !menuOpen_ && !tocOpen_ && !marksOpen_ &&
      fullImage_ < 0) {
    noticeUntilMs_ = 0;  // apaga o aviso: redesenha só a faixa de cima
    const layout::PageText* text = nullptr;
#if !CYD_PERF_LEGACY
    if (s_pageText.matches(session_->page())) text = &s_pageText;
#endif
    renderer_.setColors(readingColors(ctx_.settings));
    if (coverPage_) drawCoverPage(ctx_.display.gfx(), 40);
    else renderer_.render(session_->page(), text, *src_, params_, 40);
    return;
  }
  if (!idle || menuOpen_ || tocOpen_ || marksOpen_ || nowMs - lastShownMs_ < kBackPrefetchDelayMs) return;
  if (catalogPending_ && nowMs - lastShownMs_ >= kCatalogDelayMs) {
    touchCatalogNow();
    return;  // uma tarefa de cartão por laço
  }
  if (session_->historySize() < kBackPrefetchPages) {
    const uint32_t t0 = micros();
    const Status st = session_->extendBack();
    if (st == Status::Ok) {
      log_i("pre-calculo: pagina anterior em %lu us (historico=%u)", (unsigned long)(micros() - t0),
            unsigned(session_->historySize()));
      return;  // uma tarefa por laço
    }
    if (st != Status::End) {
      lastShownMs_ = nowMs;  // erro de E/S: tenta de novo mais tarde (o próximo next/prev reporta)
      return;
    }
    // End: início do capítulo/livro (ou histórico cheio) — nada mais a calcular para trás.
  }
  if (kind_ == Kind::Epub) epub_.prefetchTick();  // capítulo seguinte (e o anterior) em segundo plano
}

void ReaderScreen::flushProgress() {
  if (session_ && !bench_ && saver_.dirty()) saveProgressNow();
}

// ---- Catálogo da biblioteca (fase 5) ------------------------------------------------------------------------
// Uma vez por abertura (Normal): o livro passa a ser o mais recente; o EPUB leva título e autor dos metadados
// (a biblioteca ordena sem reabrir). Falha só custa a ordem "Recentes" desta leitura.
void ReaderScreen::touchCatalogNow() {
  catalogPending_ = false;
  if (bench_ || !path_[0]) return;
  const uint32_t t0 = millis();
  const bool epub = kind_ == Kind::Epub && epub_.isOpen();
  uint32_t stamp = 0;
  const Status st = library::touchCatalog(ctx_.sd, path_, epub ? epub_.info().title : "",
                                          epub ? epub_.info().author : "", &stamp);
  if (st != Status::Ok) log_w("catalogo: falha ao gravar (status=%u)", unsigned(st));
  else log_i("catalogo: carimbo %lu em %lu ms", (unsigned long)stamp, (unsigned long)(millis() - t0));
}

// ---- Fim do livro (issue #25) -------------------------------------------------------------------------------
Status ReaderScreen::goToEnd() {
  if (!session_) return Status::NotFound;
  closeOverlays();
  Status st = Status::Ok;
  if (kind_ == Kind::Epub) {
    const uint16_t old = epub_.chapter();
    const flow::Offset oldStart = session_->page().start;
    st = enterChapter(int(epub_.chapterCount()) - 1, -1, true, 0, nullptr);  // pula os vazios do fim
    if (st == Status::End) st = enterChapter(old, +1, false, oldStart, nullptr);
  } else {
    st = session_->openAtEnd();
  }
  return showJump(st);
}

Status ReaderScreen::restart() {
  if (!session_) return Status::NotFound;
  closeOverlays();
  const Status st = goToPosition(0, 0);
  if (st == Status::Ok) flushProgress();  // "Recomeçar" grava já: desligar logo depois abre na 1ª página
  return st;
}

void ReaderScreen::markFinished() {
  if (bench_ || !path_[0] || !session_) return;
  flushProgress();
  catalogPending_ = false;  // a marca também conta como leitura recente (Recentes)
  const bool epub = kind_ == Kind::Epub && epub_.isOpen();
  const uint32_t t0 = millis();
  const Status st = library::markCatalogRead(ctx_.sd, path_, epub ? epub_.info().title : "",
                                             epub ? epub_.info().author : "");
  if (st != Status::Ok) log_w("catalogo: lido nao gravado (status=%u)", unsigned(st));
  else log_i("catalogo: lido em %lu ms", (unsigned long)(millis() - t0));
}

void ReaderScreen::bookTitle(char* out, size_t cap) const {
  if (cap == 0) return;
  if (kind_ == Kind::Epub && epub_.isOpen() && epub_.info().title[0]) {
    strlcpy(out, epub_.info().title, cap);
    return;
  }
  const char* slash = strrchr(path_, '/');
  library::stripBookExtension(slash ? slash + 1 : path_, out, cap);
}

const char* ReaderScreen::bookAuthor() const {
  return kind_ == Kind::Epub && epub_.isOpen() ? epub_.info().author : "";
}

bool ReaderScreen::hasCover() { return kind_ == Kind::Epub && epub_.isOpen() && epub_.hasCoverImage(); }

// ---- Marcadores (fase 5) ----------------------------------------------------------------------------------
uint32_t ReaderScreen::flowVersionNow() const { return kind_ == Kind::Epub ? epub::kFlowVersion : 0; }

// Começo do texto da página, para a lista de marcadores: uma passada curta pelo fluxo a partir do início da
// página (sem hífen suave, espaços juntados). Só ao marcar — não custa nada na virada.
void ReaderScreen::pageSnippet(char* out, size_t cap) {
  if (cap == 0) return;
  out[0] = '\0';
  if (coverPage_) {
    strlcpy(out, str::kBookmarkCover, cap);
    return;
  }
  if (!session_ || !src_) return;
  const layout::Page& pg = session_->page();
  size_t n = 0;
  // Página que começa no meio de uma palavra (hífen no fim da anterior): "…" antes do trecho. O item logo
  // antes do início vem de uma passada desde o começo do bloco (limitada: bloco enorme fica sem a marca).
  const flow::Offset block = src_->blockStartAtOrBefore(pg.start);
  if (src_->lastError() == Status::Ok && block < pg.start && src_->seek(block) == Status::Ok) {
    char32_t before = U' ';
    bool reached = false;
    for (uint16_t guard = 0; guard < 4096; ++guard) {
      const flow::Item it = src_->next();
      if (it.kind == flow::ItemKind::End) break;
      if (it.offset >= pg.start) {
        reached = true;
        break;
      }
      before = it.kind == flow::ItemKind::Char ? it.cp : U' ';
    }
    const bool midWord = before > U' ' && before != 0x00A0 && before != 0x2028 && before != 0x2029;
    if (reached && midWord && cap > 4) n = strlcpy(out, str::kMoreLabel, cap);  // "…"
  }
  if (src_->seek(pg.start) != Status::Ok) {
    out[0] = '\0';
    return;
  }
  bool space = true;
  for (uint16_t guard = 0; guard < 400 && n + 1 < cap; ++guard) {
    const flow::Item it = src_->next();
    if (it.kind == flow::ItemKind::End) break;
    if (pg.end > pg.start && it.offset >= pg.end) break;
    char32_t cp = it.kind == flow::ItemKind::BlockEnd ? U' ' : it.cp;
    if (cp == 0x00AD) continue;  // hífen suave
    if (cp < 0x20 || cp == 0x00A0 || cp == 0x2028 || cp == 0x2029) cp = U' ';
    if (cp == U' ') {
      if (!space) out[n++] = ' ';
      space = true;
      continue;
    }
    space = false;
    char b[4];
    const size_t k = text::encodeUtf8(cp, b);
    if (n + k >= cap) break;
    memcpy(out + n, b, k);
    n += k;
  }
  while (n > 0 && out[n - 1] == ' ') --n;
  out[n] = '\0';
}

bool ReaderScreen::pageMarked() {
  if (!session_) return false;
  std::unique_ptr<store::BookmarkList> l(new (std::nothrow) store::BookmarkList);
  if (!l || store::loadBookmarks(ctx_.sd, id_, *l) != Status::Ok) return false;
  const layout::Page& pg = session_->page();
  return l->findInPage(curPos().chapter, pg.start, pg.end, flowVersionNow()) >= 0;
}

Status ReaderScreen::toggleMark(bool& added) {
  added = false;
  if (!session_) return Status::NotFound;
  std::unique_ptr<store::BookmarkList> l(new (std::nothrow) store::BookmarkList);
  if (!l) return Status::NoMemory;
  const Status ls = store::loadBookmarks(ctx_.sd, id_, *l);
  if (ls == Status::IoError || ls == Status::NoMemory) return ls;
  const layout::Page& pg = session_->page();
  const uint16_t ch = curPos().chapter;
  const uint32_t ver = flowVersionNow();
  if (l->removeInPage(ch, pg.start, pg.end, ver) == 0) {
    store::Bookmark b;
    b.chapter = ch;
    b.offset = pg.start;
    b.flowVersion = ver;
    b.permille = bookPermille();
    chapterLabel(b.label, sizeof b.label);
    pageSnippet(b.snippet, sizeof b.snippet);
    if (!l->add(b)) return Status::NoMemory;
    added = true;
  }
  return store::saveBookmarks(ctx_.sd, id_, *l);
}

// Marcador da mesma versão do fluxo: a página que o contém; de outra versão (EPUB reconvertido): o começo do
// capítulo, como o progress.txt.
Status ReaderScreen::goToMark(const store::Bookmark& b) {
  const uint32_t off = store::BookmarkList::effectiveOffset(b, flowVersionNow());
  return goToPosition(kind_ == Kind::Epub ? b.chapter : 0, off);
}

Status ReaderScreen::addBookmark(bool& already) {
  already = false;
  if (!session_) return Status::NotFound;
  if (menuOpen_ || tocOpen_ || marksOpen_) {
    const Status st = redraw();
    if (st != Status::Ok) return st;
  }
  if (pageMarked()) {
    already = true;
    return Status::Ok;
  }
  bool added = false;
  return toggleMark(added);
}

Status ReaderScreen::loadBookmarkList(store::BookmarkList& out) {
  if (!session_) return Status::NotFound;
  return store::loadBookmarks(ctx_.sd, id_, out);
}

Status ReaderScreen::goToBookmark(uint8_t index) {
  if (!session_) return Status::NotFound;
  std::unique_ptr<store::BookmarkList> l(new (std::nothrow) store::BookmarkList);
  if (!l) return Status::NoMemory;
  const Status ls = store::loadBookmarks(ctx_.sd, id_, *l);
  if (ls != Status::Ok) return ls == Status::Corrupt ? Status::NotFound : ls;
  if (index >= l->count) return Status::NotFound;
  const store::Bookmark b = l->items[index];
  l.reset();
  closeOverlays();
  return goToMark(b);
}

Status ReaderScreen::deleteBookmark(uint8_t index) {
  if (!session_) return Status::NotFound;
  std::unique_ptr<store::BookmarkList> l(new (std::nothrow) store::BookmarkList);
  if (!l) return Status::NoMemory;
  const Status ls = store::loadBookmarks(ctx_.sd, id_, *l);
  if (ls != Status::Ok) return ls == Status::Corrupt ? Status::NotFound : ls;
  if (index >= l->count) return Status::NotFound;
  l->removeAt(index);
  const Status st = store::saveBookmarks(ctx_.sd, id_, *l);
  if (marksOpen_) {  // a tela de marcadores aberta mostra a lista de antes: recarrega
    marks_.enter(id_);
  }
  return st;
}

Status ReaderScreen::autoTurnStep() {
  if (!session_) return Status::NotFound;
  TurnTimes t;
  Status st = step(true, t);
  if (st == Status::End) {  // fim do livro: volta ao início (§16.7 item 8)
    const uint32_t t0 = micros();
    st = kind_ == Kind::Epub ? enterChapter(0, +1, false, 0, nullptr) : session_->openAt(0);
    t.layoutUs = micros() - t0;
    if (st == Status::Ok) st = renderCurrent(t);
  }
  if (st != Status::Ok) return st;
  ctx_.metrics.turn.add(usToMs(t.totalUs()));
  anchor_.onPageTurned();
  if (!bench_) pageShown();
  return Status::Ok;
}

}  // namespace cyd::ui
