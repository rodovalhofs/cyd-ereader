// Margens e entrelinha em 3 níveis (fase 5, issue #21): Configurações › Leitura anda por estas tabelas. O
// settings.txt continua guardando o valor em px/% (layout.margem_px, layout.entrelinha_pct): um valor fora da
// tabela (arquivo editado à mão, versão antiga) continua valendo e aparece como o nível mais próximo.
#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::store {

constexpr size_t kLayoutLevels = 3;
// O nível do meio é o padrão de sempre (10 px, 120%): quem nunca mexeu não vê diferença.
constexpr uint8_t kMarginLevels[kLayoutLevels] = {4, 10, 18};       // px de cada lado
constexpr uint8_t kSpacingLevels[kLayoutLevels] = {105, 120, 140};  // % da altura de linha da fonte

// Índice do nível mais próximo de v (empate: o menor).
inline size_t nearestLevel(const uint8_t (&lv)[kLayoutLevels], uint8_t v) {
  size_t best = 0;
  for (size_t i = 1; i < kLayoutLevels; ++i) {
    const int d = int(lv[i]) - int(v), db = int(lv[best]) - int(v);
    if ((d < 0 ? -d : d) < (db < 0 ? -db : db)) best = i;
  }
  return best;
}

// [-] (dir < 0) / [+] (dir > 0): o nível seguinte na direção pedida (valor fora da tabela vai ao vizinho
// daquele lado), parando nas pontas.
inline uint8_t stepLevel(const uint8_t (&lv)[kLayoutLevels], uint8_t v, int dir) {
  if (dir > 0) {
    for (size_t i = 0; i < kLayoutLevels; ++i)
      if (lv[i] > v) return lv[i];
    return lv[kLayoutLevels - 1];
  }
  for (size_t i = kLayoutLevels; i-- > 0;)
    if (lv[i] < v) return lv[i];
  return lv[0];
}

}  // namespace cyd::store
