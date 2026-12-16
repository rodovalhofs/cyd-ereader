#include "recv/FatName.h"

#include <cstdio>
#include <cstring>

#include "text/Utf8.h"

namespace cyd::recv {
namespace {

// \s do JavaScript (ECMA-262: WhiteSpace + LineTerminator).
bool isJsSpace(char32_t c) {
  return c == 0x09 || c == 0x0A || c == 0x0B || c == 0x0C || c == 0x0D || c == 0x20 || c == 0xA0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 ||
         c == 0xFEFF;
}

bool isForbidden(char32_t c) {
  return c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|';
}

bool isControl(char32_t c) { return c < 0x20 || c == 0x7F; }

// Composição canônica (NFC) das latinas mais comuns: base + acento combinante -> letra pré-composta.
struct Compose {
  char32_t base, mark, out;
};
constexpr Compose kCompose[] = {
    {'A', 0x300, 0xC0}, {'E', 0x300, 0xC8}, {'I', 0x300, 0xCC}, {'O', 0x300, 0xD2}, {'U', 0x300, 0xD9},
    {'a', 0x300, 0xE0}, {'e', 0x300, 0xE8}, {'i', 0x300, 0xEC}, {'o', 0x300, 0xF2}, {'u', 0x300, 0xF9},
    {'A', 0x301, 0xC1}, {'E', 0x301, 0xC9}, {'I', 0x301, 0xCD}, {'O', 0x301, 0xD3}, {'U', 0x301, 0xDA},
    {'Y', 0x301, 0xDD}, {'a', 0x301, 0xE1}, {'e', 0x301, 0xE9}, {'i', 0x301, 0xED}, {'o', 0x301, 0xF3},
    {'u', 0x301, 0xFA}, {'y', 0x301, 0xFD}, {'C', 0x301, 0x106}, {'c', 0x301, 0x107}, {'N', 0x301, 0x143},
    {'n', 0x301, 0x144}, {'S', 0x301, 0x15A}, {'s', 0x301, 0x15B}, {'Z', 0x301, 0x179}, {'z', 0x301, 0x17A},
    {'A', 0x302, 0xC2}, {'E', 0x302, 0xCA}, {'I', 0x302, 0xCE}, {'O', 0x302, 0xD4}, {'U', 0x302, 0xDB},
    {'a', 0x302, 0xE2}, {'e', 0x302, 0xEA}, {'i', 0x302, 0xEE}, {'o', 0x302, 0xF4}, {'u', 0x302, 0xFB},
    {'A', 0x303, 0xC3}, {'N', 0x303, 0xD1}, {'O', 0x303, 0xD5}, {'a', 0x303, 0xE3}, {'n', 0x303, 0xF1},
    {'o', 0x303, 0xF5}, {'A', 0x308, 0xC4}, {'E', 0x308, 0xCB}, {'I', 0x308, 0xCF}, {'O', 0x308, 0xD6},
    {'U', 0x308, 0xDC}, {'a', 0x308, 0xE4}, {'e', 0x308, 0xEB}, {'i', 0x308, 0xEF}, {'o', 0x308, 0xF6},
    {'u', 0x308, 0xFC}, {'y', 0x308, 0xFF}, {'Y', 0x308, 0x178}, {'A', 0x30A, 0xC5}, {'a', 0x30A, 0xE5},
    {'C', 0x327, 0xC7}, {'c', 0x327, 0xE7},
};

char32_t compose(char32_t base, char32_t mark) {
  for (const Compose& c : kCompose)
    if (c.base == base && c.mark == mark) return c.out;
  return 0;
}

char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }

bool reservedName(const char32_t* s, size_t n) {
  if (n < 3 || n > 4) return false;
  char b[5] = {0};
  for (size_t i = 0; i < n; ++i) {
    if (s[i] > 0x7F) return false;
    b[i] = lowerAscii(char(s[i]));
  }
  if (n == 3) return !std::strcmp(b, "con") || !std::strcmp(b, "prn") || !std::strcmp(b, "aux") || !std::strcmp(b, "nul");
  return (!std::strncmp(b, "com", 3) || !std::strncmp(b, "lpt", 3)) && b[3] >= '1' && b[3] <= '9';
}

// Decodifica em code points (UTF-8 inválido -> '_'). Devolve quantos couberam.
size_t decode(const char* in, size_t len, char32_t* cps, size_t max) {
  const auto* s = reinterpret_cast<const uint8_t*>(in);
  size_t pos = 0, n = 0;
  while (pos < len && n < max) {
    const size_t start = pos;
    char32_t c = text::decodeUtf8(s, len, pos);
    if (c == text::kReplacement && !(pos - start == 3 && s[start] == 0xEF && s[start + 1] == 0xBF && s[start + 2] == 0xBD))
      c = '_';
    cps[n++] = c;
  }
  return n;
}

// Codifica cps em out (cap com NUL). Devolve o tamanho, ou 0 se não coube.
size_t encode(const char32_t* cps, size_t n, char* out, size_t cap) {
  size_t w = 0;
  for (size_t i = 0; i < n; ++i) {
    char b[4];
    const size_t k = text::encodeUtf8(cps[i], b);
    if (w + k + 1 > cap) {
      out[0] = '\0';
      return 0;
    }
    std::memcpy(out + w, b, k);
    w += k;
  }
  out[w] = '\0';
  return w;
}

// Bytes UTF-8 de um prefixo de no máximo maxBytes, sem partir caractere.
size_t utf8Prefix(const char* s, size_t len, size_t maxBytes) {
  if (len <= maxBytes) return len;
  size_t n = maxBytes;
  while (n > 0 && (uint8_t(s[n]) & 0xC0) == 0x80) --n;
  return n;
}

// Tira [\s.]+ do fim de s[0..n) (em code points).
size_t trimTailDotsSpaces(const char* s, size_t n) {
  char32_t cps[kMaxSegment + 1];
  const size_t k = decode(s, n, cps, kMaxSegment + 1);
  size_t keep = k;
  while (keep > 0 && (cps[keep - 1] == '.' || isJsSpace(cps[keep - 1]))) --keep;
  if (keep == k) return n;
  char tmp[kMaxSegment * 4 + 1];
  return encode(cps, keep, tmp, sizeof tmp);
}

}  // namespace

