#include "ui/ComicScreen.h"

#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

#include "hal/CydDisplay.h"
#include "hal/Feedback.h"
#include "hal/NvsStore.h"
#include "hal/SdFileSystem.h"
#include "library/Catalog.h"
#include "reader/TapZone.h"
#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "ui/Strings.h"
#include "ui/ThemeRuntime.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {
constexpr const char* kLastBookPath = "/.cyd/last.txt";
constexpr uint32_t kMenuSettleMs = 300;
constexpr uint32_t kCatalogDelayMs = 1000;
constexpr uint16_t kW = comic::kScreenW, kH = comic::kScreenH;
// Menu na tela deitada.
constexpr Rect kMenuBox{20, 44, 280, 152};
constexpr Rect kBtnLibrary{36, 142, 116, 40};
constexpr Rect kBtnBack{168, 142, 116, 40};
// Página inteira: as faixas das bordas folheiam (a página em pé deixa ~75 px de fundo de cada lado).
constexpr int16_t kFlipBand = kW / 6;

uint16_t swap16(uint16_t c) { return uint16_t((c >> 8) | (c << 8)); }

// Linha y da tela; na página inteira, a moldura do pedaço (2 px) e as setas de folhear nas bordas.
void rowAt(comic::Color c, const uint8_t* data, const comic::Rect* box, uint16_t y, uint16_t* row) {
  comic::screenRow(c, data, y, row);
  if (!box) return;
  const uint16_t mark = swap16(pal().accent);
  const int16_t dy = int16_t(abs(int(y) - kH / 2));
  for (int16_t k = 0; dy <= 10 && k < 8 - (dy * 8) / 10; ++k) row[12 - k] = row[kW - 13 + k] = mark;  // ◀ ▶
  if (y < box->y || y >= box->y + box->h) return;
  const uint16_t x1 = uint16_t(box->x + box->w);
  if (y < box->y + 2 || y + 2 >= box->y + box->h) {
    for (uint16_t x = box->x; x < x1; ++x) row[x] = mark;
    return;
  }
  for (uint16_t k = 0; k < 2 && k < box->w; ++k) row[box->x + k] = row[x1 - 1 - k] = mark;
}
}  // namespace

Status ComicScreen::open(const char* path, bool useOffset, uint32_t tile, const char** errMsg, bool refuseProblem) {
  close();
  releaseThemeResources();  // os ícones do tema voltam ao heap: as telas prontas ocupam 77 KB
  const char* msg = str::kErrOpenFile;
  Status st = strlen(path) < sizeof path_ ? Status::Ok : Status::Unsupported;
  if (st == Status::Ok) {
    file_ = ctx_.sd.open(path, store::OpenMode::Read);
    if (!file_) st = ctx_.sd.exists(path) ? Status::IoError : Status::NotFound;
  }
  if (st == Status::Ok && (st = store::computeBookId(*file_, id_)) != Status::Ok) msg = str::kErrReadSd;
  if (st == Status::Ok && (st = comic_.open(*file_)) != Status::Ok)
    msg = st == Status::IoError ? str::kErrReadSd : st == Status::Unsupported ? str::kErrUnsupported
                                                                               : str::kErrOpenFile;
  store::BookProgress prog{};
  const bool haveProg = st == Status::Ok && store::loadProgress(ctx_.sd, id_, prog) == Status::Ok;
  problem_ = haveProg && prog.problem;
  if (st == Status::Ok && problem_ && refuseProblem) {
    st = Status::Unsupported;
    msg = str::kProblemText;
  }
  if (st == Status::Ok) {
    // Cinza: dois buffers. Paleta (77 KB): um. Nos dois a próxima tela já fica lida (virada = só o envio).
    const uint8_t want = comic_.color() == comic::Color::Gray4 ? 2 : 1;
    while (nbuf_ < want && (buf_[nbuf_] = static_cast<uint8_t*>(malloc(comic_.screenBytes()))) != nullptr) ++nbuf_;
    if (nbuf_ == 0) {
      st = Status::NoMemory;
      msg = str::kErrNoMemory;
    }
  }
  if (st == Status::Ok) {
    tile_ = useOffset ? tile : haveProg ? prog.offset : 0;
    if (tile_ >= comic_.tileCount()) tile_ = 0;  // arquivo trocado: recomeça
    strcpy(path_, path);
    ctx_.nvs.setBootGuard(id_);  // RNF-08
    if ((st = redraw()) != Status::Ok) msg = str::kErrReadSd;
    else if (tile_ == 0) drawHint();  // quadrinho começando: as zonas de toque, uma vez
  }
  if (st != Status::Ok) {
    if (errMsg) *errMsg = msg;
    log_w("abrir quadrinho '%s' falhou: status=%u", path, unsigned(st));
    close();
    return st;
  }
  saver_ = reader::ProgressSaver();
  turnGate_.reset();
  pageShown();
  saveLastBook();
  catalogPending_ = true;
  prefetchNext();
  log_i("quadrinho '%s' pedaco=%lu/%lu buffers=%u", path_, (unsigned long)tile_,
        (unsigned long)comic_.tileCount(), unsigned(nbuf_));
  return Status::Ok;
}

