#include "reader/ProgressSaver.h"

namespace cyd::reader {

void ProgressSaver::onPageShown(Position p, uint16_t permille, uint32_t nowMs) {
  const bool same = p.chapter == pos_.chapter && p.offset == pos_.offset;
  if (same) return;  // redesenho da mesma página: nem rearma, nem suja
  pos_ = p;
  permille_ = permille;
  shownAtMs_ = nowMs;
  dirty_ = true;
}

bool ProgressSaver::due(uint32_t nowMs) const {
  return dirty_ && static_cast<uint32_t>(nowMs - shownAtMs_) >= delayMs_;  // aritmética modular: millis() dá a volta
}

}  // namespace cyd::reader
