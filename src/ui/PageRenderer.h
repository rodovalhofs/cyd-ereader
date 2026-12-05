// Desenha uma layout::Page em faixas de 240x40 com DMA em pingue-pongue (arquitetura §6).
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "flow/FlowSource.h"
#include "layout/Layout.h"

namespace cyd::hal {
class CydDisplay;
}

namespace cyd::ui {

class ReadingFont;

struct RenderTimes {
  uint32_t drawUs = 0;  // desenho nos sprites (inclui ler bitmaps de glifo do SD)
  uint32_t sendUs = 0;  // tempo bloqueado esperando/disparando o DMA
};

class PageRenderer {
 public:
  PageRenderer(hal::CydDisplay& display, ReadingFont& font) : display_(display), font_(font) {}
  // A FlowSource é reposicionada (seek) linha a linha; quem chama não deve depender da posição dela.
  RenderTimes render(const layout::Page& page, flow::FlowSource& flow, const layout::Params& params,
                     uint16_t permille);

 private:
  void drawLine(lgfx::LGFX_Sprite& spr, const layout::Line& line, flow::FlowSource& flow, const layout::Params& params,
                int16_t y0);

  hal::CydDisplay& display_;
  ReadingFont& font_;
};

}  // namespace cyd::ui
