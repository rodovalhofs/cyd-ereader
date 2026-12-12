// Fundo procedural dos temas (atrás das listas e menus). Puro: cada pixel é função só de (x, y) em
// coordenadas de tela, então redesenhar qualquer pedaço dá exatamente os mesmos pixels do resto.
#pragma once
#include <cstdint>

#include "theme/Theme.h"

namespace cyd::theme {

// Preenche out[0..w) com a linha y do fundo `b`, de x0 em diante (RGB565 nativo). Usa p.bg/p.line onde o
// fundo segue a paleta (nenhum, neve, vetor); os outros têm cores próprias.
void backdropRow(Backdrop b, const Palette& p, int16_t x0, int16_t y, int16_t w, uint16_t* out);

}  // namespace cyd::theme
