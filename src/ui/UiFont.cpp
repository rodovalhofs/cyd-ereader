#include "ui/UiFont.h"

#if !CYD_UI_FONT_PLACEHOLDER
#include "ui/generated/UiFontNotoSans.h"
#endif

namespace cyd::ui {
namespace {
#if !CYD_UI_FONT_PLACEHOLDER
lgfx::PointerWrapper g_data;
lgfx::VLWfont g_font;
#endif
const lgfx::IFont* g_active = &lgfx::fonts::Font0;
uint16_t g_lineH = 8;
}  // namespace

bool loadUiFont() {
#if CYD_UI_FONT_PLACEHOLDER
  g_active = &lgfx::fonts::efontJA_12;  // efont (BSD-3); NUNCA lgfxJapan* (IPA) — ADR-0002
  g_lineH = 14;
  return true;
#else
  g_data.set(kUiFontNotoSans, kUiFontNotoSansSize);
  if (!g_font.loadFont(&g_data)) {
    g_active = &lgfx::fonts::Font0;
    g_lineH = 8;
    return false;
  }
  g_active = &g_font;
  g_lineH = g_font.yAdvance;
  return true;
#endif
}

const lgfx::IFont* uiFont() { return g_active; }
uint16_t uiLineHeight() { return g_lineH; }

}  // namespace cyd::ui
