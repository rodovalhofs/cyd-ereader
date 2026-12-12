#include "power/AutoBrightness.h"

#include <cmath>

namespace cyd::power {
namespace {

uint8_t mapLevel(int32_t level, const AutoBrightnessConfig& c) {
  const uint8_t maxP = c.maxPct > 100 ? 100 : c.maxPct;
  const uint8_t minP = c.minPct > maxP ? maxP : c.minPct;
  const int32_t lb = ldrLevel(c.rawBright), ld = ldrLevel(c.rawDark);
  if (lb == ld) return maxP;
  int32_t t = (level - ld) * 1000 / (lb - ld);  // 0 na âncora escura, 1000 na clara (vale nos dois sentidos)
  if (t < 0) t = 0;
  if (t > 1000) t = 1000;
  return uint8_t(minP + (int32_t(maxP - minP) * t + 500) / 1000);
}

}  // namespace

int16_t ldrLevel(uint16_t raw) {
  const float l = 256.f * log2f(4096.f / (float(raw > 4095 ? 4095 : raw) + 16.f));
  return int16_t(l < 0.f ? 0.f : l + 0.5f);
}

uint16_t ldrRawOf(int16_t level) {
  const float r = 4096.f / exp2f(float(level) / 256.f) - 16.f;
  return uint16_t(r < 0.f ? 0.f : (r > 4095.f ? 4095.f : r + 0.5f));
}

uint8_t ldrToBrightness(uint16_t raw, const AutoBrightnessConfig& c) { return mapLevel(ldrLevel(raw), c); }

void teach(AutoBrightnessConfig& c, uint16_t raw, uint8_t pct) {
  if (pct > 100) pct = 100;
  const int l = ldrLevel(raw), lb = ldrLevel(c.rawBright), ld = ldrLevel(c.rawDark);
  const int db = l > lb ? l - lb : lb - l, dd = l > ld ? l - ld : ld - l;
  if (db <= dd) {  // âncora clara
    c.rawBright = raw;
    c.maxPct = pct;
    if (c.minPct > pct) c.minPct = pct;
    if (l - ld < 256) c.rawDark = ldrRawOf(int16_t(l - 256));
  } else {  // âncora escura
    c.rawDark = raw;
    c.minPct = pct;
    if (c.maxPct < pct) c.maxPct = pct;
    if (lb - l < 256) c.rawBright = ldrRawOf(int16_t(l + 256));
  }
}

void AutoBrightness::setConfig(const AutoBrightnessConfig& c) {
  cfg_ = c;
  if (!has_) return;
  target_ = mapLevel(ambient_, cfg_);
  cur8_ = uint32_t(target_) << 8;
}

void AutoBrightness::sample(uint16_t raw) {
  const int32_t l16 = int32_t(ldrLevel(raw)) << 4;
  if (!has_) {
    fast16_ = slow16_ = l16;
    ambient_ = int16_t(l16 >> 4);
    upRun_ = downRun_ = 0;
    target_ = mapLevel(ambient_, cfg_);
    cur8_ = uint32_t(target_) << 8;
    has_ = true;
    return;
  }
  fast16_ += (l16 - fast16_) / 8;   // ~2 s
  slow16_ += (l16 - slow16_) / 40;  // ~10 s
  const int32_t f = fast16_ >> 4, s = slow16_ >> 4;
  if (f > ambient_ + kUpLevel && s > ambient_ + kUpLevel) {
    downRun_ = 0;
    if (++upRun_ >= kUpSamples) ambient_ = int16_t(f), upRun_ = 0;
  } else if (f < ambient_ - kDownLevel && s < ambient_ - kDownLevel) {
    upRun_ = 0;
    if (++downRun_ >= kDownSamples) ambient_ = int16_t(f), downRun_ = 0;
  } else {
    upRun_ = downRun_ = 0;
  }
  target_ = mapLevel(ambient_, cfg_);
}

bool AutoBrightness::step(uint32_t dtMs, uint8_t& out) {
  if (!has_) return false;
  const uint8_t before = current();
  const uint32_t want = uint32_t(target_) << 8;
  if (cur8_ < want) {
    const uint32_t d = kUpPctPerS * 256u * dtMs / 1000u;
    cur8_ = want - cur8_ <= d ? want : cur8_ + d;
  } else if (cur8_ > want) {
    const uint32_t d = kDownPctPerS * 256u * dtMs / 1000u;
    cur8_ = cur8_ - want <= d ? want : cur8_ - d;
  }
  if (current() == before) return false;
  out = current();
  return true;
}

}  // namespace cyd::power
