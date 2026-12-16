#include "ui/LibraryScreen.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <new>

#include "comic/ComicFile.h"
#include "hal/CydDisplay.h"
#include "epub/BookCache.h"
#include "library/Catalog.h"
#include "hal/SdFileSystem.h"
#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "store/BookId.h"
#include "ui/CoverThumb.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {
constexpr const char* kLastBookPath = "/.cyd/last.txt";

// Nome do livro para a lista: sem a extensão do formato (.txt, .epub), como numa estante. O EPUB passa a
// mostrar o título dos metadados quando houver o índice (fase 2c).
void displayName(const library::Entry& e, char* out, size_t cap) {
  if (e.kind == library::EntryKind::Collection) strlcpy(out, e.name, cap);
  else library::stripBookExtension(e.name, out, cap);
}

const char* sortName(store::LibrarySort s) {
  switch (s) {
    case store::LibrarySort::Recent: return str::kSortByRecent;
    case store::LibrarySort::Author: return str::kSortByAuthor;
    case store::LibrarySort::Title: break;
  }
  return str::kSortByTitle;
}

// EPUB já aberto uma vez (há book.idx no cache): título e autor dos metadados e a miniatura da capa (fase 2c).
// Só a página visível, lida uma vez por página (6 livros: BookId + cabeçalho do índice) e guardada aqui.
struct EpubCard {
  bool valid;      // há índice: title/author valem
  bool thumb;      // há thumb.565
  store::BookId id;
  char title[96];
  char author[64];
};
EpubCard s_cards[8];
int32_t s_cardsKey = -1;  // página carregada (-1: nenhuma); reload() invalida

// Memória da listagem alocada uma vez (estática): arena de nomes + vetor de entradas.
char s_arena[LibraryScreen::kArenaBytes];
library::Entry s_entries[LibraryScreen::kMaxEntries];
static_assert(sizeof(library::Entry) <= 12, "Entry cresceu: 256 entradas estaticas (a marca de lido fica no preenchimento)");

enum FooterBtn : uint8_t { kBtnUp, kBtnPrev, kBtnNext, kBtnMenu, kBtnCount };

// Janela do menu da biblioteca: 5 linhas de botões de 48 px a cada 54 (RNF-12 pede 40); as duas últimas são
// divididas ao meio (metades de 104 px: "Diagnóstico" mede 91 px na Noto Sans 16).
//   y:  42 Ordem | 96 Livros por Wi-Fi | 150 Ajustes
//       204 Dormir (x 14..117) / Desligar (x 122..225) | 258 Diagnóstico (x 14..117) / Fechar (x 122..225)
constexpr Rect kMenuWin{8, 8, 224, 304};
enum MenuItem : uint8_t { kMiSort, kMiWifi, kMiSettings, kMiSleep, kMiPowerOff, kMiDiag, kMiClose, kMiCount };
Rect menuButton(uint8_t i) {
  const int16_t x = int16_t(kMenuWin.x + 6), w = int16_t(kMenuWin.w - 12), half = int16_t(w / 2 - 2);
  auto row = [](uint8_t r) { return int16_t(kMenuWin.y + 34 + r * 54); };
  switch (i) {
    case kMiSleep: return Rect{x, row(3), half, 48};
    case kMiPowerOff: return Rect{int16_t(x + w / 2 + 2), row(3), half, 48};
    case kMiDiag: return Rect{x, row(4), half, 48};
    case kMiClose: return Rect{int16_t(x + w / 2 + 2), row(4), half, 48};
    default: return Rect{x, row(i), w, 48};
  }
}

// Janela "Ordenar por" (fase 5): as 3 ordens, a atual destacada; tocar aplica e volta à lista.
constexpr Rect kSortWin{16, 60, 208, 172};
constexpr store::LibrarySort kSortOrder[3] = {store::LibrarySort::Title, store::LibrarySort::Recent,
                                              store::LibrarySort::Author};
Rect sortButton(uint8_t i) { return Rect{int16_t(kSortWin.x + 6), int16_t(kSortWin.y + 34 + i * 44), int16_t(kSortWin.w - 12), 40}; }
}  // namespace

