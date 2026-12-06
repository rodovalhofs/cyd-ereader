#include "ui/ReaderScreen.h"

#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

#include "diag/ClipBox.h"
#include "hal/CydDisplay.h"
#include "hal/NvsStore.h"
#include "hal/SdFileSystem.h"
#include "layout/PageText.h"
#include "library/FolderListing.h"
#include "perf_flags.h"
#include "reader/TapZone.h"
#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "store/ReadingSizes.h"
#include "text/Encoding.h"
#include "ui/CoverThumb.h"
#include "ui/ReadingFont.h"
#include "ui/ReadingFonts.h"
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
// as mudanças de tamanho e de cores). Toque acima do painel fecha o menu. Alvos >= 40x40 (RNF-12).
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
constexpr Rect kBtnContinue{8, kRow3, 224, 40};
constexpr Rect kBtnContinueHalf{8, kRow3, 108, 40};  // EPUB: Continuar | Sumário
constexpr Rect kBtnToc{124, kRow3, 108, 40};
constexpr Rect kBtnLibrary{8, kRow4, 108, 40};
constexpr Rect kBtnSettings{124, kRow4, 108, 40};
constexpr Rect kBtnSleep{8, kRow5, 108, 40};
constexpr Rect kBtnPowerOff{124, kRow5, 108, 40};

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
    : ctx_(ctx), renderer_(ctx.display, ctx.readingFont), epub_(ctx.sd), toc_(ctx, epub_) {}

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
#if !CYD_PERF_LEGACY
      s_pageText.invalidate();  // outro capítulo: os mesmos deslocamentos são outro texto
