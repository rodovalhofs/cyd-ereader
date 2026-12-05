#include "text/Utf8.h"

namespace cyd::text {

char32_t decodeUtf8(const uint8_t* buf, size_t len, size_t& pos) {
  const uint8_t b0 = buf[pos];
  if (b0 < 0x80) {
    ++pos;
    return b0;
  }
  // Número de continuações e faixa válida do 2º byte (Unicode, tabela 3-7).
  size_t need;
  uint8_t lo = 0x80, hi = 0xBF;
  char32_t cp;
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    need = 1;
    cp = b0 & 0x1Fu;
  } else if (b0 >= 0xE0 && b0 <= 0xEF) {
    need = 2;
    cp = b0 & 0x0Fu;
    if (b0 == 0xE0) lo = 0xA0;
    if (b0 == 0xED) hi = 0x9F;
  } else if (b0 >= 0xF0 && b0 <= 0xF4) {
    need = 3;
    cp = b0 & 0x07u;
    if (b0 == 0xF0) lo = 0x90;
    if (b0 == 0xF4) hi = 0x8F;
  } else {  // continuação solta, C0/C1, F5..FF
    ++pos;
    return kReplacement;
  }
  // Maior prefixo válido ("maximal subpart"): consome o lead e as continuações corretas e vira um só U+FFFD.
  for (size_t i = 1; i <= need; ++i) {
    if (pos + i >= len) {
      pos += i;  // truncada pelo fim do buffer: i <= len - pos
      return kReplacement;
    }
    const uint8_t b = buf[pos + i];
    if (b < lo || b > hi) {
      pos += i;
      return kReplacement;
    }
    cp = (cp << 6) | (b & 0x3Fu);
    lo = 0x80;
    hi = 0xBF;
  }
  pos += need + 1;
  return cp;
}

size_t encodeUtf8(char32_t cp, char out[4]) {
  if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = kReplacement;
  if (cp < 0x80) {
    out[0] = static_cast<char>(cp);
    return 1;
  }
  if (cp < 0x800) {
    out[0] = static_cast<char>(0xC0 | (cp >> 6));
    out[1] = static_cast<char>(0x80 | (cp & 0x3F));
    return 2;
  }
  if (cp < 0x10000) {
    out[0] = static_cast<char>(0xE0 | (cp >> 12));
    out[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out[2] = static_cast<char>(0x80 | (cp & 0x3F));
    return 3;
  }
  out[0] = static_cast<char>(0xF0 | (cp >> 18));
  out[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
  out[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
  out[3] = static_cast<char>(0x80 | (cp & 0x3F));
  return 4;
}

}  // namespace cyd::text