LibraryScreen::LibraryScreen(UiContext& ctx)
    : ctx_(ctx), listing_(s_arena, sizeof s_arena, s_entries, kMaxEntries) {
  strcpy(folder_, kRoot);
  selected_[0] = '\0';
}

// Pasta truncada: 5 linhas por página, e a 6ª fica para o aviso.
uint8_t LibraryScreen::rowsPerPage() const {
  return uint8_t((320 - kHeaderH - kFooterH) / kRowH - (lastStatus_ == Status::Truncated ? 1 : 0));
}

uint16_t LibraryScreen::pageCount() const {
  const size_t n = slotCount();
  const uint8_t r = rowsPerPage();
  return n == 0 ? 1 : uint16_t((n + r - 1) / r);
}

uint8_t LibraryScreen::depth() const {
  uint8_t d = 0;
  for (const char* p = folder_ + strlen(kRoot); *p; ++p)
    if (*p == '/') ++d;
  return d;
}

Status LibraryScreen::enterRoot() {
  strcpy(folder_, kRoot);
  page_ = 0;
  return reload(false);
}

Status LibraryScreen::enterFolder(const char* dir) {
  const size_t rootLen = strlen(kRoot);
  const bool inside = dir && strncmp(dir, kRoot, rootLen) == 0 && (dir[rootLen] == '\0' || dir[rootLen] == '/') &&
                      strlen(dir) < kPathMax && !strstr(dir, "/..");
  if (!inside) return enterRoot();
  strcpy(folder_, dir);
  page_ = 0;
  if (depth() > kMaxDepth) strcpy(folder_, kRoot);
  return reload(false);
}

Status LibraryScreen::reload(bool keepPage) {
  lastStatus_ = listing_.load(ctx_.sd, folder_);
  if (lastStatus_ == Status::NotFound && strcmp(folder_, kRoot) != 0) {
    // A coleção sumiu (cartão trocado?): volta à raiz.
    strcpy(folder_, kRoot);
    lastStatus_ = listing_.load(ctx_.sd, folder_);
  }
  if (lastStatus_ != Status::IoError) {
    loadContinue();
    sortListing();
  } else {
    hasContinue_ = false;
  }
  if (!keepPage || page_ >= pageCount()) page_ = 0;
  if (lastStatus_ == Status::Truncated) log_w("biblioteca: listagem truncada em %s", folder_);
  s_cardsKey = -1;
  return lastStatus_;
}

// Raiz: o último livro aberto (last.txt), se ainda existe no cartão, vira a 1ª linha "Continuar lendo".
void LibraryScreen::loadContinue() {
  hasContinue_ = false;
  continueTitle_[0] = '\0';
  if (strcmp(folder_, kRoot) != 0) return;
  size_t n = 0;
  if (store::readWithRecovery(ctx_.sd, kLastBookPath, reinterpret_cast<uint8_t*>(continuePath_),
                              sizeof continuePath_ - 1, n) != Status::Ok)
    return;
  continuePath_[n] = '\0';
  hasContinue_ = n > 0 && continuePath_[0] == '/' && ctx_.sd.exists(continuePath_);
  continueThumb_ = false;
  if (!hasContinue_) return;
  auto f = ctx_.sd.open(continuePath_, store::OpenMode::Read);
  if (!f || store::computeBookId(*f, continueId_) != Status::Ok) return;
  char thumb[store::kBookPathMax];
  store::bookThumbPath(continueId_, thumb);
  continueThumb_ = library::formatFromName(continuePath_) == library::BookFormat::Comic ? comicThumb(*f, continueId_)
                                                                                      : ctx_.sd.exists(thumb);
}

