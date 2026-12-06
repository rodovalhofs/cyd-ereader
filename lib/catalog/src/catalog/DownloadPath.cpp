#include "catalog/DownloadPath.h"

#include <cstdio>
#include <cstring>

namespace cyd::catalog {
namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

// Comprimento da sequência UTF-8 válida em s (0 se inválida).
size_t utf8Len(const uint8_t* s, size_t avail) {
  const uint8_t c = s[0];
  size_t len;
  uint8_t lo = 0x80, hi = 0xBF;
  if (c < 0x80) return 1;
  if (c >= 0xC2 && c <= 0xDF) len = 2;
  else if (c == 0xE0) { len = 3; lo = 0xA0; }
  else if (c == 0xED) { len = 3; hi = 0x9F; }
  else if (c >= 0xE1 && c <= 0xEF) len = 3;
  else if (c == 0xF0) { len = 4; lo = 0x90; }
  else if (c >= 0xF1 && c <= 0xF3) len = 4;
  else if (c == 0xF4) { len = 4; hi = 0x8F; }
  else return 0;
  if (avail < len || s[1] < lo || s[1] > hi) return 0;
  for (size_t k = 2; k < len; ++k)
    if ((s[k] & 0xC0) != 0x80) return 0;
  return len;
}

// CON, PRN, AUX, NUL, COM1-9, LPT1-9 (antes do primeiro ponto, sem diferenciar caixa).
bool isReserved(const char* s, size_t n) {
  const char* dot = static_cast<const char*>(std::memchr(s, '.', n));
  const size_t base = dot ? static_cast<size_t>(dot - s) : n;
  char b[5] = {0};
  if (base < 3 || base > 4) return false;
  for (size_t i = 0; i < base; ++i) b[i] = lower(s[i]);
  if (base == 3) return !std::strcmp(b, "con") || !std::strcmp(b, "prn") || !std::strcmp(b, "aux") || !std::strcmp(b, "nul");
  return (!std::strncmp(b, "com", 3) || !std::strncmp(b, "lpt", 3)) && b[3] >= '1' && b[3] <= '9';
}

}  // namespace

size_t sanitizeComponent(const char* in, char* out, size_t maxBytes) {
  // 1) troca/remove caracteres proibidos e colapsa espaços, num buffer de trabalho.
  char work[256];
  size_t w = 0;
  bool space = false;
  auto emit = [&](const char* p, size_t n) {
    if (space && w > 0 && w + 1 < sizeof work) work[w++] = ' ';
    space = false;
    if (w + n < sizeof work) {
      std::memcpy(work + w, p, n);
      w += n;
    }
  };
  const auto* s = reinterpret_cast<const uint8_t*>(in ? in : "");
  size_t avail = std::strlen(reinterpret_cast<const char*>(s));
  while (avail && w + 8 < sizeof work) {
    const char c = static_cast<char>(*s);
    size_t len = utf8Len(s, avail);
    if (len == 0) {  // UTF-8 inválido
      emit("_", 1);
      ++s;
      --avail;
      continue;
    }
    if (len > 1) {
      emit(reinterpret_cast<const char*>(s), len);
    } else if (static_cast<uint8_t>(c) < 0x20 || c == 0x7F || c == ' ') {
      space = true;
    } else if (c == ':') {
      space = true;
      emit("-", 1);
      space = true;
    } else if (c == '/' || c == '\\' || c == '|') {
      emit("-", 1);
    } else if (c == '"') {
      emit("'", 1);
    } else if (c == '*' || c == '?' || c == '<' || c == '>') {
      // removido
    } else {
      emit(&c, 1);
    }
    s += len;
    avail -= len;
  }
  // 2) pontos e espaços nas pontas.
  size_t a = 0;
  while (a < w && (work[a] == '.' || work[a] == ' ')) ++a;
  size_t b = w;
  while (b > a && (work[b - 1] == '.' || work[b - 1] == ' ')) --b;
  // 3) nome reservado do DOS ganha "_".
  size_t o = 0;
  if (b > a && isReserved(work + a, b - a) && maxBytes > 0) out[o++] = '_';
  // 4) corta no teto sem partir caractere, e tira de novo ponto/espaço do fim.
  size_t n = b - a;
  if (o + n > maxBytes) {
    n = maxBytes - o;
    while (n > 0 && (static_cast<uint8_t>(work[a + n]) & 0xC0) == 0x80) --n;
  }
  std::memcpy(out + o, work + a, n);
  o += n;
  while (o > 0 && (out[o - 1] == '.' || out[o - 1] == ' ')) --o;
  out[o] = '\0';
  return o;
}

Status makeDownloadPath(store::FileSystem& fs, const char* collection, const char* title, const char* ext, char* out,
                        size_t cap) {
  if (cap > 0) out[0] = '\0';
  if (cap < kMaxBookPath + 1) return Status::Truncated;
  char coll[kMaxCollection + 1];
  if (!sanitizeComponent(collection, coll, kMaxCollection)) std::snprintf(coll, sizeof coll, "%s", kDefaultCollection);
  const size_t extLen = ext ? std::strlen(ext) : 0;
  constexpr size_t kSuffix = 5;  // " (99)"
  const size_t fixed = std::strlen(kBooksRoot) + 1 + std::strlen(coll) + 1 + extLen + kSuffix;
  if (fixed >= kMaxBookPath) return Status::Truncated;
  char base[kMaxBookPath + 1];
  if (!sanitizeComponent(title, base, kMaxBookPath - fixed)) std::snprintf(base, sizeof base, "Livro");

  for (int i = 1; i <= 99; ++i) {
    char suffix[8] = "";
    if (i > 1) std::snprintf(suffix, sizeof suffix, " (%d)", i);
    std::snprintf(out, cap, "%s/%s/%s%s%s", kBooksRoot, coll, base, suffix, ext ? ext : "");
    if (!fs.exists(out)) return Status::Ok;
  }
  out[0] = '\0';
  return Status::IoError;
}

}  // namespace cyd::catalog
