// Captura de tela pela serial (comando "shot"): compressão de uma linha de pixels RGB565, base64 e CRC-32.
// Puro (sem Arduino); o App desenha a tela em faixas e transmite cada linha. O PC (tools/ota/shot.py) faz o
// inverso. Formato das linhas na serial (docs/teste-hardware.md):
//   SHOT BEGIN w=240 h=320 fmt=rgb565be-rle tela=<nome>
//   SHOT <y> <base64 da linha comprimida>
//   SHOT END crc32=<8 hex> linhas=<n>
// O CRC-32 (o mesmo do zlib) cobre os pixels CRUS, 2 bytes por pixel em big-endian, linha a linha.
#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::diag {

// RLE estilo PackBits sobre pixels de 16 bits (cada pixel = 2 bytes big-endian, como estão no buffer):
//   cabeçalho h < 128  -> h + 1 pixels literais a seguir (1..128)
//   cabeçalho h >= 128 -> o pixel a seguir repetido h - 126 vezes (2..129)
// Pior caso: n pixels + ceil(n/128) bytes. Devolve os bytes escritos, ou 0 se `cap` não bastar.
size_t rleEncodeRow(const uint8_t* pixelsBe, size_t nPixels, uint8_t* out, size_t cap);
// Inverso (testes e conferência). Devolve os pixels decodificados (<= maxPixels), ou 0 em dado inválido.
size_t rleDecodeRow(const uint8_t* in, size_t len, uint8_t* pixelsBe, size_t maxPixels);
constexpr size_t rleWorstCase(size_t nPixels) { return nPixels * 2 + (nPixels + 127) / 128; }

// Base64 padrão (RFC 4648, com '=' de preenchimento). `out` precisa de 4*ceil(n/3) + 1 bytes (termina em NUL).
size_t base64Encode(const uint8_t* in, size_t n, char* out, size_t cap);
constexpr size_t base64Len(size_t n) { return (n + 2) / 3 * 4; }

// CRC-32 (polinômio 0xEDB88320, o do zlib/PNG). Encadeável: crc = crc32Update(crc, ...), começando em 0.
uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t n);

}  // namespace cyd::diag