size_t sanitizeSegment(const char* in, size_t inLen, char* out, size_t cap) {
  if (cap == 0) return 0;
  out[0] = '\0';
  if (!in) return 0;
  char32_t a[kMaxSegment + 1];
  size_t n = decode(in, inLen, a, kMaxSegment + 1);
  // 1) NFC (latinas) e 2) controles -> espaço, proibidos -> "_".
  size_t w = 0;
  for (size_t i = 0; i < n; ++i) {
    char32_t c = a[i];
    if (w > 0 && c >= 0x300 && c <= 0x36F) {
      if (const char32_t k = compose(a[w - 1], c)) {
        a[w - 1] = k;
        continue;
      }
    }
    if (isControl(c)) c = ' ';
    else if (isForbidden(c)) c = '_';
    a[w++] = c;
  }
  n = w;
  // 3) espaços repetidos -> um espaço.
  w = 0;
  for (size_t i = 0; i < n; ++i) {
    if (isJsSpace(a[i])) {
      if (w > 0 && a[w - 1] == ' ') continue;
      a[w++] = ' ';
    } else {
      a[w++] = a[i];
    }
  }
  n = w;
  // 4) pontos/espaços nas pontas.
  size_t b = 0;
  while (b < n && (a[b] == '.' || a[b] == ' ')) ++b;
  while (n > b && (a[n - 1] == '.' || a[n - 1] == ' ')) --n;
  // 5) nome reservado.
  char32_t r[kMaxSegment + 2];
  size_t m = 0;
  if (reservedName(a + b, n - b)) r[m++] = '_';
  for (size_t i = b; i < n; ++i) r[m++] = a[i];
  return encode(r, m, out, cap);
}

void splitExtension(const char* name, size_t len, size_t& baseLen, char* ext, size_t extCap) {
  baseLen = len;
  if (extCap) ext[0] = '\0';
  size_t dot = len;
  for (size_t i = len; i-- > 0;)
    if (name[i] == '.') {
      dot = i;
      break;
    }
  if (dot == len || dot == 0 || dot == len - 1) return;
  const size_t n = len - dot;
  if (n + 1 > extCap) return;  // extensão absurda: fica no nome
  for (size_t i = 0; i < n; ++i) ext[i] = lowerAscii(name[dot + i]);
  ext[n] = '\0';
  baseLen = dot;
}

