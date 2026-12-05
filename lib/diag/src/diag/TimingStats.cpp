#include "diag/TimingStats.h"

namespace cyd::diag {
void TimingStats::add(uint32_t ms) {
  ring_[head_] = ms;
  head_ = static_cast<uint8_t>((head_ + 1) % kCapacity);
  last_ = ms;
  if (count_ < 0xFFFF) ++count_;
}

uint32_t TimingStats::max() const {
  uint8_t n = count_ < kCapacity ? static_cast<uint8_t>(count_) : kCapacity;
  uint32_t m = 0;
  for (uint8_t i = 0; i < n; ++i)
    if (ring_[i] > m) m = ring_[i];
  return m;
}

uint32_t TimingStats::percentile(uint8_t pct) const {
  uint8_t n = count_ < kCapacity ? static_cast<uint8_t>(count_) : kCapacity;
  if (n == 0) return 0;
  uint32_t v[kCapacity];
  for (uint8_t i = 0; i < n; ++i) v[i] = ring_[i];
  for (uint8_t i = 1; i < n; ++i) {  // insertion sort
    uint32_t k = v[i];
    uint8_t j = i;
    while (j > 0 && v[j - 1] > k) {
      v[j] = v[j - 1];
      --j;
    }
    v[j] = k;
  }
  if (pct == 0) pct = 1;
  if (pct > 100) pct = 100;
  const uint8_t rank = static_cast<uint8_t>((uint32_t(pct) * n + 99u) / 100u);  // ceil(pct/100*n) >= 1
  return v[rank - 1];
}
}  // namespace cyd::diag
