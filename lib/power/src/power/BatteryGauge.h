#pragma once
#include <cstdint>

namespace cyd::power {
struct BatteryReading {
  uint16_t cellMv;
  uint8_t percent;
  bool low, critical;
};

class BatteryGauge {
 public:
  // dividerX1000: razão do divisor x1000 (2000 = 2:1); cellMv = adcMv * dividerX1000 / 1000.
  BatteryGauge(uint16_t dividerX1000, uint16_t lowMv, uint16_t criticalMv)
      : dividerX1000_(dividerX1000), lowMv_(lowMv), criticalMv_(criticalMv) {}
  // Média móvel interna (kWindow amostras); % por tabela de descarga LiPo (ajustar na F5).
  BatteryReading update(uint16_t adcMv);

  static constexpr uint8_t kWindow = 8;

 private:
  uint16_t dividerX1000_, lowMv_, criticalMv_;
  uint16_t samples_[kWindow] = {};
  uint8_t head_ = 0;
  uint8_t filled_ = 0;
};
}  // namespace cyd::power
