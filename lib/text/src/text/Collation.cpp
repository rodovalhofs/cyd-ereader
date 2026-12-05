#include "text/Collation.h"

#include <cstdint>

#include "text/Utf8.h"

namespace cyd::text {
namespace {

// Dobra um code point para a letra-base minúscula (A-Z, Latin-1 e Latin Extended-A); outros ficam como estão.
char32_t fold(char32_t cp) {
  if (cp < 0x80) return (cp >= 'A' && cp <= 'Z') ? cp + 32 : cp;
  // U+00C0..U+00DF; as minúsculas U+00E0..U+00FF seguem a mesma ordem. 0 = sem equivalente (× e ÷).
  static const char kLatin1[32] = {'a', 'a', 'a', 'a', 'a', 'a', 'a', 'c', 'e', 'e', 'e', 'e', 'i', 'i', 'i', 'i',
                                   'd', 'n', 'o', 'o', 'o', 'o', 'o', 0,   'o', 'u', 'u', 'u', 'u', 'y', 't', 's'};
  if (cp >= 0xC0 && cp <= 0xFF) {
    if (cp == 0xFF) return 'y';  // ÿ (o índice 31 serve a ß)
    const char c = kLatin1[(cp - 0xC0) & 31];
    return c ? static_cast<char32_t>(c) : cp;
  }
  // U+0100..U+017F, uma letra-base por code point.
  static const char kLatinA[] =
      "aaaaaa"        // 0100-0105
      "cccccccc"      // 0106-010D
      "dddd"          // 010E-0111
      "eeeeeeeeee"    // 0112-011B
      "gggggggg"      // 011C-0123
      "hhhh"          // 0124-0127
      "iiiiiiiiii"    // 0128-0131
      "ii"            // 0132-0133
      "jj"            // 0134-0135
      "kkk"           // 0136-0138
      "llllllllll"    // 0139-0142
      "nnnnnnnnn"     // 0143-014B
      "oooooooo"      // 014C-0153
      "rrrrrr"        // 0154-0159
      "ssssssss"      // 015A-0161
      "tttttt"        // 0162-0167
      "uuuuuuuuuuuu"  // 0168-0173
      "ww"            // 0174-0175
      "yyy"           // 0176-0178
      "zzzzzz"        // 0179-017E
      "s";            // 017F
  if (cp >= 0x100 && cp <= 0x17F) return static_cast<char32_t>(kLatinA[cp - 0x100]);
  return cp;
}

char32_t nextFolded(const char* s, size_t len, size_t& pos) {
  return fold(decodeUtf8(reinterpret_cast<const uint8_t*>(s), len, pos));
}

size_t length(const char* s) {
  size_t n = 0;
  while (s[n]) ++n;
  return n;
}

}  // namespace

int compareTitles(const char* a, const char* b) {
  const size_t la = length(a), lb = length(b);
  size_t pa = 0, pb = 0;
  while (pa < la && pb < lb) {
    const char32_t ca = nextFolded(a, la, pa);
    const char32_t cb = nextFolded(b, lb, pb);
    if (ca != cb) return ca < cb ? -1 : 1;
  }
  if (pa < la) return 1;
  if (pb < lb) return -1;
  // Empate na dobra: desempata byte a byte.
  for (size_t i = 0; i < la && i < lb; ++i) {
    const uint8_t x = static_cast<uint8_t>(a[i]), y = static_cast<uint8_t>(b[i]);
    if (x != y) return x < y ? -1 : 1;
  }
  return la == lb ? 0 : (la < lb ? -1 : 1);
}

}  // namespace cyd::text
