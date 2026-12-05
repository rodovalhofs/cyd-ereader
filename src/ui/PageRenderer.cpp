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

static_assert(hal::CydDisplay::kW <= 256, "PageText guarda x em 8 bits");

// Saída dos glifos no sprite da faixa (fonte e cores já configuradas).
class SpriteSink : public layout::GlyphSink {
 public:
  explicit SpriteSink(lgfx::LGFX_Sprite& s) : s_(s) {}
  void glyph(uint16_t cp, int16_t x, int16_t y) override { s_.drawChar(cp, x, y); }

 private:
  lgfx::LGFX_Sprite& s_;
};

}  // namespace

void PageRenderer::drawBand(const layout::Page& page, const layout::PageText* text, flow::FlowSource& flow,
                            const layout::Params& p, uint16_t permille, uint8_t k, lgfx::LGFX_Sprite& spr) {
  const uint16_t bandH = hal::CydDisplay::kBandH;
  const uint16_t y0 = uint16_t(k * bandH);
  const int32_t footerTop = int32_t(p.height) - p.footerHeight;
  spr.fillScreen(colors_.bg);
  spr.setFont(font_.gfxFont());
  spr.setTextSize(1);
  spr.setTextColor(colors_.fg, colors_.bg);
  SpriteSink sink(spr);
  // Erro de E/S só é possível relendo do fluxo (sem cache): a faixa sai com o que deu para desenhar e o
  // próximo next()/prev() reporta o erro ao leitor.
  layout::drawBand(page, text, flow, font_.metrics(), p, int16_t(y0), bandH, sink);
  if (p.footerHeight > 0 && footerTop < int32_t(y0) + bandH && int32_t(p.height) > int32_t(y0)) {
    char footer[8];
    snprintf(footer, sizeof footer, str::kPercentFmt, unsigned(reader::footerPercent(permille, page.atEnd)));
    spr.setFont(uiFont());
    spr.setTextColor(colors_.muted, colors_.bg);
    spr.setTextDatum(lgfx::textdatum_t::top_center);
    const int32_t fy = footerTop + (int32_t(p.footerHeight) - uiLineHeight()) / 2 - y0;
    spr.drawString(footer, hal::CydDisplay::kW / 2, fy);
    spr.setTextDatum(lgfx::textdatum_t::top_left);
  }
}

RenderTimes PageRenderer::render(const layout::Page& page, const layout::PageText* text, flow::FlowSource& flow,
                                 const layout::Params& p, uint16_t permille, uint16_t maxY) {
  RenderTimes t;
  if (display_.bandCount() == 0) return t;  // display não iniciou (o App já parou em erro): nada a desenhar
  const uint16_t bandH = hal::CydDisplay::kBandH;
  const uint16_t screenH = hal::CydDisplay::kH;

  display_.beginFrame();
  for (uint16_t y0 = 0, k = 0; y0 < screenH && y0 < maxY; y0 += bandH, ++k) {
    uint32_t t0 = micros();
    const uint8_t bi = uint8_t(k % display_.bandCount());
    lgfx::LGFX_Sprite& spr = display_.bandSprite(bi);
    drawBand(page, text, flow, p, permille, uint8_t(k), spr);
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
