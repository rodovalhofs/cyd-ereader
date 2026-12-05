#include "text/Encoding.h"

#include "text/Utf8.h"

namespace cyd::text {

size_t utf8BomLength(const uint8_t* buf, size_t len) {
  return (len >= 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF) ? 3 : 0;
}

namespace {
// Se a sequência em pos é um prefixo válido que acaba exatamente no fim da amostra (cortada no meio).
bool truncatedAtEnd(const uint8_t* s, size_t len, size_t pos, size_t consumed) {
  return pos + consumed == len && s[pos] >= 0xC2 && s[pos] <= 0xF4;
}
}  // namespace

Encoding detectEncoding(const uint8_t* sample, size_t len, bool atEof) {
  if (utf8BomLength(sample, len) != 0) return Encoding::Utf8;
  // Contagem, não presença: um par válido acidental em CP1252 ("IRMÃ”" = C3 94) não decide sozinho.
  size_t invalid = 0, multibyte = 0;
  size_t pos = 0;
  while (pos < len) {
    const size_t start = pos;
    const char32_t cp = decodeUtf8(sample, len, pos);
    const bool literalFffd = cp == kReplacement && pos - start == 3 && sample[start] == 0xEF &&
                             sample[start + 1] == 0xBF && sample[start + 2] == 0xBD;
    if (cp != kReplacement || literalFffd) {
      if (cp >= 0x80) ++multibyte;
    } else if (!atEof && truncatedAtEnd(sample, len, start, pos - start)) {
      // sequência cortada pelo limite da amostra: não é evidência de CP1252
    } else {
      ++invalid;
    }
  }
  if (invalid == 0) return Encoding::Utf8;  // ASCII puro incluído
  // UTF-8 se ao menos 1/5 das sequências não-ASCII são válidas (válidas*4 >= inválidas). Em CP1252 real os
  // pares válidos acidentais são raros diante das letras acentuadas soltas; UTF-8 estragado tem maioria
  // válida (o fixture utf8_invalido.txt, só de defeitos, ainda tem ~30% válidas).
  return multibyte * 4 >= invalid ? Encoding::Utf8 : Encoding::Cp1252;
}

}  // namespace cyd::text