// Ordem da biblioteca pelo catálogo (library::sortListing). O rascunho vem do heap só durante a ordenação (em
// geral com a leitura fechada) e volta logo depois; sem memória, a pasta fica na ordem do nome.
void LibraryScreen::sortListing() {
  const size_t n = listing_.count();
  const uint32_t t0 = millis();
  size_t want = library::sortScratchFull(n);
  if (want > kSortScratchMax) want = kSortScratchMax;
  if (want < library::sortScratchMin(n)) want = library::sortScratchMin(n);
  void* scratch = malloc(want);
  if (!scratch) {
    want = library::sortScratchMin(n);
    scratch = malloc(want);
  }
  if (!scratch) {
    log_w("biblioteca: sem memoria para ordenar (%u itens)", unsigned(n));
    return;
  }
  library::SortResult res;
  const Status st = library::sortListing(ctx_.sd, folder_, listing_, ctx_.settings.librarySort, scratch, want, &res,
                                         hasContinue_ ? continuePath_ : nullptr, continueTitle_,
                                         sizeof continueTitle_);
  free(scratch);
  log_i("biblioteca: ordem=%s itens=%u no_catalogo=%u em %lu ms%s", store::librarySortName(ctx_.settings.librarySort),
        unsigned(n), unsigned(res.matched), (unsigned long)(millis() - t0), res.shortScratch ? " (rascunho curto)" : "");
  if (st == Status::IoError) log_w("biblioteca: catalogo ilegivel (ordem por nome)");
}

const library::Entry* LibraryScreen::entryAtSlot(size_t slot) const {
  if (hasContinue_) {
    if (slot == 0) return nullptr;
    --slot;
  }
  return slot < listing_.count() ? &listing_.at(slot) : nullptr;
}

void LibraryScreen::drawContinueRow(int16_t y, bool alt) {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  const uint16_t fill = alt ? p.rowAlt : p.panel;
  drawCard(g, Rect{4, int16_t(y + 2), 232, int16_t(kRowH - 4)}, alt);
  if (!continueThumb_ || !drawThumb(continueId_, y)) drawBookIcon(g, 10, y + 8, fill);
  char name[96];
  if (continueTitle_[0]) {
    strlcpy(name, continueTitle_, sizeof name);
  } else {
    const char* slash = strrchr(continuePath_, '/');
    library::stripBookExtension(slash ? slash + 1 : continuePath_, name, sizeof name);
  }
  const int16_t lh = int16_t(uiLineHeight());
  useUiFont(g, accentText(), fill);
  drawClipped(g, str::kContinueReading, 40, y + 2, 190);
  g.setFont(uiFontSmall());
  g.setTextColor(p.muted, fill);
  drawClipped(g, name, 40, y + 2 + lh - 3, 190);
  useUiFont(g);
}

bool LibraryScreen::locateBook(const char* bookPath) {
  const char* slash = bookPath ? strrchr(bookPath, '/') : nullptr;
  if (!slash) return false;
  const size_t dirLen = size_t(slash - bookPath), rootLen = strlen(kRoot);
  if (dirLen >= kPathMax || dirLen < rootLen || strncmp(bookPath, kRoot, rootLen) != 0 ||
      (dirLen > rootLen && bookPath[rootLen] != '/'))
    return false;
  uint8_t d = 0;
  for (size_t i = rootLen; i < dirLen; ++i)
    if (bookPath[i] == '/') ++d;
  if (d > kMaxDepth) return false;
  memcpy(folder_, bookPath, dirLen);
  folder_[dirLen] = '\0';
  page_ = 0;
  const uint32_t t0 = millis();
  if (reload(false) == Status::IoError) return false;
  if (strncmp(folder_, bookPath, dirLen) != 0 || folder_[dirLen] != '\0') return false;  // a pasta sumiu
  const int self = library::indexOfBook(listing_, slash + 1);
  if (self >= 0) page_ = uint16_t((size_t(self) + (hasContinue_ ? 1 : 0)) / rowsPerPage());
  const int next = library::nextBookIndex(listing_, slash + 1);
  log_i("biblioteca: fim do livro, pasta %s proximo=%d em %lu ms", folder_, next, (unsigned long)(millis() - t0));
  if (next < 0) return false;
  const library::Entry& e = listing_.at(size_t(next));
  return snprintf(selected_, sizeof selected_, "%s/%s", folder_, e.name) < int(sizeof selected_);
}

