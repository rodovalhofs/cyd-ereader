// Desenha uma layout::Page em faixas de 240x40 com DMA em pingue-pongue (arquitetura §6).
// Padrão (issue #3): as faixas saem do layout::PageText (página decodificada uma vez); sem cache válido
// (ou no build CYD_PERF_LEGACY=1) cada linha é relida do fluxo em cada faixa que cruza, como na fase 1.
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "flow/FlowSource.h"
#include "layout/Layout.h"
#include "layout/PageText.h"
#include "theme/Theme.h"

namespace cyd::hal {
class CydDisplay;
}

namespace cyd::ui {

class ReadingFont;

struct RenderTimes {
  uint32_t drawUs = 0;  // desenho nos sprites (inclui ler bitmaps de glifo, da RAM ou do SD)
  uint32_t sendUs = 0;  // tempo bloqueado esperando/disparando o DMA
};

class PageRenderer {
 public:
  PageRenderer(hal::CydDisplay& display, ReadingFont& font) : display_(display), font_(font) {}
  // text = cache da página (nullptr ou de outra página -> lê do fluxo). A FlowSource pode ser
  // reposicionada; quem chama não deve depender da posição dela.
  // maxY: só as faixas que começam acima de maxY são desenhadas e enviadas (menu de leitura aberto na parte de
  // baixo: a página aparece em cima sem apagar o menu). percent = rodapé (0..100, do livro inteiro).
  RenderTimes render(const layout::Page& page, const layout::PageText* text, flow::FlowSource& flow,
                     const layout::Params& params, uint8_t percent, uint16_t maxY = 0xFFFF);
  // Desenha só a faixa k (y0 = 40k) no sprite dado, sem enviar (captura de tela pelo comando "shot").
  void drawBand(const layout::Page& page, const layout::PageText* text, flow::FlowSource& flow,
                const layout::Params& params, uint8_t percent, uint8_t k, lgfx::LGFX_Sprite& spr);
  // Cores da página (leitura.cores; nunca imagem de tema). Padrão: claro (o da 0.2.0).
  void setColors(const theme::ReadingPalette& c) { colors_ = c; }
  // Desenho rápido de glifos (font::blitAlpha8) quando a fonte está mapeada em memória (flash/RAM). false:
  // sempre pelo drawChar da LovyanGFX (comparação A/B; o build CYD_PERF_LEGACY=1 nunca usa o rápido).
  void setFastGlyphs(bool on) { fastGlyphs_ = on; }
  bool fastGlyphs() const { return fastGlyphs_; }

 private:
  hal::CydDisplay& display_;
  ReadingFont& font_;
  theme::ReadingPalette colors_{0xFFFF, 0x0000, 0x7BEF};
  bool fastGlyphs_ = true;
  uint16_t lut_[256] = {};  // cores pré-misturadas de colors_.fg sobre colors_.bg (bytes trocados)
  uint16_t lutFg_ = 0, lutBg_ = 0;
  bool lutValid_ = false;
};

}  // namespace cyd::ui
