#include "ui/PageRenderer.h"

#include <Arduino.h>
#include <stdio.h>

#include "font/GlyphBlit.h"
#include "hal/CydDisplay.h"
#include "perf_flags.h"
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
  void glyph(uint16_t cp, int16_t x, int16_t y, uint8_t style) override {
    s_.drawChar(cp, x, y);
    if (style & layout::kGlyphBold) s_.drawChar(cp, x + 1, y);  // negrito sintético (itálico: só no rápido)
  }

 private:
  lgfx::LGFX_Sprite& s_;
};

// Glifos direto no buffer RGB565 da faixa (font::blitAlpha8), lendo o bitmap do VLW mapeado (flash ou RAM).
// Mesmas posições do VLWfont::drawChar da LovyanGFX: x + dX, y + (maxAscent - dY). Glifo ausente na fonte
// (ou entrada inconsistente) vai pelo caminho da LovyanGFX.
class FastSink : public layout::GlyphSink {
 public:
  FastSink(lgfx::LGFX_Sprite& s, const lgfx::VLWfont& f, const uint8_t* vlw, uint32_t len, const uint16_t* lut)
      : s_(s),
        f_(f),
        vlw_(vlw),
        len_(len),
        lut_(lut),
        buf_(static_cast<uint16_t*>(s.getBuffer())),
        w_(s.width()),
        h_(s.height()) {}
  void glyph(uint16_t cp, int16_t x, int16_t y, uint8_t style) override {
    if (cp == 0x20) return;  // espaço: a faixa já está com a cor de fundo
    uint16_t gi = 0;
    font::VlwGlyph g;
    if (buf_ && f_.gBitmap && f_.getUnicodeIndex(cp, &gi) && font::vlwGlyphHeader(vlw_, len_, gi, g) &&
        g.width >= 0 && g.width < 256 && g.height >= 0 && g.height < 0x10000) {
      const uint32_t off = f_.gBitmap[gi];
      const uint64_t need = uint64_t(g.width) * uint64_t(g.height);
      if (off <= len_ && need <= len_ - off) {
        const int gx = x + g.dX, gy = y + int32_t(f_.maxAscent) - g.dY;
        if (style == 0) {
          font::blitAlpha8(buf_, w_, h_, gx, gy, vlw_ + off, g.width, g.height, lut_);
        } else {  // EPUB: negrito/itálico sintéticos (a base do glifo fica na linha dY do bitmap)
          font::blitAlpha8Styled(buf_, w_, h_, gx, gy, vlw_ + off, g.width, g.height, lut_,
                                 (style & layout::kGlyphBold) != 0, (style & layout::kGlyphItalic) != 0, g.dY);
        }
        return;
      }
    }
    s_.drawChar(cp, x, y);
    if (style & layout::kGlyphBold) s_.drawChar(cp, x + 1, y);
  }

 private:
  lgfx::LGFX_Sprite& s_;
  const lgfx::VLWfont& f_;
  const uint8_t* vlw_;
  uint32_t len_;
  const uint16_t* lut_;
  uint16_t* buf_;
  int w_, h_;
};

}  // namespace

void PageRenderer::drawBand(const layout::Page& page, const layout::PageText* text, flow::FlowSource& flow,
                            const layout::Params& p, uint8_t percent, uint8_t k, lgfx::LGFX_Sprite& spr) {
  const uint16_t bandH = hal::CydDisplay::kBandH;
  const uint16_t y0 = uint16_t(k * bandH);
  const int32_t footerTop = int32_t(p.height) - p.footerHeight;
  spr.fillScreen(colors_.bg);
  spr.setFont(font_.gfxFont());
  spr.setTextSize(1);
  spr.setTextColor(colors_.fg, colors_.bg);
  // Erro de E/S só é possível relendo do fluxo (sem cache): a faixa sai com o que deu para desenhar e o
  // próximo next()/prev() reporta o erro ao leitor.
  const uint8_t* vlw = font_.mappedData();
  if (!kPerfLegacy && fastGlyphs_ && vlw && spr.getBuffer() && spr.getColorDepth() == lgfx::rgb565_2Byte) {
    if (!lutValid_ || lutFg_ != colors_.fg || lutBg_ != colors_.bg) {
      font::buildBlendLut565(colors_.fg, colors_.bg, lut_, true);  // sprite de 16 bits: bytes trocados
      lutFg_ = colors_.fg;
      lutBg_ = colors_.bg;
      lutValid_ = true;
    }
    FastSink sink(spr, font_.vlw(), vlw, font_.mappedLen(), lut_);
    layout::drawBand(page, text, flow, font_.metrics(), p, int16_t(y0), bandH, sink);
  } else {
    SpriteSink sink(spr);
    layout::drawBand(page, text, flow, font_.metrics(), p, int16_t(y0), bandH, sink);
  }
  if (p.footerHeight > 0 && footerTop < int32_t(y0) + bandH && int32_t(p.height) > int32_t(y0)) {
    char footer[8];
    snprintf(footer, sizeof footer, str::kPercentFmt, unsigned(percent));
    spr.setFont(uiFont());
    spr.setTextColor(colors_.muted, colors_.bg);
    spr.setTextDatum(lgfx::textdatum_t::top_center);
    const int32_t fy = footerTop + (int32_t(p.footerHeight) - uiLineHeight()) / 2 - y0;
    spr.drawString(footer, hal::CydDisplay::kW / 2, fy);
    spr.setTextDatum(lgfx::textdatum_t::top_left);
  }
}

RenderTimes PageRenderer::render(const layout::Page& page, const layout::PageText* text, flow::FlowSource& flow,
                                 const layout::Params& p, uint8_t percent, uint16_t maxY) {
  RenderTimes t;
  if (display_.bandCount() == 0) return t;  // display não iniciou (o App já parou em erro): nada a desenhar
  const uint16_t bandH = hal::CydDisplay::kBandH;
  const uint16_t screenH = hal::CydDisplay::kH;

  display_.beginFrame();
  for (uint16_t y0 = 0, k = 0; y0 < screenH && y0 < maxY; y0 += bandH, ++k) {
    uint32_t t0 = micros();
    const uint8_t bi = uint8_t(k % display_.bandCount());
    lgfx::LGFX_Sprite& spr = display_.bandSprite(bi);
    drawBand(page, text, flow, p, percent, uint8_t(k), spr);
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