void ComicScreen::close() {
  if (path_[0]) {
    if (saver_.dirty()) saveProgressNow();
    if (catalogPending_) library::touchCatalog(ctx_.sd, path_, "", "", nullptr);
    ctx_.nvs.clearBootGuard();
  }
  for (uint8_t i = 0; i < 2; ++i) {
    free(buf_[i]);
    buf_[i] = nullptr;
    tag_[i] = 0;
  }
  nbuf_ = 0;
  cur_ = 0;
  nextTile_ = UINT32_MAX;
  file_.reset();
  overview_ = menuOpen_ = catalogPending_ = false;
  path_[0] = '\0';
}

Status ComicScreen::show(const comic::ScreenRef& s) {
  uint8_t i = tag_[0] == s.data ? 0 : (nbuf_ == 2 && tag_[1] == s.data) ? 1 : 2;
  if (i == 2) {
    i = nbuf_ == 2 ? uint8_t(1 - cur_) : 0;
    tag_[i] = 0;
    const Status st = comic_.readScreen(s, buf_[i]);
    if (st != Status::Ok) return st;
    tag_[i] = s.data;
  }
  cur_ = i;
  shownRef_ = s;
  pushScreen(buf_[i], overview_ ? &s.highlight : nullptr);
  lastShownMs_ = millis();
  return Status::Ok;
}

// Rotação 1 só durante o envio: o resto do firmware (e o toque) continua em retrato.
void ComicScreen::pushScreen(const uint8_t* data, const comic::Rect* box) {
  ctx_.display.waitDma();
  auto& d = ctx_.display.device();
  d.setRotation(1);
  d.startWrite();
  d.setAddrWindow(0, 0, kW, kH);
  uint16_t row[kW];
  for (uint16_t y = 0; y < kH; ++y) {
    rowAt(comic_.color(), data, box, y, row);
    d.writePixels(row, kW, false);  // já na ordem do painel
  }
  d.endWrite();
  d.setRotation(0);
}

void ComicScreen::prefetchNext() {
  uint32_t t = tile_;
  comic::ScreenRef s;
  if (comic::stepTile(t, true, comic_.tileCount()) != Status::Ok || comic_.tile(t, s) != Status::Ok) return;
  nextRef_ = s;
  nextTile_ = t;
  if (!nbuf_ || tag_[0] == s.data || tag_[1] == s.data) return;
  // Um buffer só (paleta): a próxima tela entra por cima da atual, que já está no painel.
  const uint8_t i = nbuf_ == 2 ? uint8_t(1 - cur_) : 0;
  tag_[i] = 0;
  if (comic_.readScreen(s, buf_[i]) == Status::Ok) tag_[i] = s.data;
}

Status ComicScreen::redraw() {
  if (!file_) return Status::NotFound;
  overview_ = menuOpen_ = false;
  comic::ScreenRef s;
  const Status st = comic_.tile(tile_, s);
  return st == Status::Ok ? show(s) : st;
}

bool ComicScreen::onHold() {
  if (!file_ || menuOpen_ || overview_) return false;
  comic::ScreenRef s;
  if (comic_.overview(tile_, s) != Status::Ok) return false;
  overview_ = true;
  ovTile_ = tile_;
  if (show(s) != Status::Ok) overview_ = false;
  return true;
}

