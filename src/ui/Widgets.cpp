#include "ui/Widgets.h"

#include <string.h>

#include "ui/UiFont.h"

namespace cyd::ui {

void useUiFont(lgfx::LovyanGFX& g, uint16_t fg, uint16_t bg) {
  g.setFont(uiFont());
  g.setTextSize(1);
  g.setTextColor(fg, bg);
  g.setTextDatum(lgfx::textdatum_t::top_left);
}

void clearScreen(lgfx::LovyanGFX& g) { g.fillScreen(color::kBg); }

void drawHeader(lgfx::LovyanGFX& g, const char* title, const char* right) {
  g.fillRect(0, 0, g.width(), kHeaderH, color::kHeaderBg);
  useUiFont(g, color::kHeaderFg, color::kHeaderBg);
  const int16_t ty = (kHeaderH - uiLineHeight()) / 2;
  int16_t rightW = 0;
  if (right) {
    rightW = g.textWidth(right) + 8;
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString(right, g.width() - 6, ty);
    g.setTextDatum(lgfx::textdatum_t::top_left);
  }
  drawClipped(g, title, 6, ty, g.width() - 12 - rightW);
  useUiFont(g);
}

void drawButton(lgfx::LovyanGFX& g, const Rect& r, const char* label, bool enabled) {
  const uint16_t bg = enabled ? color::kButton : color::kButtonOff;
  const uint16_t fg = enabled ? color::kButtonFg : color::kMuted;
  g.fillRoundRect(r.x, r.y, r.w, r.h, 6, bg);
  g.drawRoundRect(r.x, r.y, r.w, r.h, 6, color::kLine);
  if (!label) return;
  useUiFont(g, fg, bg);
  g.setTextDatum(lgfx::textdatum_t::middle_center);
  g.drawString(label, r.x + r.w / 2, r.y + r.h / 2);
  useUiFont(g);
}

void footerRects(uint8_t n, Rect out[]) {
  if (n == 0) return;
  const int16_t gap = 4;
  const int16_t y = 320 - kFooterH + 2;
  const int16_t w = (240 - gap * (n + 1)) / n;
  for (uint8_t i = 0; i < n; ++i) out[i] = Rect{int16_t(gap + i * (w + gap)), y, w, int16_t(kFooterH - 4)};
}

namespace {
// Avança um code point UTF-8 (bytes de continuação incluídos).
const char* nextCp(const char* p) {
  ++p;
  while ((uint8_t(*p) & 0xC0) == 0x80) ++p;
  return p;
}
}  // namespace

int16_t drawWrapped(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t w, uint8_t datum) {
  const int16_t lh = uiLineHeight() + 2;
  char line[96];
  while (*s) {
    // Cresce a linha palavra por palavra enquanto couber.
    const char* lineEnd = s;
    while (*lineEnd) {
      const char* wordEnd = lineEnd;
      while (*wordEnd == ' ') ++wordEnd;
      while (*wordEnd && *wordEnd != ' ') wordEnd = nextCp(wordEnd);
      const size_t len = size_t(wordEnd - s);
      if (len >= sizeof line) break;
      memcpy(line, s, len);
      line[len] = '\0';
      const bool fits = g.textWidth(line) <= w;
      if (!fits && lineEnd != s) break;
      lineEnd = wordEnd;  // cabe, ou é uma palavra sozinha maior que a linha (corta na borda)
      if (!fits) break;
    }
    if (lineEnd == s) lineEnd = nextCp(s);
    size_t len = size_t(lineEnd - s);
    if (len >= sizeof line) len = sizeof line - 1;
    memcpy(line, s, len);
    line[len] = '\0';
    if (datum == 1) {
      g.setTextDatum(lgfx::textdatum_t::top_center);
      g.drawString(line, x + w / 2, y);
      g.setTextDatum(lgfx::textdatum_t::top_left);
    } else {
      g.drawString(line, x, y);
    }
    y += lh;
    s = lineEnd;
    while (*s == ' ') ++s;
  }
  return y;
}

void drawCentered(lgfx::LovyanGFX& g, const char* s, int16_t y) {
  g.setTextDatum(lgfx::textdatum_t::top_center);
  g.drawString(s, g.width() / 2, y);
  g.setTextDatum(lgfx::textdatum_t::top_left);
}

void drawClipped(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t maxW) {
  if (g.textWidth(s) <= maxW) {
    g.drawString(s, x, y);
    return;
  }
  char buf[128];
  size_t len = strlen(s);
  if (len > sizeof buf - 4) len = sizeof buf - 4;
  memcpy(buf, s, len);
  buf[len] = '\0';
  const int16_t dotsW = g.textWidth("...");
  while (len > 0) {
    // Recua um code point inteiro.
    do {
      --len;
    } while (len > 0 && (uint8_t(buf[len]) & 0xC0) == 0x80);
    buf[len] = '\0';
    if (g.textWidth(buf) + dotsW <= maxW) break;
  }
  strcat(buf, "...");
  g.drawString(buf, x, y);
}

}  // namespace cyd::ui
