#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "font/FontMetrics.h"
#include "store/FileSystem.h"

namespace cyd::font {
// Entrada da tabela ordenada por cp (8 bytes).
struct GlyphEntry {
  uint32_t cp;
  uint16_t advance;
  uint16_t reserved;
};

// Lê só o cabeçalho + tabela de glifos do VLW (sem bitmaps); tabela ordenada, busca binária.
class VlwMetrics : public FontMetrics {
 public:
  // `table` = memória do chamador, alinhada a 4 bytes, capacidade tableBytes (>= glifos * sizeof(GlyphEntry)).
  // Corrupt: cabeçalho truncado/inválido ou arquivo menor que 24 + 28*glifos + soma(w*h) dos bitmaps. NoMemory: tableBytes insuficiente. IoError: leitura falhou.
  Status load(store::File& vlw, uint8_t* table, size_t tableBytes);
  uint32_t glyphCount() const { return count_; }

  uint16_t advance(char32_t cp) const override;
  bool has(char32_t cp) const override;
  uint16_t lineHeight() const override { return static_cast<uint16_t>(ascent_ + descent_); }
  uint16_t ascent() const override { return ascent_; }

 private:
  const GlyphEntry* table_ = nullptr;
  uint32_t count_ = 0;
  uint16_t ascent_ = 0;
  uint16_t descent_ = 0;
  uint16_t fallbackAdvance_ = 0;  // avanço do substituto (ex.: U+FFFD, senão '?', senão espaço)
};

class FixedMetrics : public FontMetrics {  // fonte monoespaçada para testes
 public:
  FixedMetrics(uint16_t adv, uint16_t lh, uint16_t asc) : adv_(adv), lh_(lh), asc_(asc) {}
  uint16_t advance(char32_t) const override { return adv_; }
  bool has(char32_t) const override { return true; }
  uint16_t lineHeight() const override { return lh_; }
  uint16_t ascent() const override { return asc_; }

 private:
  uint16_t adv_, lh_, asc_;
};
}  // namespace cyd::font
