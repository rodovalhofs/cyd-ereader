// Fonte de interface embutida na flash (ADR-0004 §3): Noto Sans VLW gerada por tools/fontgen.
// Troca de fonte em UMA linha: CYD_UI_FONT_PLACEHOLDER = 1 usa a efont (BSD-3, com Latin-1/Latin Ext-A) da
// LovyanGFX no lugar da Noto Sans — útil se src/ui/generated/UiFontNotoSans.h faltar.
#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#ifndef CYD_UI_FONT_PLACEHOLDER
#if __has_include("ui/generated/UiFontNotoSans.h")
#define CYD_UI_FONT_PLACEHOLDER 0
#else
#define CYD_UI_FONT_PLACEHOLDER 1
#endif
#endif

namespace cyd::ui {

bool loadUiFont();                // carrega as métricas da fonte da flash (~9 B/glifo de RAM)
const lgfx::IFont* uiFont();      // nunca nulo (Font0 se a carga falhar)
uint16_t uiLineHeight();          // altura de linha da fonte de interface, em px

}  // namespace cyd::ui
