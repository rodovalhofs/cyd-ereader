#include "ui/LibraryScreen.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "hal/CydDisplay.h"
#include "hal/SdFileSystem.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {
// Memória da listagem alocada uma vez (estática): arena de nomes + vetor de entradas.
char s_arena[LibraryScreen::kArenaBytes];
library::Entry s_entries[LibraryScreen::kMaxEntries];

enum FooterBtn : uint8_t { kBtnUp, kBtnPrev, kBtnNext, kBtnDiag, kBtnCount };
}  // namespace

LibraryScreen::LibraryScreen(UiContext& ctx)
    : ctx_(ctx), listing_(s_arena, sizeof s_arena, s_entries, kMaxEntries) {
  strcpy(folder_, kRoot);
  selected_[0] = '\0';
}

uint8_t LibraryScreen::rowsPerPage() const { return uint8_t((320 - kHeaderH - kFooterH) / kRowH); }

uint16_t LibraryScreen::pageCount() const {
  const size_t n = listing_.count();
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

Status LibraryScreen::reload(bool keepPage) {
  lastStatus_ = listing_.load(ctx_.sd, folder_);
  if (lastStatus_ == Status::NotFound && strcmp(folder_, kRoot) != 0) {
    // A coleção sumiu (cartão trocado?): volta à raiz.
    strcpy(folder_, kRoot);
    lastStatus_ = listing_.load(ctx_.sd, folder_);
  }
  if (!keepPage || page_ >= pageCount()) page_ = 0;
  if (lastStatus_ == Status::Truncated) log_w("biblioteca: listagem truncada em %s", folder_);
  return lastStatus_;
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
  clearScreen(g);
  const bool atRoot = strcmp(folder_, kRoot) == 0;
  const char* title = atRoot ? str::kLibrary : strrchr(folder_, '/') + 1;
  char pg[16];
  snprintf(pg, sizeof pg, str::kPageFmt, unsigned(page_ + 1), unsigned(pageCount()));
  drawHeader(g, title, pg);

  useUiFont(g);
  const uint8_t rows = rowsPerPage();
  const int16_t ty = (kRowH - uiLineHeight()) / 2;
  if (listing_.count() == 0) {
    const char* msg = (lastStatus_ == Status::NotFound) ? str::kNoBooksDir : str::kEmptyFolder;
    g.setTextColor(color::kMuted, color::kBg);
    drawWrapped(g, msg, 16, kHeaderH + 40, 208, 1);
    useUiFont(g);
  }
  for (uint8_t r = 0; r < rows; ++r) {
    const size_t i = size_t(page_) * rows + r;
    if (i >= listing_.count()) break;
    const library::Entry& e = listing_.at(i);
    const int16_t y = kHeaderH + r * kRowH;
    char label[136];
    strlcpy(label, e.kind == library::EntryKind::Collection ? str::kCollectionMark : "", sizeof label);
    strlcat(label, e.name, sizeof label);  // drawClipped corta com "..." o que não couber
    g.setTextColor(e.kind == library::EntryKind::Collection ? color::kAccent : color::kFg, color::kBg);
    drawClipped(g, label, 8, y + ty, 224);
    g.drawFastHLine(0, y + kRowH - 1, 240, color::kLine);
  }
  if (lastStatus_ == Status::Truncated) {
    g.setTextColor(color::kMuted, color::kBg);
    drawClipped(g, str::kListTruncated, 4, 320 - kFooterH - uiLineHeight() - 2, 232);
  }
  useUiFont(g);

  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  drawButton(g, b[kBtnUp], str::kUp, !atRoot);
  drawButton(g, b[kBtnPrev], str::kPrevPage, page_ > 0);
  drawButton(g, b[kBtnNext], str::kNextPage, page_ + 1 < pageCount());
  drawButton(g, b[kBtnDiag], str::kDiagShort);
}

Nav LibraryScreen::onTap(int16_t x, int16_t y) {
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
  if (b[kBtnDiag].contains(x, y)) return Nav::Diagnostic;

  if (y < kHeaderH || y >= 320 - kFooterH) return Nav::None;
  const size_t i = size_t(page_) * rowsPerPage() + size_t((y - kHeaderH) / kRowH);
  if (i >= listing_.count()) return Nav::None;
  const library::Entry& e = listing_.at(i);
  const size_t need = strlen(folder_) + 1 + strlen(e.name) + 1;
  if (need > kPathMax) return Nav::None;  // caminho longo demais para o store
  if (e.kind == library::EntryKind::Collection) {
    if (depth() >= kMaxDepth) return Nav::None;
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
