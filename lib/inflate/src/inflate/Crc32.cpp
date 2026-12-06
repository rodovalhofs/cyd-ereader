#include "inflate/Crc32.h"

namespace cyd::inflate {
namespace {
struct Table {
  uint32_t v[256];
  constexpr Table() : v() {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      v[i] = c;
    }
  }
};
constexpr Table kTable;
}  // namespace

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t n) {
  uint32_t c = ~crc;
  for (size_t i = 0; i < n; ++i) c = kTable.v[(c ^ data[i]) & 0xFF] ^ (c >> 8);
  return ~c;
}
}  // namespace cyd::inflate