#endif
      st = epub_.switchTo(uint16_t(ch));
      if (st == Status::IoError) return st;
      if (st == Status::Ok) {
        empty = epub_.chapterEmpty();
        // Item só com imagem: no começo do livro é a capa (desenhada inteira no lugar do texto); fora dele, ou
        // sem cover.jpg, é pulado como um capítulo vazio — nunca "[imagem]" sozinho na página.
        bool cover = false;
        if (!empty && epub_.chapterImageOnly()) {
          cover = ch < 2 && epub_.hasCoverImage();
          if (!cover) empty = true;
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
  const uint16_t old = epub_.chapter();
  const flow::Offset oldStart = session_->page().start;
  // Entrada com #id: a página começa na âncora (o título do capítulo), não no início do item do spine.
  flow::Offset off = 0;
  if (fragment != 0) {
    epub::ChapterIssue issue = epub::ChapterIssue::None;
    uint32_t a = 0;
    if (epub_.prepare(ch, issue, &ReaderScreen::onProgress, this, nullptr) == Status::Ok &&
        epub_.anchorOffset(ch, fragment, a) == Status::Ok)
      off = a;
  }
  Status st = enterChapter(ch, +1, false, off, nullptr);
  if (st == Status::End) {
    const int16_t skipped = skipped_;
    const bool tooLarge = skippedTooLarge_;
    st = enterChapter(old, +1, false, oldStart, nullptr);
    skipped_ = skipped;
    skippedTooLarge_ = tooLarge;
  }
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
  ctx_.nvs.clearBootGuard();
  session_.reset();
  src_ = nullptr;
  flow_.reset();
  file_.reset();
  epub_.close();  // para a tarefa de preparação (nada dela sobrevive ao livro) e libera a memória
  kind_ = Kind::None;
  tocOpen_ = false;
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
  if (coverPage_) {  // capa: idem
    drawCoverPage(ctx_.display.gfx(), 0xFFFF);
    if (menuOpen_) drawMenu();
    return;
  }
  renderer_.setColors(readingColors(ctx_.settings));
  // A faixa da página vai para o sprite da faixa 0 (o mesmo buffer da captura); o menu, desenhado por
  // gfx() (sprite virtual da captura), cai por cima, recortado na mesma faixa.
  renderer_.drawBand(page, text, *src_, params_, k, ctx_.display.bandSprite(0));
  if (menuOpen_) drawMenu();
}

Status ReaderScreen::redraw() {
  if (!session_) return Status::NotFound;
  menuOpen_ = false;
  tocOpen_ = false;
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

Nav ReaderScreen::onTap(int16_t x, int16_t y, uint32_t tapMs) {
  if (!session_) return Nav::Library;
  if (tocOpen_) {
    const int r = toc_.onTap(x, y);
    if (r == TocView::kNone) return Nav::None;
    tocOpen_ = false;
    if (r == TocView::kClose) return redraw() == Status::Ok ? Nav::None : Nav::CardError;
    const Status st = goToChapter(toc_.spineOf(r), toc_.fragmentOf(r));
    return st == Status::Ok ? Nav::None : Nav::CardError;
  }
  if (menuOpen_) return menuTap(x, y);
  const reader::TapZone zone = reader::classifyTap(x, y, hal::CydDisplay::kW, hal::CydDisplay::kH);
  if (zone == reader::TapZone::Menu) {
    menuOpen_ = true;
    buildMenuHeader();
    drawMenu();
    return Nav::None;
  }
  // Repique que passou pela confirmação da soltura vira um 2º tap logo depois: descartado (issue #3).
  if (!turnGate_.admit(tapMs)) return Nav::None;
  const Status st = turn(zone == reader::TapZone::Next, tapMs);
  if (st == Status::Ok) anchor_.onPageTurned();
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
    drawTitleBar(ctx_.display.gfx(), kSheetTitle, menuHead_);
    useUiFont(ctx_.display.gfx());
  }
  return st;
}

void ReaderScreen::drawMenuBright() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  g.fillRect(kBrightLabel.x, kBrightLabel.y, kBrightLabel.w, kBrightLabel.h, p.panel);
  useUiFont(g, p.fg, p.panel);
  g.drawString(str::kMenuBrightness, kBrightLabel.x, kBrightLabel.y + (kBrightLabel.h - uiLineHeight()) / 2);
  drawSlider(g, kBrightSlider, ctx_.settings.brightness, p.panel);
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

// Cabeçalho do menu de leitura: o percentual do livro inteiro (antes no rodapé da página) e, no EPUB, a entrada
// do sumário em que a página está (sem sumário: "Cap. N" do spine). Montado ao abrir o menu (lê o book.idx).
void ReaderScreen::buildMenuHeader() {
  const int n = snprintf(menuHead_, sizeof menuHead_, str::kPercentFmt, unsigned(percentShown()));
  if (kind_ != Kind::Epub || !session_ || n <= 0 || size_t(n) >= sizeof menuHead_) return;
  char chap[epub::kMaxTocTitle];
  chap[0] = 0;
  if (epub_.info().tocCount > 0) {
    if (!epub_.tocTitle(epub_.locateToc(epub_.chapter(), session_->page().start), chap, sizeof chap)) chap[0] = 0;
  } else {
    snprintf(chap, sizeof chap, str::kChapterShortFmt, unsigned(epub_.chapter() + 1));
  }
  if (chap[0]) snprintf(menuHead_ + n, sizeof menuHead_ - size_t(n), "%s%s", str::kMenuHeadSep, chap);
}

void ReaderScreen::drawMenu() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  g.fillRect(kSheet.x, kSheet.y, kSheet.w, kSheet.h, p.panel);
  drawTitleBar(g, kSheetTitle, menuHead_[0] ? menuHead_ : str::kMenuTitle);
  drawMenuBright();
  drawMenuSize();
  if (kind_ == Kind::Epub) {
    drawButtonOn(g, kBtnContinueHalf, str::kMenuContinueShort, p.panel);
    drawButtonOn(g, kBtnToc, str::kMenuToc, p.panel);
  } else {
    drawButtonOn(g, kBtnContinue, str::kMenuContinue, p.panel);
  }
  drawButtonOn(g, kBtnLibrary, str::kMenuLibraryShort, p.panel);
  drawButtonOn(g, kBtnSettings, str::kMenuSettings, p.panel);
  drawButtonOn(g, kBtnSleep, str::kMenuSleep, p.panel);
  drawButtonOn(g, kBtnPowerOff, str::kMenuPowerOff, p.panel);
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
  if (y < kSheetY || kBtnContinue.contains(x, y)) return closeMenu();
  if (kBrightSlider.contains(x, y)) {
    ctx_.settings.brightness = sliderValue(kBrightSlider, x) < 5 ? 5 : sliderValue(kBrightSlider, x);
    ctx_.settingsDirty = true;
    ctx_.changes |= chg::kBrightness;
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
  if (kBtnPowerOff.contains(x, y)) {
    menuOpen_ = false;
    return Nav::PowerOff;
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
    saver_.markSaved();  // não insiste a cada laço; a próxima virada tenta de novo
  }
}

void ReaderScreen::tick(uint32_t nowMs, bool idle) {
  if (!session_ || bench_) return;
  if (saver_.due(nowMs)) {
    saveProgressNow();
    return;  // uma tarefa de cartão por laço
  }
  if (noticeUntilMs_ && idle && int32_t(nowMs - noticeUntilMs_) >= 0 && !menuOpen_ && !tocOpen_) {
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
  if (!idle || menuOpen_ || tocOpen_ || nowMs - lastShownMs_ < kBackPrefetchDelayMs) return;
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
