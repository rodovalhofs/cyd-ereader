#include "ui/BookmarkView.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include <new>

#include "hal/CydDisplay.h"
#include "hal/SdFileSystem.h"
#include "reader/ReaderSession.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

// Rodapé: [<] [Voltar] [Apagar|Pronto] [>] — setas estreitas para os rótulos caberem (alvos >= 40x40, RNF-12).
enum FooterBtn : uint8_t { kBtnPrev, kBtnBack, kBtnDelete, kBtnNext, kBtnCount };
constexpr int16_t kFootY = kScreenH - kFooterH + 2;
constexpr Rect kFooter[kBtnCount] = {
    {4, kFootY, 40, kFooterH - 4},
    {48, kFootY, 70, kFooterH - 4},
    {122, kFootY, 70, kFooterH - 4},
    {196, kFootY, 40, kFooterH - 4},
};
// Modo apagar: só a coluna do "x" apaga; depois de cada remoção a lista sobe, e um 2º toque logo em seguida
// (toque duplo, repique) cairia no marcador seguinte — fica ignorado por kRemoveSettleMs.
constexpr int16_t kDeleteX = 196;
constexpr uint32_t kRemoveSettleMs = 300;

}  // namespace

Status BookmarkView::enter(store::BookId id) {
  leave();
  list_.reset(new (std::nothrow) store::BookmarkList);
  if (!list_) return Status::NoMemory;
  const Status st = store::loadBookmarks(ctx_.sd, id, *list_);
  if (st != Status::Ok && st != Status::NotFound && st != Status::Corrupt) {
    list_.reset();
    return st;
  }
  id_ = id;
  page_ = 0;
  deleting_ = false;
  draw();
  return Status::Ok;
}

void BookmarkView::leave() {
  list_.reset();
  deleting_ = false;
}

const store::Bookmark* BookmarkView::at(int i) const {
  if (!list_ || i < 0 || i >= list_->count) return nullptr;
  return &list_->items[i];
}

uint16_t BookmarkView::pageCount() const {
  const uint8_t n = list_ ? list_->count : 0;
  return n == 0 ? 1 : uint16_t((n + kRows - 1) / kRows);
}

void BookmarkView::draw() {
  if (!list_) return;
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  char pg[16];
  snprintf(pg, sizeof pg, str::kPageFmt, unsigned(page_ + 1), unsigned(pageCount()));
  drawHeader(g, deleting_ ? str::kBookmarksDeleteTitle : str::kBookmarksTitle, pg);
  const int16_t listY = kHeaderH, listH = kScreenH - kHeaderH - kFooterH;
  g.fillRect(0, listY, kScreenW, listH, p.bg);
  if (list_->count == 0) {
    useUiFont(g, p.muted, p.bg);
    drawWrapped(g, str::kBookmarksEmpty, 12, listY + 24, 216, 1);
  }
  const int16_t lh = int16_t(uiLineHeight());
  for (uint8_t r = 0; r < kRows; ++r) {
    const int i = int(page_) * kRows + r;
    if (i >= list_->count) break;
    const store::Bookmark& b = list_->items[i];
    const int16_t y = kHeaderH + r * kRowH;
    const bool alt = (r & 1) != 0;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    drawCard(g, Rect{4, int16_t(y + 2), 232, int16_t(kRowH - 4)}, alt);
    const int16_t textW = deleting_ ? 186 : 214;
    // Linha 1: o começo da página; linha 2 (fonte pequena): "12% · Capítulo".
    useUiFont(g, p.fg, fill);
    drawClipped(g, b.snippet[0] ? b.snippet : str::kBookmarkNoText, 12, y + 2, textW);
    char meta[8 + store::kBookmarkLabelMax];
    const unsigned pct = reader::footerPercent(b.permille, b.permille >= 1000);
    if (b.label[0]) snprintf(meta, sizeof meta, "%u%%%s%s", pct, str::kMenuHeadSep, b.label);
    else snprintf(meta, sizeof meta, "%u%%", pct);
    g.setFont(uiFontSmall());
    g.setTextColor(p.muted, fill);
    drawClipped(g, meta, 12, y + 2 + lh - 3, textW);
    if (deleting_) {  // "x" à direita: o toque apaga
      useUiFont(g, accentText(), fill);
      g.setTextDatum(lgfx::textdatum_t::middle_center);
      g.drawString("x", 218, y + kRowH / 2);
      g.setTextDatum(lgfx::textdatum_t::top_left);
    }
  }
  g.fillRect(0, kScreenH - kFooterH, kScreenW, kFooterH, p.panel);
  g.drawFastHLine(0, kScreenH - kFooterH, kScreenW, p.panelBorder);
  static const char* const kWords[3] = {str::kBack, str::kBookmarksDelete, str::kBookmarksDone};
  const bool small = groupNeedsSmallFont(g, kFooter[kBtnBack], kWords, 3);  // uma fonte só no rodapé
  drawButtonOn(g, kFooter[kBtnPrev], str::kPrevPage, p.panel, page_ > 0, false, small);
  drawButtonOn(g, kFooter[kBtnBack], str::kBack, p.panel, true, false, small);
  drawButtonOn(g, kFooter[kBtnDelete], deleting_ ? str::kBookmarksDone : str::kBookmarksDelete, p.panel,
               deleting_ || list_->count > 0, deleting_, small);
  drawButtonOn(g, kFooter[kBtnNext], str::kNextPage, p.panel, page_ + 1 < pageCount(), false, small);
  useUiFont(g);
}

int BookmarkView::onTap(int16_t x, int16_t y) {
  if (!list_) return kClose;
  if (kFooter[kBtnBack].contains(x, y)) return kClose;
  if (kFooter[kBtnDelete].contains(x, y)) {
    if (!deleting_ && list_->count == 0) return kNone;
    deleting_ = !deleting_;
    draw();
    return kNone;
  }
  if (kFooter[kBtnPrev].contains(x, y) || kFooter[kBtnNext].contains(x, y)) {
    const bool next = kFooter[kBtnNext].contains(x, y);
    if (next ? page_ + 1 >= pageCount() : page_ == 0) return kNone;
    page_ = uint16_t(next ? page_ + 1 : page_ - 1);
    draw();
    return kNone;
  }
  if (y < kHeaderH || y >= kScreenH - kFooterH) return kNone;
  const int i = int(page_) * kRows + (y - kHeaderH) / kRowH;
  if (i >= list_->count) return kNone;
  if (!deleting_) return i;
  if (x < kDeleteX || uint32_t(millis() - removedMs_) < kRemoveSettleMs) return kNone;
  list_->removeAt(uint8_t(i));
  if (store::saveBookmarks(ctx_.sd, id_, *list_) != Status::Ok) {
    // Não gravou: volta ao que está no cartão (a tela não mostra uma lista que não existe).
    log_w("marcadores: falha ao gravar a remocao");
    store::loadBookmarks(ctx_.sd, id_, *list_);
  }
  if (page_ >= pageCount()) page_ = uint16_t(pageCount() - 1);
  if (list_->count == 0) deleting_ = false;
  draw();
  removedMs_ = millis();
  return kNone;
}

}  // namespace cyd::ui