bool LibraryScreen::goUp() {
  if (strcmp(folder_, kRoot) == 0) return false;
  char* slash = strrchr(folder_, '/');
  if (!slash || slash == folder_) return false;
  *slash = '\0';
  page_ = 0;
  return true;
}

void LibraryScreen::draw() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  const bool atRoot = strcmp(folder_, kRoot) == 0;
  const char* title = atRoot ? str::kLibrary : strrchr(folder_, '/') + 1;
  char pg[16];
  snprintf(pg, sizeof pg, str::kPageFmt, unsigned(page_ + 1), unsigned(pageCount()));
  drawHeader(g, title, pg);
  const int16_t listY = kHeaderH, listH = kScreenH - kHeaderH - kFooterH;
  const uint8_t rows = rowsPerPage();
  const size_t first = size_t(page_) * rows;
  size_t used = slotCount() > first ? slotCount() - first : 0;
  if (used > rows) used = rows;
  if (lastStatus_ == Status::Truncated) used = rows + 1;  // a nota fica na linha livre embaixo
  drawListBackdrop(g, Rect{0, listY, kScreenW, listH}, int16_t(used * kRowH));

  const int16_t ty = (kRowH - 4 - uiLineHeight()) / 2;
  loadCards();
  if (listing_.count() == 0) {
    const char* msg = (lastStatus_ == Status::NotFound) ? str::kNoBooksDir : str::kEmptyFolder;
    const Rect card{12, int16_t(kHeaderH + 24 + (hasContinue_ ? kRowH : 0)), 216, 96};
    drawCard(g, card);
    useUiFont(g, p.muted, p.panel);
    drawWrapped(g, msg, card.x + 8, card.y + 12, card.w - 16, 1);
  }
  for (uint8_t r = 0; r < rows; ++r) {
    const size_t slot = size_t(page_) * rows + r;
    if (slot >= slotCount()) break;
    const int16_t y = kHeaderH + r * kRowH;
    const bool alt = (r & 1) != 0;
    const library::Entry* ep = entryAtSlot(slot);
    if (!ep) {
      drawContinueRow(y, alt);
      continue;
    }
    const library::Entry& e = *ep;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    drawCard(g, Rect{4, int16_t(y + 2), 232, int16_t(kRowH - 4)}, alt);
    const bool coll = e.kind == library::EntryKind::Collection;
    const EpubCard* card = (!coll && r < sizeof s_cards / sizeof s_cards[0] && s_cards[r].valid) ? &s_cards[r] : nullptr;
    if (coll) drawFolderIcon(g, 10, y + 8, fill);
    else if (!card || !card->thumb || !drawThumb(card->id, y)) drawBookIcon(g, 10, y + 8, fill);
    useUiFont(g, coll ? p.collection : p.fg, fill);
    // Título (fonte normal) e, se couber, uma 2ª linha (fonte pequena): "Lido" (issue #25) e o autor.
    const int16_t lh = int16_t(uiLineHeight());
    const char* author = card ? card->author : "";
    const bool read = !coll && e.read;
    const bool two = (author[0] || read) && lh + 15 <= kRowH - 4;
    if (card && card->title[0]) {
      drawClipped(g, card->title, 40, two ? y + 2 : y + 2 + ty, 190);
    } else {
      char name[136];
      displayName(e, name, sizeof name);
      drawClipped(g, name, 40, two ? y + 2 : y + 2 + ty, 190);  // corta com "..." o que não couber
    }
    if (two) {
      int16_t x2 = 40;
      const int16_t y2 = int16_t(y + 2 + lh - 3);
      g.setFont(uiFontSmall());
      if (read) {
        g.setTextColor(accentText(), fill);
        drawText(g, str::kReadMark, x2, y2);
        x2 = int16_t(x2 + g.textWidth(str::kReadMark));
        if (author[0]) {
          g.setTextColor(p.muted, fill);
          drawText(g, str::kMenuHeadSep, x2, y2);
          x2 = int16_t(x2 + g.textWidth(str::kMenuHeadSep));
        }
      }
      g.setTextColor(p.muted, fill);
      if (author[0]) drawClipped(g, author, x2, y2, int16_t(230 - x2));
    }
  }
  if (lastStatus_ == Status::Truncated) {  // na linha livre embaixo da lista (rowsPerPage)
    const Rect note{4, int16_t(kHeaderH + rows * kRowH + 2), 232, int16_t(kRowH - 4)};
    drawCard(g, note);
    useUiFont(g, p.muted, p.panel);
    g.setFont(uiFontSmall());
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    drawText(g, str::kListTruncated, note.x + note.w / 2, note.y + note.h / 2);
    g.setTextDatum(lgfx::textdatum_t::top_left);
  }

  // Rodapé sobre o painel (os cantos dos botões não ficam sobre a imagem de fundo).
  g.fillRect(0, kScreenH - kFooterH, kScreenW, kFooterH, p.panel);
  g.drawFastHLine(0, kScreenH - kFooterH, kScreenW, p.panelBorder);
  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  static const char* const kFoot[kBtnCount] = {str::kUp, str::kPrevPage, str::kNextPage, str::kMenuShort};
  const bool small = groupNeedsSmallFont(g, b[0], kFoot, kBtnCount);  // uma fonte só no rodapé
  drawButtonOn(g, b[kBtnUp], kFoot[kBtnUp], p.panel, !atRoot, false, small);
  drawButtonOn(g, b[kBtnPrev], kFoot[kBtnPrev], p.panel, page_ > 0, false, small);
  drawButtonOn(g, b[kBtnNext], kFoot[kBtnNext], p.panel, page_ + 1 < pageCount(), false, small);
  drawButtonOn(g, b[kBtnMenu], kFoot[kBtnMenu], p.panel, true, false, small);
  useUiFont(g);
  if (menuOpen_) drawMenu();
  else if (sortOpen_) drawSortMenu();
}

