#include "power/PowerPolicy.h"

namespace cyd::power {
PowerState PowerPolicy::onActivity(uint32_t nowMs) {
  if (state_ != PowerState::Active) wakeTouch_ = true;  // ADR-0010 §8: Escurecido ou apagada só acorda
  state_ = PowerState::Active;
  lastActivityMs_ = nowMs;
  return state_;
}

PowerState PowerPolicy::tick(uint32_t nowMs) {
  uint32_t idle = nowMs - lastActivityMs_;  // overflow de uint32 seguro
  PowerState target = PowerState::Active;
  if (cfg_.sleepAfterMs && idle >= cfg_.sleepAfterMs) target = PowerState::DeepSleep;
  else if (cfg_.offAfterMs && idle >= cfg_.offAfterMs) target = PowerState::ScreenOff;
  else if (cfg_.dimAfterMs && idle >= cfg_.dimAfterMs) target = PowerState::Dimmed;
  if (target > state_) state_ = target;  // só avança; onActivity volta a Active
  return state_;
}

bool PowerPolicy::consumeWakeTouch() {
  bool w = wakeTouch_;
  wakeTouch_ = false;
  return w;
}
}  // namespace cyd::power
