#include "power/BatteryGauge.h"
#include <cstddef>

namespace cyd::power {
namespace {
// Curva de descarga típica de Li-ion/LiPo 1S em repouso/carga leve (mV -> %).
// PROVISÓRIA, sem fonte medida: valores genéricos de curva típica; ajustar na F5 com descarga real.
struct Pt { uint16_t mv; uint8_t pct; };
constexpr Pt kTable[] = {{3300, 0},  {3500, 5},  {3600, 15}, {3700, 35}, {3750, 50},
                         {3800, 60}, {3900, 75}, {4000, 85}, {4100, 95}, {4200, 100}};
constexpr size_t kN = sizeof(kTable) / sizeof(kTable[0]);

uint8_t percentFromMv(uint32_t mv) {
  if (mv <= kTable[0].mv) return 0;
  if (mv >= kTable[kN - 1].mv) return 100;
  for (size_t i = 1; i < kN; ++i) {
    if (mv <= kTable[i].mv) {
      uint32_t dmv = kTable[i].mv - kTable[i - 1].mv;
      uint32_t dp = kTable[i].pct - kTable[i - 1].pct;
      return static_cast<uint8_t>(kTable[i - 1].pct + (mv - kTable[i - 1].mv) * dp / dmv);
    }
  }
  return 100;
}
}  // namespace

bool BatteryGauge::plausible() const {
  if (filled_ < 4) return false;
  uint32_t sum = 0;
  uint16_t lo = 0xFFFF, hi = 0;
  for (uint8_t i = 0; i < filled_; ++i) {
    sum += samples_[i];
    if (samples_[i] < lo) lo = samples_[i];
    if (samples_[i] > hi) hi = samples_[i];
  }
  const uint32_t cell = sum / filled_ * dividerX1000_ / 1000;
  const uint32_t spread = uint32_t(hi - lo) * dividerX1000_ / 1000;
  return cell >= kPlausibleMinMv && cell <= kPlausibleMaxMv && spread <= kMaxSpreadMv;
}

BatteryReading BatteryGauge::update(uint16_t adcMv) {
  samples_[head_] = adcMv;
  head_ = static_cast<uint8_t>((head_ + 1) % kWindow);
  if (filled_ < kWindow) ++filled_;
  uint32_t sum = 0;
  for (uint8_t i = 0; i < filled_; ++i) sum += samples_[i];
  uint32_t avgAdc = sum / filled_;
  uint32_t cell = avgAdc * dividerX1000_ / 1000;
  BatteryReading r{};
  r.cellMv = static_cast<uint16_t>(cell > 0xFFFF ? 0xFFFF : cell);
  r.percent = percentFromMv(cell);
  r.critical = cell < criticalMv_;
  r.low = cell < lowMv_;  // crítica implica fraca
  return r;
}
}  // namespace cyd::power