void LibraryScreen::loadCards() {
  const int32_t key = int32_t(page_);
  if (s_cardsKey == key) return;
  s_cardsKey = key;
  const uint8_t rows = rowsPerPage();
  epub::BookInfo* info = nullptr;  // ~450 B: no heap, só durante a carga
  const uint32_t t0 = millis();
  for (uint8_t r = 0; r < rows && r < sizeof s_cards / sizeof s_cards[0]; ++r) {
    EpubCard& c = s_cards[r];
    c = EpubCard{};
    const library::Entry* ep = entryAtSlot(size_t(page_) * rows + r);
    if (!ep) continue;
    const library::Entry& e = *ep;
    const bool comic = e.format == library::BookFormat::Comic;
    if (e.kind == library::EntryKind::Collection || (e.format != library::BookFormat::Epub && !comic)) continue;
    char path[kPathMax];
    if (snprintf(path, sizeof path, "%s/%s", folder_, e.name) >= int(sizeof path)) continue;
    std::unique_ptr<store::File> f = ctx_.sd.open(path, store::OpenMode::Read);
    if (!f || store::computeBookId(*f, c.id) != Status::Ok) continue;
    if (comic) {  // título = nome do arquivo; a capa vem de dentro do .cydq para o cache, uma vez
      c.valid = true;
      c.thumb = comicThumb(*f, c.id);
      continue;
    }
    f.reset();
    if (!info) info = new (std::nothrow) epub::BookInfo;
    if (!info || epub::loadIndex(ctx_.sd, c.id, *info) != Status::Ok) continue;
    c.valid = true;
    strlcpy(c.title, info->title, sizeof c.title);  // "" -> nome do arquivo (RF-19)
    strlcpy(c.author, info->author, sizeof c.author);
    char thumb[store::kBookPathMax];
    store::bookThumbPath(c.id, thumb);
    c.thumb = ctx_.sd.exists(thumb);
  }
  delete info;
  log_i("biblioteca: metadados da pagina %u em %lu ms", unsigned(page_), (unsigned long)(millis() - t0));
}

