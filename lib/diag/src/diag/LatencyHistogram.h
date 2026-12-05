// Histograma de latências da bancada serial (issue #3): baldes fixos de bucketUs µs, contagem de TODAS as
// amostras (ao contrário do TimingStats, que guarda só as últimas 64) e máximo exato. Memória estática:
// kBuckets x 2 B + 16 B (512 baldes = ~1 KB). Até 65.535 amostras por balde (o App limita n a 65.535).
#pragma once
#include <cstdint>

namespace cyd::diag {

template <uint16_t kBuckets>
class LatencyHistogram {
 public:
  static constexpr uint32_t kMaxSamples = 0xFFFF;
  explicit LatencyHistogram(uint32_t bucketUs) : bucketUs_(bucketUs ? bucketUs : 1) {}

  void add(uint32_t us);
  void reset();
  uint32_t count() const { return count_; }
  uint32_t maxUs() const { return max_; }
  uint32_t overflow() const { return overflow_; }  // amostras >= kBuckets * bucketUs
  // Percentil nearest-rank (1..100) sobre todas as amostras, em µs: limite superior do balde da amostra
  // (arredonda para cima), nunca acima do máximo exato; amostra no balde de estouro -> o máximo. 0 se vazio.
  uint32_t percentileUs(uint8_t pct) const;

 private:
  uint32_t bucketUs_;
  uint16_t counts_[kBuckets] = {};
  uint32_t overflow_ = 0;
  uint32_t count_ = 0;
  uint32_t max_ = 0;
};

template <uint16_t kBuckets>
void LatencyHistogram<kBuckets>::add(uint32_t us) {
  const uint32_t b = us / bucketUs_;
  if (b < kBuckets) {
    if (counts_[b] == 0xFFFF) return;  // saturado: descarta (n acima do limite documentado)
    ++counts_[b];
  } else {
    ++overflow_;
  }
  ++count_;
  if (us > max_) max_ = us;
}

template <uint16_t kBuckets>
void LatencyHistogram<kBuckets>::reset() {
  for (uint16_t& c : counts_) c = 0;
  overflow_ = count_ = max_ = 0;
}

template <uint16_t kBuckets>
uint32_t LatencyHistogram<kBuckets>::percentileUs(uint8_t pct) const {
  if (count_ == 0) return 0;
  if (pct == 0) pct = 1;
  if (pct > 100) pct = 100;
  const uint64_t rank = (uint64_t(pct) * count_ + 99u) / 100u;  // ceil(pct/100 * n) >= 1
  uint64_t seen = 0;
  for (uint16_t b = 0; b < kBuckets; ++b) {
    seen += counts_[b];
    if (seen >= rank) {
      const uint64_t upper = uint64_t(b + 1) * bucketUs_;
      return upper < max_ ? uint32_t(upper) : max_;
    }
  }
  return max_;
}

}  // namespace cyd::diag
