#pragma once
#include <cstdint>

namespace cyd::reader {
enum class TapZone : uint8_t { Prev, Menu, Next };
// Terços horizontais: esquerdo = Prev, central = Menu, direito = Next. y/screenH reservados (ignorados).
TapZone classifyTap(int16_t x, int16_t y, uint16_t screenW, uint16_t screenH);
}  // namespace cyd::reader