Nav ComicScreen::onTap(int16_t x, int16_t y, uint32_t tapMs) {
  if (!file_) return Nav::Library;
  const int16_t lx = y, ly = int16_t(kH - 1 - x);  // retrato -> deitado (rotação 1)
  if (overview_) return overviewTap(lx, ly);
  if (menuOpen_) {
    if (uint32_t(tapMs - menuOpenedMs_) < kMenuSettleMs) return Nav::None;
    if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Tap);
    return menuTap(lx, ly);
  }
  const reader::TapZone z = comic::tapAction(comic_.direction(), reader::classifyTap(lx, ly, kW, kH));
  if (z == reader::TapZone::Menu) {
    if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Tap);
    menuOpen_ = true;
    menuOpenedMs_ = tapMs;
    drawMenu();
    return Nav::None;
  }
  if (!turnGate_.admit(tapMs)) return Nav::None;  // repique
  uint32_t t = tile_;
  if (comic::stepTile(t, z == reader::TapZone::Next, comic_.tileCount()) != Status::Ok)
    return z == reader::TapZone::Next ? Nav::BookEnd : Nav::None;  // depois do último pedaço: "Fim do livro"
  comic::ScreenRef s = nextRef_;
  Status st = t == nextTile_ ? Status::Ok : comic_.tile(t, s);
  if (st == Status::Ok) st = show(s);
  if (st != Status::Ok) return Nav::CardError;
  tile_ = t;
  ctx_.metrics.turn.add(millis() - tapMs);
  if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Page);
  pageShown();
  prefetchNext();
  return Nav::None;
}

void ComicScreen::drawMenu() {
  ctx_.display.waitDma();
  auto& d = ctx_.display.device();
  d.setRotation(1);
  char name[64];
  title(name, sizeof name);
  const Rect in = drawWindow(d, kMenuBox, name);
  char line[48];
  snprintf(line, sizeof line, str::kComicPosFmt, unsigned(shownRef_.page + 1), unsigned(comic_.pageCount()),
           unsigned(comic::tilePermille(tile_, comic_.tileCount()) / 10));
  useUiFont(d, pal().fg, pal().panel);
  d.drawString(line, in.x + 12, in.y + 14);
  drawButton(d, kBtnLibrary, str::kLibrary);
  drawButton(d, kBtnBack, str::kBack);
  useUiFont(d);
  d.setRotation(0);
}

Nav ComicScreen::menuTap(int16_t lx, int16_t ly) {
  if (kBtnLibrary.contains(lx, ly)) return Nav::Library;
  return redraw() == Status::Ok ? Nav::None : Nav::CardError;  // "Voltar" ou fora do menu
}

void ComicScreen::title(char* out, size_t cap) const {
  const char* slash = strrchr(path_, '/');
  library::stripBookExtension(slash ? slash + 1 : path_, out, cap);
}

Status ComicScreen::restart() {
  const Status st = jumpTo(0);
  if (st == Status::Ok) saveProgressNow();  // como o ReaderScreen: desligar logo depois abre no começo
  return st;
}

void ComicScreen::markFinished() {
  if (!path_[0]) return;
  if (saver_.dirty()) saveProgressNow();
  catalogPending_ = false;  // a marca também conta como leitura recente
  if (library::markCatalogRead(ctx_.sd, path_, "", "") != Status::Ok) log_w("catalogo: lido nao gravado");
}

// Página inteira como mapa: o quadro tocado; nas bordas, a página vizinha (no sentido da obra); no resto, volta
// (para a página folheada, se mudou).
Nav ComicScreen::overviewTap(int16_t lx, int16_t ly) {
  uint32_t t = 0;
  Status st = comic_.tileAt(ovTile_, uint16_t(lx), uint16_t(ly), t);
  if (st == Status::Ok) return jumpTo(t) == Status::Ok ? Nav::None : Nav::CardError;
  if (lx < kFlipBand || lx >= kW - kFlipBand) {
    const reader::TapZone z =
        comic::tapAction(comic_.direction(), lx < kFlipBand ? reader::TapZone::Prev : reader::TapZone::Next);
    t = ovTile_;
    comic::ScreenRef s;
    if (comic_.pageStep(t, z == reader::TapZone::Next) != Status::Ok) return Nav::None;  // ponta do volume
    if (comic_.overview(t, s) != Status::Ok || show(s) != Status::Ok) return Nav::CardError;
    ovTile_ = t;
    if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Page);
    return Nav::None;
  }
  comic::ScreenRef cur, seen;
  const bool moved = comic_.tile(tile_, cur) == Status::Ok && comic_.tile(ovTile_, seen) == Status::Ok &&
                     cur.page != seen.page;
  st = moved ? jumpTo(ovTile_) : redraw();
  return st == Status::Ok ? Nav::None : Nav::CardError;
}

