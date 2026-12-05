#include "ui/PageRenderer.h"

#include <Arduino.h>
#include <stdio.h>

#include "hal/CydDisplay.h"
#include "reader/ReaderSession.h"
#include "ui/ReadingFont.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {
constexpr char32_t kSoftHyphen = 0x00AD;
constexpr char32_t kReplacement = 0xFFFD;
}  // namespace

void PageRenderer::drawLine(lgfx::LGFX_Sprite& spr, const layout::Line& line, flow::FlowSource& flow,
                            const layout::Params& p, int16_t y0) {
  if (flow.seek(line.start) != Status::Ok) return;
  const font::FontMetrics& fm = font_.metrics();
  const int32_t cw = int32_t(p.width) - p.marginL - p.marginR;
  const int32_t indent = (line.firstOfBlock && int32_t(p.indentPx) < cw) ? p.indentPx : 0;
  int32_t x = p.marginL + indent;
  const int32_t avail = cw - indent;
  // Justificação: o espaço que sobra é dividido entre os espaços internos (as contas do layout excluem os
  // espaços do começo e do fim da linha).
  int32_t extra = 0;
  if (p.justify && !line.lastOfBlock && line.spaces > 0 && avail > int32_t(line.width)) extra = avail - line.width;
  const int32_t y = int32_t(line.y) - y0;
  uint8_t spaceIdx = 0;
  bool seenWord = false;
  for (;;) {
    const flow::Item it = flow.next();
    if (it.kind != flow::ItemKind::Char || it.offset >= line.end) break;
    char32_t cp = it.cp;
    if (cp == U' ' || cp == U'\t') {
      if (!seenWord) continue;
      x += fm.advance(U' ');
      if (extra && spaceIdx < line.spaces) {
        x += (extra * (spaceIdx + 1)) / line.spaces - (extra * spaceIdx) / line.spaces;
      }
      ++spaceIdx;
      continue;
    }
    if (cp == kSoftHyphen || cp < 0x20) continue;
    seenWord = true;
    char32_t glyph = cp;
    if (glyph > 0xFFFF || !fm.has(glyph)) glyph = fm.has(kReplacement) ? kReplacement : U'?';
    spr.drawChar(uint16_t(glyph), x, y);
    x += fm.advance(cp);
  }
  if (line.hyphenated) spr.drawChar(uint16_t(U'-'), x, y);
}

RenderTimes PageRenderer::render(const layout::Page& page, flow::FlowSource& flow, const layout::Params& p,
                                 uint16_t permille) {
  RenderTimes t;
  if (display_.bandCount() == 0) return t;  // display não iniciou (o App já parou em erro): nada a desenhar
  const uint16_t bandH = hal::CydDisplay::kBandH;
  const uint16_t screenH = hal::CydDisplay::kH;
  const int32_t lh = font_.metrics().lineHeight();
  const int32_t footerTop = int32_t(p.height) - p.footerHeight;
  char footer[8];
  snprintf(footer, sizeof footer, str::kPercentFmt, unsigned(reader::footerPercent(permille, page.atEnd)));

  display_.beginFrame();
  for (uint16_t y0 = 0, k = 0; y0 < screenH; y0 += bandH, ++k) {
    uint32_t t0 = micros();
    const uint8_t bi = uint8_t(k % display_.bandCount());
    lgfx::LGFX_Sprite& spr = display_.bandSprite(bi);
    spr.fillScreen(color::kBg);
    spr.setFont(font_.gfxFont());
    spr.setTextSize(1);
    spr.setTextColor(color::kFg, color::kBg);
    for (uint8_t i = 0; i < page.count; ++i) {
      const layout::Line& line = page.lines[i];
      if (int32_t(line.y) + lh <= int32_t(y0) || int32_t(line.y) >= int32_t(y0) + bandH) continue;
      drawLine(spr, line, flow, p, int16_t(y0));
    }
    if (p.footerHeight > 0 && footerTop < int32_t(y0) + bandH && int32_t(p.height) > int32_t(y0)) {
      spr.setFont(uiFont());
      spr.setTextColor(color::kMuted, color::kBg);
      spr.setTextDatum(lgfx::textdatum_t::top_center);
      const int32_t fy = footerTop + (int32_t(p.footerHeight) - uiLineHeight()) / 2 - y0;
      spr.drawString(footer, hal::CydDisplay::kW / 2, fy);
      spr.setTextDatum(lgfx::textdatum_t::top_left);
    }
    const uint32_t t1 = micros();
    t.drawUs += t1 - t0;
    display_.pushBand(y0, bi);
    t.sendUs += micros() - t1;
  }
  const uint32_t t2 = micros();
  display_.endFrame();
  t.sendUs += micros() - t2;
  return t;
}

}  // namespace cyd::ui
