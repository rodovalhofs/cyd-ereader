#include "reader/TapGate.h"

namespace cyd::reader {

TapGate::Event TapGate::sample(bool pressed, bool validPoint, uint32_t nowMs) {
  if (pressed) {
    releasing_ = false;
    if (!down_ && validPoint) {
      down_ = true;
      return Event::Press;
    }
    return Event::None;
  }
  if (!down_) return Event::None;
  if (!releasing_) {
    releasing_ = true;
    releaseAtMs_ = nowMs;
    return Event::None;
  }
  if (uint32_t(nowMs - releaseAtMs_) < confirmMs_) return Event::None;
  down_ = false;
  releasing_ = false;
  return Event::Tap;
}

void TapGate::cancel() {
  down_ = false;
  releasing_ = false;
}

bool TurnInterval::admit(uint32_t tapMs) {
  if (has_ && uint32_t(tapMs - lastMs_) < kMinMs) return false;
  has_ = true;
  lastMs_ = tapMs;
  return true;
}

}  // namespace cyd::reader
