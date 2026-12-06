#include "ui/TocView.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "hal/CydDisplay.h"
#include "ui/EpubBook.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

enum FooterBtn : uint8_t { kBtnPrev, kBtnBack, kBtnNext, kBtnCount };

// Passagem pelo sumário: acha a entrada do capítulo corrente (a última com spineIndex <= capítulo).
struct FindCtx {
  uint16_t chapter;
  int32_t idx = 0;
  int32_t found = -1;
};
bool findVisit(const epub::TocEntry& e, void* p) {
  auto* c = static_cast<FindCtx*>(p);
  if (e.spineIndex <= c->chapter) c->found = c->idx;
  ++c->idx;
  return true;
}

}  // namespace

Status TocView::loadPage() {
  rows_ = 0;
  const uint32_t first = uint32_t(page_) * kRows;
  if (spineMode_) {
    for (uint8_t r = 0; r < kRows && first + r < count_; ++r) {
      Row& row = row_[r];
      row.spine = uint16_t(first + r);
      row.level = 0;
      snprintf(row.title, sizeof row.title, str::kChapterFmt, unsigned(first + r + 1));
      ++rows_;
    }
    return Status::Ok;
  }
  struct Ctx {
    uint32_t first;
    uint32_t idx;
    TocView::Row* rows;
    uint8_t* n;
  } c{first, 0, row_, &rows_};
  const Status st = book_.forEachToc(
      [](const epub::TocEntry& e, void* p) {
        auto* c = static_cast<Ctx*>(p);
        if (c->idx++ < c->first) return true;
        TocView::Row& r = c->rows[*c->n];
        r.spine = e.spineIndex;
        r.level = e.level;
        strlcpy(r.title, e.title[0] ? e.title : str::kUntitled, sizeof r.title);
        return ++*c->n < TocView::kRows;
      },
      &c);
  return st;
}

Status TocView::enter() {
  const epub::BookInfo& info = book_.info();
  spineMode_ = info.tocCount == 0;
  count_ = spineMode_ ? info.spineCount : info.tocCount;
  current_ = -1;
  if (spineMode_) {
    current_ = book_.chapter();
  } else {
    FindCtx f{book_.chapter()};
    const Status st = book_.forEachToc(&findVisit, &f);
    if (st != Status::Ok) return st;
    current_ = f.found;
  }
  page_ = current_ > 0 ? uint16_t(current_ / kRows) : 0;
  const Status st = loadPage();
  if (st != Status::Ok) return st;
  draw();
  return Status::Ok;
}

void TocView::draw() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  char pg[16];
  snprintf(pg, sizeof pg, str::kPageFmt, unsigned(page_ + 1), unsigned(pageCount()));
  drawHeader(g, str::kTocTitle, pg);
  const int16_t listY = kHeaderH, listH = kScreenH - kHeaderH - kFooterH;
  g.fillRect(0, listY, kScreenW, listH, p.bg);
  const int16_t ty = (kRowH - 4 - uiLineHeight()) / 2;
  if (count_ == 0) {
    useUiFont(g, p.muted, p.bg);
    drawWrapped(g, str::kTocEmpty, 12, listY + 24, 216, 1);
  }
  for (uint8_t r = 0; r < rows_; ++r) {
    const Row& row = row_[r];
    const int16_t y = kHeaderH + r * kRowH;
    const bool alt = (r & 1) != 0;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    drawCard(g, Rect{4, int16_t(y + 2), 232, int16_t(kRowH - 4)}, alt);
    const bool cur = int32_t(page_) * kRows + r == current_;
    if (cur) g.fillRect(6, y + 6, 4, kRowH - 12, p.accent);  // capítulo corrente
    const int16_t indent = int16_t(12 * (row.level < 3 ? row.level : 3));
    useUiFont(g, cur ? p.accent : p.fg, fill);
    drawClipped(g, row.title, 14 + indent, y + 2 + ty, 218 - indent);
  }
  g.fillRect(0, kScreenH - kFooterH, kScreenW, kFooterH, p.panel);
  g.drawFastHLine(0, kScreenH - kFooterH, kScreenW, p.panelBorder);
  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  drawButtonOn(g, b[kBtnPrev], str::kPrevPage, p.panel, page_ > 0);
  drawButtonOn(g, b[kBtnBack], str::kBack, p.panel);
  drawButtonOn(g, b[kBtnNext], str::kNextPage, p.panel, page_ + 1 < pageCount());
  useUiFont(g);
}

int TocView::onTap(int16_t x, int16_t y) {
  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  if (b[kBtnBack].contains(x, y)) return kClose;
  if (b[kBtnPrev].contains(x, y) || b[kBtnNext].contains(x, y)) {
    const bool next = b[kBtnNext].contains(x, y);
    if (next ? page_ + 1 >= pageCount() : page_ == 0) return kNone;
    page_ = uint16_t(next ? page_ + 1 : page_ - 1);
    if (loadPage() != Status::Ok) rows_ = 0;
    draw();
    return kNone;
  }
  if (y < kHeaderH || y >= kScreenH - kFooterH) return kNone;
  const uint8_t r = uint8_t((y - kHeaderH) / kRowH);
  if (r >= rows_) return kNone;
  return row_[r].spine;
}

}  // namespace cyd::ui
