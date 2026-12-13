#include "ui/KeyboardView.h"

#include <string.h>

#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

void arrowUp(lgfx::LovyanGFX& g, int16_t cx, int16_t cy, uint16_t c, bool filled) {
  // Seta do Shift desenhada por código (a fonte da interface não tem U+21E7).
  if (filled) {
    g.fillTriangle(cx - 8, cy + 1, cx + 8, cy + 1, cx, cy - 8, c);
    g.fillRect(cx - 4, cy + 1, 9, 7, c);
  } else {
    g.drawTriangle(cx - 8, cy + 1, cx + 8, cy + 1, cx, cy - 8, c);
    g.drawRect(cx - 4, cy + 1, 9, 7, c);
  }
}

void arrowBack(lgfx::LovyanGFX& g, int16_t cx, int16_t cy, uint16_t c, uint16_t bg) {
  // Apagar: seta para a esquerda com um "x" vazado (na cor da tecla).
  g.fillTriangle(cx - 10, cy, cx - 3, cy - 7, cx - 3, cy + 7, c);
  g.fillRect(cx - 3, cy - 7, 13, 15, c);
  g.drawLine(cx, cy - 3, cx + 6, cy + 3, bg);
  g.drawLine(cx, cy + 3, cx + 6, cy - 3, bg);
}

}  // namespace

void drawKeyboard(lgfx::LovyanGFX& g, const kbd::Keyboard& kb) {
  const theme::Palette& p = pal();
  g.fillRect(0, kbd::kTop, kScreenW, kScreenH - kbd::kTop, p.bg);
  char buf[16];
  for (size_t i = 0; i < kb.keyCount(); ++i) {
    const kbd::Key& k = kb.key(i);
    const Rect r{int16_t(k.x + 1), int16_t(k.y + 2), int16_t(k.w - 2), int16_t(k.h - 4)};
    if (k.kind == kbd::KeyKind::Ok || k.kind == kbd::KeyKind::Cancel) {
      drawButtonOn(g, r, k.text, p.bg, true, k.kind == kbd::KeyKind::Ok);
      continue;
    }
    const bool fn = k.kind != kbd::KeyKind::Char && k.kind != kbd::KeyKind::Space;
    const bool lit = k.kind == kbd::KeyKind::Shift && kb.shift() != kbd::ShiftState::Off;
    const uint16_t fill = lit ? p.selection : (fn ? p.rowAlt : p.button);
    // Teclas de função ficam no fundo dos cartões (rowAlt): rótulo na cor do texto, não na do botão.
    const uint16_t ink = lit ? contrastOn(fill) : (fn ? p.fg : p.buttonFg);
    g.fillRoundRect(r.x, r.y, r.w, r.h, 4, fill);
    g.drawRoundRect(r.x, r.y, r.w, r.h, 4, p.buttonBorder);
    const int16_t cx = int16_t(r.x + r.w / 2), cy = int16_t(r.y + r.h / 2);
    if (k.kind == kbd::KeyKind::Shift) {
      arrowUp(g, cx, cy, ink, kb.shift() == kbd::ShiftState::Lock);
      continue;
    }
    if (k.kind == kbd::KeyKind::Backspace) {
      arrowBack(g, cx, cy, ink, fill);
      continue;
    }
    const char* label = k.kind == kbd::KeyKind::Space ? "espaço" : kb.label(k, buf, sizeof buf);
    useUiFont(g, ink, fill);
    if (fn || k.kind == kbd::KeyKind::Space) g.setFont(uiFontSmall());
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(label, cx, cy);
    g.setTextDatum(lgfx::textdatum_t::top_left);
  }
  useUiFont(g);
}

void drawTextField(lgfx::LovyanGFX& g, int16_t x, int16_t y, int16_t w, int16_t h, const char* text, bool masked) {
  const theme::Palette& p = pal();
  g.fillRoundRect(x, y, w, h, 4, p.panel);
  g.drawRoundRect(x, y, w, h, 4, p.accent);
  useUiFont(g, p.fg, p.panel);
  char shown[kbd::kMaxText * 2 + 2];
  if (masked) {
    // Um "*" por caractere UTF-8 (não por byte).
    size_t n = 0;
    for (const char* s = text; *s && n + 1 < sizeof shown; ++s)
      if ((uint8_t(*s) & 0xC0) != 0x80) shown[n++] = '*';
    shown[n] = '\0';
  } else {
    strlcpy(shown, text, sizeof shown);
  }
  // Corta à esquerda até caber (o fim, onde se digita, fica visível).
  const int16_t room = int16_t(w - 14);
  const char* s = shown;
  while (*s && g.textWidth(s) > room) {
    ++s;
    while ((uint8_t(*s) & 0xC0) == 0x80) ++s;
  }
  const int16_t ty = int16_t(y + (h - int16_t(uiLineHeight())) / 2);
  g.drawString(s, x + 6, ty);
  const int16_t cx = int16_t(x + 7 + g.textWidth(s));
  g.drawFastVLine(cx, ty + 1, int16_t(uiLineHeight()) - 2, accentText());
  useUiFont(g);
}

}  // namespace cyd::ui
