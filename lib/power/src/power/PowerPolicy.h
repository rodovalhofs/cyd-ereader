#pragma once
#include <cstdint>

namespace cyd::power {
enum class PowerState : uint8_t { Active, Dimmed, ScreenOff, DeepSleep };
struct PowerConfig {
  uint32_t dimAfterMs, offAfterMs, sleepAfterMs;  // 0 = nunca; tempos contados desde a última atividade
};

class PowerPolicy {
 public:
  explicit PowerPolicy(PowerConfig cfg) : cfg_(cfg) {}
  PowerState onActivity(uint32_t nowMs);  // qualquer toque -> Active; marca wake-touch se não estava Active
  PowerState tick(uint32_t nowMs);        // aplica os tempos (aritmética com overflow de uint32 segura)
  PowerState state() const { return state_; }
  bool consumeWakeTouch();  // true se o toque só "acordou" a tela (não vira página); limpa a marca

 private:
  PowerConfig cfg_;
  PowerState state_ = PowerState::Active;
  uint32_t lastActivityMs_ = 0;
  bool wakeTouch_ = false;
};
}  // namespace cyd::power