Status ComicScreen::jumpTo(uint32_t t) {
  const uint32_t was = tile_;
  tile_ = t;
  const Status st = redraw();
  if (st != Status::Ok) {
    tile_ = was;
    return st;
  }
  if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Page);
  pageShown();
  prefetchNext();
  return Status::Ok;
}

// Dica da 1ª tela: as zonas de toque no lugar delas (o rótulo é a ação de cada terço, já no sentido da obra).
void ComicScreen::drawHint() {
  ctx_.display.waitDma();
  auto& d = ctx_.display.device();
  d.setRotation(1);
  const bool leftNext =
      comic::tapAction(comic_.direction(), reader::TapZone::Prev) == reader::TapZone::Next;
  drawButton(d, Rect{10, 100, 88, 40}, leftNext ? str::kComicNext : str::kComicPrev);
  drawButton(d, Rect{116, 100, 88, 40}, str::kComicMenu);
  drawButton(d, Rect{222, 100, 88, 40}, leftNext ? str::kComicPrev : str::kComicNext);
  drawButton(d, Rect{50, 190, 220, 36}, str::kComicHold);
  useUiFont(d);
  d.setRotation(0);
}

void ComicScreen::pageShown() {
  saver_.onPageShown(reader::Position{0, tile_}, comic::tilePermille(tile_, comic_.tileCount()), millis());
}

void ComicScreen::saveProgressNow() {
  const reader::Position p = saver_.pending();
  store::BookProgress prog{0, p.offset, saver_.pendingPermille(), 0, problem_};
  if (store::saveProgress(ctx_.sd, id_, prog) == Status::Ok) {
    saver_.markSaved();
  } else {
    log_w("progresso nao gravado");
    saver_.retryLater(millis());
  }
}

void ComicScreen::tick(uint32_t nowMs) {
  if (!file_) return;
  if (saver_.due(nowMs)) {
    saveProgressNow();
    return;  // uma tarefa de cartão por laço
  }
  if (catalogPending_ && nowMs - lastShownMs_ >= kCatalogDelayMs) {
    catalogPending_ = false;
    library::touchCatalog(ctx_.sd, path_, "", "", nullptr);
  }
}

// last.txt: só grava se mudou (reabrir o mesmo quadrinho não escreve no cartão).
void ComicScreen::saveLastBook() {
  const size_t len = strlen(path_);
  char cur[kPathMax];
  size_t n = 0;
  const bool same =
      store::readWithRecovery(ctx_.sd, kLastBookPath, reinterpret_cast<uint8_t*>(cur), sizeof cur, n) == Status::Ok &&
      n == len && memcmp(cur, path_, len) == 0;
  if (!same) store::writeAtomically(ctx_.sd, kLastBookPath, reinterpret_cast<const uint8_t*>(path_), len);
}

// Captura em retrato: o pixel (px, py) do painel é o (py, 239 - px) da tela deitada.
void ComicScreen::drawCaptureBand(uint8_t k) {
  if (!nbuf_ || tag_[cur_] != shownRef_.data) return;  // paleta: o buffer pode já ter a próxima
  auto& g = ctx_.display.gfx();
  const uint16_t y0 = uint16_t(k * hal::CydDisplay::kBandH), y1 = uint16_t(y0 + hal::CydDisplay::kBandH);
  uint16_t row[kW];
  for (uint16_t ly = 0; ly < kH; ++ly) {
    rowAt(comic_.color(), buf_[cur_], overview_ ? &shownRef_.highlight : nullptr, ly, row);
    for (uint16_t py = y0; py < y1 && py < kW; ++py) g.drawPixel(kH - 1 - ly, py, swap16(row[py]));
  }
}

}  // namespace cyd::ui
