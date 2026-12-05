#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::inflate {
// CRC-32 do ZIP (polinômio 0xEDB88320, refletido). Começa com crc = 0; incremental:
// crc32Update(crc32Update(0, a), b) == crc32Update(0, a+b). Tabela de 1 KB em flash (const).
uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t n);
}  // namespace cyd::inflate
