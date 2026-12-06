// Desenho do teclado na tela (fase 3): só pinta o que lib/keyboard (kbd::Keyboard) descreve — retângulos,
// rótulos e o estado do Shift. Ocupa y >= kbd::kTop (120) até o fim da tela.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "keyboard/Keyboard.h"

namespace cyd::ui {

void drawKeyboard(lgfx::LovyanGFX& g, const kbd::Keyboard& kb);

// Campo de texto acima do teclado (y 40..76): o texto (ou "*" por caractere se masked), cortado à esquerda
// para o fim ficar visível, com o cursor.
void drawTextField(lgfx::LovyanGFX& g, int16_t x, int16_t y, int16_t w, int16_t h, const char* text, bool masked);

}  // namespace cyd::ui
