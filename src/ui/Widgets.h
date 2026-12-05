// Primitivas de interface desenhadas direto na tela (ADR-0004: só a página de leitura usa faixas).
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

namespace cyd::ui {

namespace color {
constexpr uint16_t kBg = 0xFFFF;        // branco
constexpr uint16_t kFg = 0x0000;        // preto
constexpr uint16_t kMuted = 0x7BEF;     // cinza
constexpr uint16_t kHeaderBg = 0x2945;  // grafite
constexpr uint16_t kHeaderFg = 0xFFFF;
constexpr uint16_t kButton = 0xDEFB;    // cinza claro
constexpr uint16_t kButtonFg = 0x0000;
constexpr uint16_t kButtonOff = 0xF79E;
constexpr uint16_t kAccent = 0x041F;    // azul
constexpr uint16_t kLine = 0xC618;
}  // namespace color

struct Rect {
  int16_t x, y, w, h;
  bool contains(int16_t px, int16_t py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

constexpr int16_t kHeaderH = 36;
constexpr int16_t kFooterH = 44;  // botões de 40 px + margem (RNF-12: alvos >= 40x40)
constexpr int16_t kRowH = 40;

void useUiFont(lgfx::LovyanGFX& g, uint16_t fg = color::kFg, uint16_t bg = color::kBg);
void clearScreen(lgfx::LovyanGFX& g);
void drawHeader(lgfx::LovyanGFX& g, const char* title, const char* right = nullptr);
void drawButton(lgfx::LovyanGFX& g, const Rect& r, const char* label, bool enabled = true);
// Rodapé com até 4 botões iguais; rótulos nulos ficam vazios (sem botão). Devolve os retângulos em out.
void footerRects(uint8_t n, Rect out[]);
// Texto quebrado por palavras dentro de [x, x+w); devolve o y após a última linha.
int16_t drawWrapped(lgfx::LovyanGFX& g, const char* utf8, int16_t x, int16_t y, int16_t w, uint8_t datum = 0);
void drawCentered(lgfx::LovyanGFX& g, const char* utf8, int16_t y);
// Texto cortado com "..." para caber em maxW.
void drawClipped(lgfx::LovyanGFX& g, const char* utf8, int16_t x, int16_t y, int16_t maxW);

}  // namespace cyd::ui
