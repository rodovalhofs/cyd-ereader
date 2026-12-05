#include "reader/TapZone.h"

namespace cyd::reader {

TapZone classifyTap(int16_t x, int16_t /*y*/, uint16_t screenW, uint16_t /*screenH*/) {
  if (screenW == 0) return TapZone::Menu;
  const int32_t x3 = static_cast<int32_t>(x) * 3;
  if (x3 < static_cast<int32_t>(screenW)) return TapZone::Prev;        // x < W/3 (inclui x < 0)
  if (x3 >= 2 * static_cast<int32_t>(screenW)) return TapZone::Next;   // x >= 2W/3 (inclui x >= W)
  return TapZone::Menu;
}

}  // namespace cyd::reader
