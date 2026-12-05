#include "ui/SimpleScreens.h"

#include <stdio.h>

#include "hal/CydDisplay.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {
constexpr Rect kRetryBtn{30, 200, 180, 48};
constexpr Rect kOkBtn{60, 250, 120, 44};
}  // namespace

void drawSplash(UiContext& ctx) {
  auto& g = ctx.display.gfx();
  clearScreen(g);
  useUiFont(g);
  drawCentered(g, str::kAppName, 120);
  char v[32];
  snprintf(v, sizeof v, "%s %s", str::kVersion, CYD_FW_VERSION);
  g.setTextColor(color::kMuted, color::kBg);
  drawCentered(g, v, 120 + uiLineHeight() + 6);
  drawWrapped(g, str::kCalHoldHint, 16, 250, 208, 1);
  useUiFont(g);
}

void drawCalibrationIntro(UiContext& ctx) {
  auto& g = ctx.display.gfx();
  clearScreen(g);
  drawHeader(g, str::kCalTitle);
  useUiFont(g);
  drawWrapped(g, str::kCalHint, 30, 110, 180, 1);
  g.setTextColor(color::kMuted, color::kBg);
  drawWrapped(g, str::kCalStart, 30, 200, 180, 1);
  useUiFont(g);
}

void NoCardScreen::draw() {
  auto& g = ctx_.display.gfx();
  clearScreen(g);
  drawHeader(g, str::kAppName);
  useUiFont(g);
  drawWrapped(g, str::kInsertCard, 16, 100, 208, 1);
  g.setTextColor(color::kMuted, color::kBg);
  drawWrapped(g, str::kInsertCardHint, 16, 140, 208, 1);
  useUiFont(g);
  drawButton(g, kRetryBtn, str::kRetry);
}

Nav NoCardScreen::onTap(int16_t x, int16_t y) { return kRetryBtn.contains(x, y) ? Nav::RetryCard : Nav::None; }

void MessageScreen::show(const char* title, const char* text, Nav onOk) {
  title_ = title;
  text_ = text;
  onOk_ = onOk;
  draw();
}

void MessageScreen::draw() {
  if (!title_ || !text_) return;
  const char* title = title_;
  const char* text = text_;
  auto& g = ctx_.display.gfx();
  clearScreen(g);
  drawHeader(g, title);
  useUiFont(g);
  drawWrapped(g, text, 16, 90, 208, 1);
  drawButton(g, kOkBtn, str::kOk);
}

Nav MessageScreen::onTap(int16_t x, int16_t y) { return kOkBtn.contains(x, y) ? onOk_ : Nav::None; }

}  // namespace cyd::ui
