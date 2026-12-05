#include "hyphen/Liang.h"

namespace cyd::hyphen {
namespace {
#include "hyphen/PtTrie.inc"

constexpr Patterns kPortuguese = {
    kAlphabet,     static_cast<uint8_t>(sizeof(kAlphabet) / sizeof(kAlphabet[0])),
    kTrie,         kValues,
    kValueOffsets, 2,
    3,             sizeof(kAlphabet) + sizeof(kTrie) + sizeof(kValues) + sizeof(kValueOffsets)};

constexpr char32_t kSoftHyphen = 0x00AD;

bool isLetter(char32_t c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0x17F && c != 0xD7 && c != 0xF7);
}
char32_t lower(char32_t c) {
  if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 0x20;
  return c;
}
char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 0x20) : c; }

uint8_t symbolOf(const Patterns& p, char32_t c) {  // 0 = fora do alfabeto
  size_t lo = 0, hi = p.alphabetSize;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (p.alphabet[mid] == c) return static_cast<uint8_t>(mid + 1);
    if (p.alphabet[mid] < c) lo = mid + 1;
    else hi = mid;
  }
  return 0;
}

void applyVector(const Patterns& p, uint8_t idx, size_t at, uint8_t* points) {
  const uint8_t* v = p.values + p.valueOffsets[idx];
  for (uint8_t i = 0; i < v[0]; ++i) {
    const uint8_t pos = v[1 + i] >> 4, val = v[1 + i] & 0x0F;
    if (points[at + pos] < val) points[at + pos] = val;
  }
}
}  // namespace

const Patterns* patternsForLanguage(const char* lang) {
  if (!lang) return nullptr;
  const char a = lowerAscii(lang[0]);
  const char b = a ? lowerAscii(lang[1]) : 0;
  if (a != 'p' || b == 0) return nullptr;
  const char c = lowerAscii(lang[2]);
  if (b == 't' && (c == '\0' || c == '-' || c == '_')) return &kPortuguese;
  if (b == 'o' && c == 'r' && lang[3] == '\0') return &kPortuguese;
  return nullptr;
}

// points[i] = valor na fronteira antes da letra i do trecho, i = 0..len (índices da palavra "pontuada" + 1).
void LiangHyphenator::segment(const char32_t* word, uint8_t start, uint8_t len, uint8_t* points) const {
  const Patterns& p = *p_;
  uint8_t sym[kMaxSegment + 2];
  const uint8_t dot = symbolOf(p, U'.');
  sym[0] = dot;
  for (uint8_t i = 0; i < len; ++i) sym[i + 1] = symbolOf(p, lower(word[start + i]));
  sym[len + 1] = dot;
  const size_t n = static_cast<size_t>(len) + 2;
  for (size_t i = 0; i <= n; ++i) points[i] = 0;
  for (size_t s = 0; s < n; ++s) {
    size_t node = 0;
    for (size_t j = s; j < n; ++j) {
      const uint8_t want = sym[j];
      if (want == 0) break;
      const uint8_t header = p.trie[node];
      size_t at = node + 1 + ((header & 0x40) ? 1 : 0);
      bool found = false, leaf = false;
      size_t next = 0;
      for (uint8_t k = 0; k < (header & 0x3F); ++k) {
        const uint8_t b = p.trie[at];
        if ((b & 0x3F) == want) {
          found = true;
          leaf = (b & 0x80) != 0;
          next = leaf ? p.trie[at + 1] : static_cast<size_t>(p.trie[at + 1] | (p.trie[at + 2] << 8));
          break;
        }
        at += (b & 0x80) ? 2 : 3;
      }
      if (!found) break;
      if (leaf) {
        applyVector(p, static_cast<uint8_t>(next), s, points);
        break;
      }
      node = next;
      if (p.trie[node] & 0x40) applyVector(p, p.trie[node + 1], s, points);
    }
  }
}

uint8_t LiangHyphenator::breaks(const char32_t* word, uint8_t len, uint8_t* out, uint8_t max) const {
  if (!word || len < 2 || max == 0) return 0;
  uint8_t n = 0;
  bool soft = false;
  for (uint8_t i = 0; i < len; ++i) soft = soft || word[i] == kSoftHyphen;
  if (soft) {
    for (uint8_t i = 0; i + 1 < len && n < max; ++i)
      if (word[i] == kSoftHyphen) out[n++] = static_cast<uint8_t>(i + 1);
    return n;
  }
  uint8_t i = 0;
  while (i < len && n < max) {
    if (!isLetter(word[i])) {
      if (word[i] == U'-' && i > 0 && i + 1 < len) out[n++] = static_cast<uint8_t>(i + 1);
      ++i;
      continue;
    }
    uint8_t j = i;
    while (j < len && isLetter(word[j])) ++j;
    const uint8_t segLen = static_cast<uint8_t>(j - i);
    if (p_ && segLen <= kMaxSegment && segLen >= p_->leftMin + p_->rightMin) {
      uint8_t points[kMaxSegment + 3];
      segment(word, i, segLen, points);
      for (uint8_t k = p_->leftMin; k + p_->rightMin <= segLen && n < max; ++k)
        if (points[k + 1] & 1) out[n++] = static_cast<uint8_t>(i + k);
    }
    i = j;
  }
  return n;
}
}  // namespace cyd::hyphen
