#include "diag/ShotCodec.h"

#include <cstring>

namespace cyd::diag {
namespace {

bool samePixel(const uint8_t* p, size_t a, size_t b) { return p[2 * a] == p[2 * b] && p[2 * a + 1] == p[2 * b + 1]; }

}  // namespace

size_t rleEncodeRow(const uint8_t* px, size_t n, uint8_t* out, size_t cap) {
  size_t o = 0, i = 0;
  while (i < n) {
    // Repetição de pelo menos 2 pixels iguais.
    size_t run = 1;
    while (i + run < n && run < 129 && samePixel(px, i, i + run)) ++run;
    if (run >= 2) {
      if (o + 3 > cap) return 0;
      out[o++] = uint8_t(run + 126);
      out[o++] = px[2 * i];
      out[o++] = px[2 * i + 1];
      i += run;
      continue;
    }
    // Literais até a próxima repetição (ou 128 pixels).
    size_t lit = 1;
    while (i + lit < n && lit < 128 && !(i + lit + 1 < n && samePixel(px, i + lit, i + lit + 1))) ++lit;
    if (o + 1 + 2 * lit > cap) return 0;
    out[o++] = uint8_t(lit - 1);
    std::memcpy(out + o, px + 2 * i, 2 * lit);
    o += 2 * lit;
    i += lit;
  }
  return o;
}

size_t rleDecodeRow(const uint8_t* in, size_t len, uint8_t* px, size_t maxPixels) {
  size_t i = 0, n = 0;
  while (i < len) {
    const uint8_t h = in[i++];
    if (h < 128) {
      const size_t lit = size_t(h) + 1;
      if (i + 2 * lit > len || n + lit > maxPixels) return 0;
      std::memcpy(px + 2 * n, in + i, 2 * lit);
      i += 2 * lit;
      n += lit;
    } else {
      const size_t run = size_t(h) - 126;
      if (i + 2 > len || n + run > maxPixels) return 0;
      for (size_t k = 0; k < run; ++k) {
        px[2 * (n + k)] = in[i];
        px[2 * (n + k) + 1] = in[i + 1];
      }
      i += 2;
      n += run;
    }
  }
  return n;
}

size_t base64Encode(const uint8_t* in, size_t n, char* out, size_t cap) {
  static const char kAlpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const size_t need = base64Len(n);
  if (cap < need + 1) return 0;
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t b0 = in[i];
    const uint32_t b1 = i + 1 < n ? in[i + 1] : 0;
    const uint32_t b2 = i + 2 < n ? in[i + 2] : 0;
    const uint32_t v = (b0 << 16) | (b1 << 8) | b2;
    out[o++] = kAlpha[(v >> 18) & 63];
    out[o++] = kAlpha[(v >> 12) & 63];
    out[o++] = i + 1 < n ? kAlpha[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? kAlpha[v & 63] : '=';
  }
  out[o] = '\0';
  return o;
}

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t n) {
  crc = ~crc;
  for (size_t i = 0; i < n; ++i) {
    crc ^= data[i];
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

}  // namespace cyd::diag