bool isBookFile(const char* name, size_t len) {
  size_t baseLen;
  char ext[8];
  splitExtension(name, len, baseLen, ext, sizeof ext);
  return !std::strcmp(ext, ".txt") || !std::strcmp(ext, ".epub") || !std::strcmp(ext, ".cydq");
}

size_t safeFileName(const char* name, size_t len, char* out, size_t cap) {
  if (cap == 0) return 0;
  size_t baseLen;
  char ext[32];
  splitExtension(name, len, baseLen, ext, sizeof ext);
  char cleanExt[32];
  size_t e = 0;
  for (const char* p = ext; *p; ++p) {
    const char32_t c = uint8_t(*p);
    if (!isForbidden(c) && !isControl(c)) cleanExt[e++] = *p;
  }
  cleanExt[e] = '\0';
  size_t b = sanitizeSegment(name, baseLen, out, cap);
  if (b == 0) {
    if (cap < 5) return 0;
    std::memcpy(out, "book", 5);
    b = 4;
  }
  if (b + e + 1 > cap) {
    out[0] = '\0';
    return 0;
  }
  std::memcpy(out + b, cleanExt, e + 1);
  return b + e;
}

Status parseCollection(const char* in, size_t len, char* out, size_t cap, uint8_t* depth) {
  if (depth) *depth = 0;
  if (cap == 0) return Status::Truncated;
  out[0] = '\0';
  size_t w = 0;
  uint8_t parts = 0;
  size_t i = 0;
  while (i <= len) {
    size_t j = i;
    while (j < len && in[j] != '/' && in[j] != '\\') ++j;
    char seg[kMaxSegment * 4 + 1];
    const size_t n = sanitizeSegment(in + i, j - i, seg, sizeof seg);
    if (n > 0) {
      if (++parts > kMaxCollectionDepth) {
        out[0] = '\0';
        return Status::Unsupported;
      }
      if (w + (w ? 1 : 0) + n + 1 > cap) {
        out[0] = '\0';
        return Status::Truncated;
      }
      if (w) out[w++] = '/';
      std::memcpy(out + w, seg, n);
      w += n;
      out[w] = '\0';
    }
    i = j + 1;
  }
  if (depth) *depth = parts;
  return Status::Ok;
}

Status buildUploadPath(store::FileSystem& fs, const char* collection, const char* fileName, char* out, size_t cap,
                       size_t maxBytes) {
  if (cap == 0) return Status::Truncated;
  out[0] = '\0';
  if (cap < maxBytes + 1) return Status::Truncated;
  char dir[kMaxUploadPath + 8];
  const int dn = std::snprintf(dir, sizeof dir, "%s%s%s", kBooksRoot, (collection && *collection) ? "/" : "",
                               collection ? collection : "");
  if (dn < 0 || size_t(dn) >= sizeof dir) return Status::Truncated;
  char safe[kMaxSegment * 4 + 40];
  const size_t sn = safeFileName(fileName ? fileName : "", fileName ? std::strlen(fileName) : 0, safe, sizeof safe);
  if (sn == 0) return Status::Truncated;
  size_t baseLen;
  char ext[32];
  splitExtension(safe, sn, baseLen, ext, sizeof ext);
  const size_t extLen = std::strlen(ext);
  if (size_t(dn) + 1 + extLen + 1 > maxBytes) return Status::Truncated;
  const size_t room = maxBytes - size_t(dn) - 1 - extLen;
  for (unsigned n = 1; n <= kMaxSuffix; ++n) {
    char suffix[8] = "";
    if (n > 1) std::snprintf(suffix, sizeof suffix, " (%u)", n);
    const size_t sufLen = std::strlen(suffix);
    size_t b = baseLen;
    if (b + sufLen > room) {
      if (room <= sufLen) return Status::Truncated;
      b = utf8Prefix(safe, baseLen, room - sufLen);
      b = trimTailDotsSpaces(safe, b);
      if (b == 0) return Status::Truncated;
    }
    const int pn = std::snprintf(out, cap, "%s/%.*s%s%s", dir, int(b), safe, suffix, ext);
    if (pn < 0 || size_t(pn) > maxBytes) {
      out[0] = '\0';
      return Status::Truncated;
    }
    char part[kMaxUploadPath + 16];
    std::snprintf(part, sizeof part, "%s.part", out);
    if (!fs.exists(out) && !fs.exists(part)) return Status::Ok;
  }
  out[0] = '\0';
  return Status::IoError;
}

}  // namespace cyd::recv
