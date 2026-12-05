#pragma once
#include <cstdint>

namespace cyd {
enum class Status : uint8_t { Ok, End, Empty, NotFound, IoError, Corrupt, NoMemory, Truncated, Unsupported };
}