// Quadrinho (issue #54): copia a miniatura de dentro do .cydq para thumb.565 (o mesmo cache da capa do EPUB).
bool LibraryScreen::comicThumb(store::File& f, store::BookId id) {
  char thumb[store::kBookPathMax];
  store::bookThumbPath(id, thumb);
  if (ctx_.sd.exists(thumb)) return true;
  constexpr size_t kPx = size_t(kThumbW) * kThumbH;
  uint8_t* buf = static_cast<uint8_t*>(malloc(kThumbHeader + kPx * 2));
  if (!buf) return false;
  comic::ComicFile cf;
  uint16_t w = 0, h = 0;
  bool ok = cf.open(f) == Status::Ok &&
            cf.readThumb(reinterpret_cast<uint16_t*>(buf + kThumbHeader), kThumbW, kThumbH, w, h) == Status::Ok;
  if (ok) {
    memcpy(buf, "T565", 4);
    buf[4] = uint8_t(w), buf[5] = uint8_t(w >> 8), buf[6] = uint8_t(h), buf[7] = uint8_t(h >> 8);
    char dir[store::kBookPathMax];
    store::bookDirPath(id, dir);
    ok = ctx_.sd.mkdirs(dir) &&
         store::writeAtomically(ctx_.sd, thumb, buf, kThumbHeader + size_t(w) * h * 2) == Status::Ok;
  }
  free(buf);
  return ok;
}

// Miniatura da capa no lugar do ícone (área de 26x34 centrada na coluna do ícone).
bool LibraryScreen::drawThumb(store::BookId id, int16_t y) {
  uint16_t* buf = static_cast<uint16_t*>(malloc(size_t(kThumbW) * kThumbH * 2));
  if (!buf) return false;
  uint16_t w = 0, h = 0;
  const bool ok = loadCoverThumb(ctx_.sd, id, buf, w, h);
  if (ok) {
    auto& g = ctx_.display.gfx();
    const int16_t x = int16_t(9 + (kThumbW - w) / 2), ty = int16_t(y + 3 + (kThumbH - h) / 2);
    g.pushImage(x, ty, w, h, reinterpret_cast<const lgfx::swap565_t*>(buf));
    g.drawRect(x - 1, ty - 1, w + 2, h + 2, pal().panelBorder);
  }
  free(buf);
  return ok;
}

void LibraryScreen::drawMenu() {
  auto& g = ctx_.display.gfx();
  drawWindow(g, kMenuWin, str::kMenuTitle);
  char sortLabel[32];
  snprintf(sortLabel, sizeof sortLabel, str::kSortFmt, sortName(ctx_.settings.librarySort));
  const char* const labels[kMiCount] = {sortLabel,          str::kMenuWifiBooks, str::kSettingsTitle,
                                        str::kMenuSleep,    str::kMenuPowerOff,  str::kBtnDiagnostic,
                                        str::kMenuClose};
  for (uint8_t i = 0; i < kMiCount; ++i) {
    // Metades lado a lado (Dormir | Desligar, Diagnóstico | Fechar): uma fonte só por linha.
    const bool small = i >= kMiSleep && groupNeedsSmallFont(g, menuButton(i), &labels[i - (i - kMiSleep) % 2], 2);
    drawButtonOn(g, menuButton(i), labels[i], pal().panel, true, false, small);
  }
  useUiFont(g);
}

void LibraryScreen::drawSortMenu() {
  auto& g = ctx_.display.gfx();
  drawWindow(g, kSortWin, str::kSortTitle);
  for (uint8_t i = 0; i < 3; ++i)
    drawButtonOn(g, sortButton(i), sortName(kSortOrder[i]), pal().panel, true,
                 ctx_.settings.librarySort == kSortOrder[i]);
  useUiFont(g);
}

