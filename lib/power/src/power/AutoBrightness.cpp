#include "power/AutoBrightness.h"

namespace cyd::power {

uint8_t ldrToBrightness(uint16_t raw, const AutoBrightnessConfig& c) {
  const uint8_t maxP = c.maxPct > 100 ? 100 : c.maxPct;
  const uint8_t minP = c.minPct > maxP ? maxP : c.minPct;
  if (c.rawBright == c.rawDark) return maxP;
  // t em [0, 1000]: 0 na referência clara, 1000 na escura (vale nos dois sentidos da leitura).
  const int32_t span = int32_t(c.rawDark) - int32_t(c.rawBright);
  int32_t t = (int32_t(raw) - int32_t(c.rawBright)) * 1000 / span;
  if (t < 0) t = 0;
  if (t > 1000) t = 1000;
  return uint8_t(maxP - (int32_t(maxP - minP) * t + 500) / 1000);
}

void AutoBrightness::setConfig(const AutoBrightnessConfig& c) {
  cfg_ = c;
  if (has_) pct_ = 0xFF;  // força a próxima amostra a aplicar o alvo novo
}

bool AutoBrightness::update(uint16_t raw, uint8_t& out) {
  if (!has_) {
    filt16_ = uint32_t(raw) << 4;
    has_ = true;
    pct_ = ldrToBrightness(raw, cfg_);
    out = pct_;
    return true;
  }
  const int32_t target16 = int32_t(raw) << 4;
  filt16_ = uint32_t(int32_t(filt16_) + (target16 - int32_t(filt16_)) / 4);
  const uint8_t want = ldrToBrightness(uint16_t(filt16_ >> 4), cfg_);
  const int d = pct_ == 0xFF ? 255 : int(want) - int(pct_);
  if (d < kHysteresisPct && d > -int(kHysteresisPct) && want != cfg_.minPct && want != cfg_.maxPct) return false;
  if (want == pct_) return false;
  pct_ = want;
  out = want;
  return true;
}

}  // namespace cyd::power
