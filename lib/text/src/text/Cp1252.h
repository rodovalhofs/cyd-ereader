#pragma once
#include <cstdint>
#include "text/Utf8.h"

namespace cyd::text {
// 0x81/0x8D/0x8F/0x90/0x9D -> kReplacement.
char32_t decodeCp1252(uint8_t b);
}  // namespace cyd::text
