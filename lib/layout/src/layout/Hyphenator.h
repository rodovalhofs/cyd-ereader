#pragma once
#include <cstdint>

namespace cyd::layout {
class Hyphenator {
 public:
  virtual ~Hyphenator() = default;
  // Pontos de quebra válidos (índices em word) em ordem crescente; devolve a quantidade (<= max).
  virtual uint8_t breaks(const char32_t* word, uint8_t len, uint8_t* out, uint8_t max) const = 0;
};

class NoHyphenation : public Hyphenator {
 public:
  uint8_t breaks(const char32_t*, uint8_t, uint8_t*, uint8_t) const override { return 0; }
};
}  // namespace cyd::layout
