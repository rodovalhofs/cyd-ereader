#include "power/PowerPolicy.h"

namespace cyd::power {
PowerState PowerPolicy::onActivity(uint32_t nowMs) {
  if (state_ != PowerState::Active) wakeTouch_ = true;  // ADR-0010 §8: Escurecido ou apagada só acorda
  state_ = PowerState::Active;
  lastActivityMs_ = nowMs;
  return state_;
}

PowerState PowerPolicy::tick(uint32_t nowMs) {
  // Diferença com sinal: segura no estouro do uint32 e, se nowMs for de antes da última atividade (o App lê
  // millis() no início da volta e o toque marca atividade depois), conta como zero em vez de ~49 dias.
  const int32_t delta = int32_t(nowMs - lastActivityMs_);
  const uint32_t idle = delta < 0 ? 0u : uint32_t(delta);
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
