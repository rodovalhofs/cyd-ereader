// Recorte de desenho (retângulo x, y, w, h em pixels) e interseção: puro, para as telas que precisam limitar
// um desenho sem perder o recorte que já está na superfície. Na captura da tela ("shot") o sprite virtual de
// 240x320 só tem memória nas linhas da faixa recortada; trocar esse recorte por um maior (setClipRect) faz o
// desenho escrever fora da faixa e corromper o heap — por isso o recorte novo é sempre a interseção.
#pragma once
#include <cstdint>

namespace cyd::diag {

struct ClipBox {
  int32_t x, y, w, h;  // w ou h <= 0: vazio
  bool empty() const { return w <= 0 || h <= 0; }
};

// Interseção de a e b; vazia (w = h = 0, na origem de a) se não se tocam.
inline ClipBox intersectClip(const ClipBox& a, const ClipBox& b) {
  const int32_t l = a.x > b.x ? a.x : b.x;
  const int32_t t = a.y > b.y ? a.y : b.y;
  const int32_t ar = a.x + a.w, br = b.x + b.w, ab = a.y + a.h, bb = b.y + b.h;
  const int32_t r = ar < br ? ar : br;
  const int32_t bo = ab < bb ? ab : bb;
  if (a.empty() || b.empty() || r <= l || bo <= t) return ClipBox{a.x, a.y, 0, 0};
  return ClipBox{l, t, r - l, bo - t};
}

}  // namespace cyd::diag
