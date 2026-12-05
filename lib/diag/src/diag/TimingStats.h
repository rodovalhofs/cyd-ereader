#pragma once
#include <cstdint>

namespace cyd::diag {
class TimingStats {  // anel de 64 amostras
 public:
  static constexpr uint8_t kCapacity = 64;
  void add(uint32_t ms);
  uint32_t last() const { return last_; }
  uint32_t max() const;  // máximo entre as amostras retidas
  uint32_t p95() const { return percentile(95); }  // percentil 95 (nearest-rank) entre as retidas; 0 se vazio
  uint32_t percentile(uint8_t pct) const;  // nearest-rank (1..100) entre as retidas; 0 se vazio
  void reset() { *this = TimingStats(); }  // zera amostras e contagem (bancada serial)
  uint16_t count() const { return count_; }  // total de amostras adicionadas (não satura em 64)

 private:
  uint32_t ring_[kCapacity] = {};
  uint32_t last_ = 0;
  uint16_t count_ = 0;
  uint8_t head_ = 0;
};
}  // namespace cyd::diag
