#include "ui/UiFont.h"

#if !CYD_UI_FONT_PLACEHOLDER
#include "ui/generated/UiFontNotoSans.h"
#include "ui/generated/UiFontNotoSansSmall.h"
#endif

namespace cyd::ui {
namespace {
#if !CYD_UI_FONT_PLACEHOLDER
lgfx::PointerWrapper g_data;
lgfx::VLWfont g_font;
lgfx::PointerWrapper g_smallData;
lgfx::VLWfont g_small;
#endif
const lgfx::IFont* g_active = &lgfx::fonts::Font0;
const lgfx::IFont* g_activeSmall = &lgfx::fonts::Font0;
uint16_t g_lineH = 8;
}  // namespace

bool loadUiFont() {
#if CYD_UI_FONT_PLACEHOLDER
  g_active = &lgfx::fonts::efontJA_12;  // efont (BSD-3); NUNCA lgfxJapan* (IPA) — ADR-0002
  g_lineH = 14;
  g_activeSmall = g_active;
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
  g_smallData.set(kUiFontNotoSansSmall, kUiFontNotoSansSmallSize);
  g_activeSmall = g_small.loadFont(&g_smallData) ? static_cast<const lgfx::IFont*>(&g_small) : g_active;
  return true;
#endif
}

const lgfx::IFont* uiFont() { return g_active; }
const lgfx::IFont* uiFontSmall() { return g_activeSmall; }
uint16_t uiLineHeight() { return g_lineH; }

}  // namespace cyd::ui