// Escolher a ordem grava nas configurações (biblioteca.ordem) e reordena já, voltando à 1ª página.
Nav LibraryScreen::sortMenuTap(int16_t x, int16_t y) {
  for (uint8_t i = 0; i < 3; ++i) {
    if (!sortButton(i).contains(x, y)) continue;
    sortOpen_ = false;
    if (ctx_.settings.librarySort != kSortOrder[i]) {
      ctx_.settings.librarySort = kSortOrder[i];
      ctx_.settingsDirty = true;
      ctx_.changes |= chg::kSave;
      page_ = 0;
      if (reload(false) == Status::IoError) return Nav::CardError;
    }
    draw();
    return Nav::None;
  }
  if (!kSortWin.contains(x, y)) {  // fora da janela: fecha
    sortOpen_ = false;
    draw();
  }
  return Nav::None;
}

Nav LibraryScreen::menuTap(int16_t x, int16_t y) {
  for (uint8_t i = 0; i < kMiCount; ++i) {
    if (!menuButton(i).contains(x, y)) continue;
    menuOpen_ = false;
    switch (i) {
      case kMiWifi: return Nav::WifiBooks;
      case kMiSort:
        sortOpen_ = true;
        draw();  // a lista por baixo, sem o menu; a janela "Ordenar por" por cima
        return Nav::None;
      case kMiSettings: return Nav::Settings;
      case kMiDiag: return Nav::Diagnostic;
      case kMiSleep: return Nav::Sleep;
      case kMiPowerOff: return Nav::PowerOff;
      default: draw(); return Nav::None;
    }
  }
  if (!kMenuWin.contains(x, y)) {  // fora da janela: fecha
    menuOpen_ = false;
    draw();
  }
  return Nav::None;
}

Nav LibraryScreen::onTap(int16_t x, int16_t y) {
  if (menuOpen_) return menuTap(x, y);
  if (sortOpen_) return sortMenuTap(x, y);
  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  if (b[kBtnUp].contains(x, y)) {
    if (goUp()) {
      if (reload() == Status::IoError) return Nav::CardError;
      draw();
    }
    return Nav::None;
  }
  if (b[kBtnPrev].contains(x, y)) {
    if (page_ > 0) {
      --page_;
      draw();
    }
    return Nav::None;
  }
  if (b[kBtnNext].contains(x, y)) {
    if (page_ + 1 < pageCount()) {
      ++page_;
      draw();
    }
    return Nav::None;
  }
  if (b[kBtnMenu].contains(x, y)) {
    menuOpen_ = true;
    drawMenu();
    return Nav::None;
  }

  if (y < kHeaderH || y >= 320 - kFooterH) return Nav::None;
  if ((y - kHeaderH) / kRowH >= rowsPerPage()) return Nav::None;  // a linha do aviso de pasta grande
  const size_t slot = size_t(page_) * rowsPerPage() + size_t((y - kHeaderH) / kRowH);
  if (slot >= slotCount()) return Nav::None;
  const library::Entry* ep = entryAtSlot(slot);
  if (!ep) {  // "Continuar lendo": o último livro aberto
    strlcpy(selected_, continuePath_, sizeof selected_);
    return Nav::OpenBook;
  }
  const library::Entry& e = *ep;
  const size_t need = strlen(folder_) + 1 + strlen(e.name) + 1;
  // Não abre: avisa na barra de título até o próximo desenho da lista.
  auto refuse = [&](const char* why) {
    drawHeader(ctx_.display.gfx(), why);
    return Nav::None;
  };
  if (need > kPathMax) return refuse(str::kPathTooLong);  // caminho longo demais para o store
  if (e.kind == library::EntryKind::Collection) {
    if (depth() >= kMaxDepth) return refuse(str::kTooDeep);
    strcat(folder_, "/");
    strcat(folder_, e.name);
    page_ = 0;
    if (reload() == Status::IoError) return Nav::CardError;
    draw();
    return Nav::None;
  }
  strlcpy(selected_, folder_, sizeof selected_);  // `need` já garantiu que cabe
  strlcat(selected_, "/", sizeof selected_);
  strlcat(selected_, e.name, sizeof selected_);
  return Nav::OpenBook;
}

}  // namespace cyd::ui
