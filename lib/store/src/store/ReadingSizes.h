// Tamanhos da fonte de leitura (fase 2b): os cinco VLW da Literata embutidos na flash (src/ui/generated).
// A−/A+ andam por esta tabela; settings.txt só aceita um destes valores em fonte.tamanho.
#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::store {

constexpr uint8_t kReadingSizes[] = {13, 15, 17, 19, 22};
constexpr size_t kReadingSizeCount = sizeof kReadingSizes / sizeof kReadingSizes[0];
constexpr uint8_t kDefaultReadingSize = 15;

// Índice de px na tabela, ou -1 se não for um tamanho embutido.
inline int readingSizeIndex(uint8_t px) {
  for (size_t i = 0; i < kReadingSizeCount; ++i)
    if (kReadingSizes[i] == px) return int(i);
  return -1;
}

// Tamanho da tabela mais próximo de px (empate: o menor).
inline uint8_t nearestReadingSize(uint8_t px) {
  uint8_t best = kReadingSizes[0];
  for (size_t i = 1; i < kReadingSizeCount; ++i) {
    const int d = int(kReadingSizes[i]) - int(px), db = int(best) - int(px);
    if ((d < 0 ? -d : d) < (db < 0 ? -db : db)) best = kReadingSizes[i];
  }
  return best;
}

// A+ (dir > 0) / A− (dir < 0) a partir de px, parando nas pontas. px fora da tabela parte do mais próximo.
inline uint8_t stepReadingSize(uint8_t px, int dir) {
  int i = readingSizeIndex(nearestReadingSize(px));
  if (dir > 0 && i + 1 < int(kReadingSizeCount)) ++i;
  if (dir < 0 && i > 0) --i;
  return kReadingSizes[i];
}

}  // namespace cyd::store
