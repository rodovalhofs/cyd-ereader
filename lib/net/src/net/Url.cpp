#include "net/Url.h"

#include <cstring>

namespace cyd::net {
namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
bool isAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool equalsNoCase(const char* s, size_t n, const char* lit) {
  const size_t m = std::strlen(lit);
  if (n != m) return false;
  for (size_t i = 0; i < n; ++i)
    if (lower(s[i]) != lit[i]) return false;
  return true;
}

// Componentes de uma referência (RFC 3986 §3), como visões. query/auth sem os delimitadores.
struct Parts {
  const char* scheme = nullptr;
  size_t schemeLen = 0;
  bool hasAuth = false;
  const char* auth = nullptr;
  size_t authLen = 0;
  const char* path = nullptr;
  size_t pathLen = 0;
  bool hasQuery = false;
  const char* query = nullptr;
  size_t queryLen = 0;
};

void split(const char* s, size_t n, Parts& p) {
  size_t i = 0;
  // esquema: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":"
  if (n > 0 && isAlpha(s[0])) {
    size_t j = 1;
    while (j < n && (isAlpha(s[j]) || isDigit(s[j]) || s[j] == '+' || s[j] == '-' || s[j] == '.')) ++j;
    if (j < n && s[j] == ':') {
      p.scheme = s;
      p.schemeLen = j;
      i = j + 1;
    }
  }
  if (i + 1 < n && s[i] == '/' && s[i + 1] == '/') {
    i += 2;
    p.hasAuth = true;
    p.auth = s + i;
    while (i < n && s[i] != '/' && s[i] != '?' && s[i] != '#') ++i;
    p.authLen = static_cast<size_t>(s + i - p.auth);
  }
  p.path = s + i;
  while (i < n && s[i] != '?' && s[i] != '#') ++i;
  p.pathLen = static_cast<size_t>(s + i - p.path);
  if (i < n && s[i] == '?') {
    p.hasQuery = true;
    p.query = s + ++i;
    while (i < n && s[i] != '#') ++i;
    p.queryLen = static_cast<size_t>(s + i - p.query);
  }
}

// 0 = não é http(s); 1 = http; 2 = https.
int httpScheme(const Parts& p) {
  if (!p.scheme) return 0;
  if (equalsNoCase(p.scheme, p.schemeLen, "http")) return 1;
  if (equalsNoCase(p.scheme, p.schemeLen, "https")) return 2;
  return 0;
}

bool needsEscape(unsigned char c) {
  return c <= 0x20 || c >= 0x7F || c == '"' || c == '<' || c == '>' || c == '\\' || c == '^' || c == '`' ||
         c == '{' || c == '|' || c == '}';
}

const char kHex[] = "0123456789ABCDEF";

struct Writer {
  char* out;
  size_t cap;
  size_t pos = 0;
  bool overflow = false;

  void put(char c) {
    if (pos + 1 < cap) out[pos++] = c;
    else overflow = true;
  }
  void raw(const char* s, size_t n) {
    for (size_t i = 0; i < n; ++i) put(s[i]);
  }
  void esc(const char* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      const auto c = static_cast<unsigned char>(s[i]);
      if (needsEscape(c)) {
        put('%');
        put(kHex[c >> 4]);
        put(kHex[c & 0xF]);
      } else {
        put(s[i]);
      }
    }
  }
  Status finish() {
    if (cap == 0) return Status::Truncated;
    if (overflow) {
      out[0] = '\0';
      return Status::Truncated;
    }
    out[pos] = '\0';
    return Status::Ok;
  }
};

bool startsWith(const char* s, size_t n, size_t i, const char* lit) {
  const size_t m = std::strlen(lit);
  return i + m <= n && std::memcmp(s + i, lit, m) == 0;
}

// RFC 3986 §5.2.4, no próprio buffer (a escrita nunca passa da leitura). Devolve o novo comprimento.
size_t removeDotSegments(char* s, size_t n) {
  size_t i = 0, o = 0;
  auto pop = [&] {
    while (o > 0 && s[o - 1] != '/') --o;
    if (o > 0) --o;
  };
  while (i < n) {
    const size_t rest = n - i;
    if (startsWith(s, n, i, "../")) { i += 3; continue; }
    if (startsWith(s, n, i, "./")) { i += 2; continue; }
    if (startsWith(s, n, i, "/./")) { i += 2; continue; }
    if (rest == 2 && startsWith(s, n, i, "/.")) { i += 1; s[i] = '/'; continue; }
    if (startsWith(s, n, i, "/../")) { i += 3; pop(); continue; }
    if (rest == 3 && startsWith(s, n, i, "/..")) { i += 2; s[i] = '/'; pop(); continue; }
    if ((rest == 1 && s[i] == '.') || (rest == 2 && s[i] == '.' && s[i + 1] == '.')) { i = n; continue; }
    do { s[o++] = s[i++]; } while (i < n && s[i] != '/');
  }
  return o;
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

}  // namespace

Status parseUrl(const char* url, Url& out) {
  if (!url) return Status::Corrupt;
  Parts p;
  split(url, std::strlen(url), p);
  if (!p.scheme) return Status::Corrupt;
  const int sch = httpScheme(p);
  if (sch == 0) return Status::Unsupported;
  if (!p.hasAuth) return Status::Corrupt;
  for (size_t i = 0; i < p.authLen; ++i)
    if (p.auth[i] == '@') return Status::Unsupported;

  const char* a = p.auth;
  const char* end = p.auth + p.authLen;
  const char* hostEnd;
  if (a < end && *a == '[') {  // IPv6 literal
    hostEnd = static_cast<const char*>(std::memchr(a, ']', p.authLen));
    if (!hostEnd) return Status::Corrupt;
    ++hostEnd;
  } else {
    hostEnd = a;
    while (hostEnd < end && *hostEnd != ':') ++hostEnd;
  }
  if (hostEnd == a) return Status::Corrupt;
  for (const char* h = a; h < hostEnd; ++h) {
    const auto c = static_cast<unsigned char>(*h);
    if (c <= 0x20 || c >= 0x7F) return Status::Corrupt;
  }
  uint32_t port = sch == 2 ? 443 : 80;
  if (hostEnd < end) {
    if (*hostEnd != ':') return Status::Corrupt;
    if (hostEnd + 1 < end) {
      uint32_t v = 0;
      for (const char* d = hostEnd + 1; d < end; ++d) {
        if (!isDigit(*d)) return Status::Corrupt;
        v = v * 10 + static_cast<uint32_t>(*d - '0');
        if (v > 65535) return Status::Corrupt;
      }
      if (v == 0) return Status::Corrupt;
      port = v;
    }
  }
  out.scheme = sch == 2 ? Scheme::Https : Scheme::Http;
  out.host = a;
  out.hostLen = static_cast<size_t>(hostEnd - a);
  out.port = static_cast<uint16_t>(port);
  if (p.pathLen == 0) {
    out.path = "/";
    out.pathLen = 1;
  } else {
    out.path = p.path;
    out.pathLen = p.pathLen;
  }
  if (p.hasQuery) {
    out.query = p.query - 1;  // inclui o "?"
    out.queryLen = p.queryLen + 1;
  } else {
    out.query = "";
    out.queryLen = 0;
  }
  return Status::Ok;
}

namespace {

Status resolve(const char* base, const char* ref, char* out, size_t cap, bool upgrade) {
  if (cap > 0) out[0] = '\0';
  if (!base || !ref) return Status::Corrupt;
  Parts b;
  split(base, std::strlen(base), b);
  const int baseScheme = httpScheme(b);
  if (baseScheme == 0 || !b.hasAuth || b.authLen == 0) return Status::Corrupt;

  size_t rn = std::strlen(ref);
  while (rn > 0 && isSpace(*ref)) { ++ref; --rn; }
  while (rn > 0 && isSpace(ref[rn - 1])) --rn;
  Parts r;
  split(ref, rn, r);
  if (r.scheme) {
    const int rs = httpScheme(r);
    if (rs == 0) return Status::Unsupported;
    if (rs == baseScheme && !r.hasAuth) r.scheme = nullptr;  // "http:g" (RFC 3986 §5.2.2, modo compatível)
  }

  Writer w{out, cap};
  const Parts* authFrom = &b;
  int scheme = baseScheme;
  if (r.scheme) {
    scheme = httpScheme(r);
    authFrom = &r;
  } else if (r.hasAuth) {
    authFrom = &r;
  }
  size_t authLen = authFrom->authLen;
  if (upgrade && baseScheme == 2 && scheme == 1) {
    scheme = 2;
    // Porta padrão do https: some o ":porta" (o "]" separa a porta de um host IPv6, que tem ':' dentro).
    const char* a = authFrom->auth;
    size_t k = authLen;
    while (k > 0 && isDigit(a[k - 1])) --k;
    if (k > 0 && a[k - 1] == ':' && (a[0] != '[' || (k >= 2 && a[k - 2] == ']'))) authLen = k - 1;
  }
  w.raw(scheme == 2 ? "https://" : "http://", scheme == 2 ? 8 : 7);
  w.esc(authFrom->auth, authLen);

  const size_t pathStart = w.pos;
  const Parts* queryFrom = &r;
  bool dots = true;
  if (r.scheme || r.hasAuth || (r.pathLen > 0 && r.path[0] == '/')) {
    w.esc(r.path, r.pathLen);
  } else if (r.pathLen == 0) {
    w.esc(b.path, b.pathLen);
    dots = false;
    if (!r.hasQuery) queryFrom = &b;
  } else {
    if (b.pathLen == 0) {
      w.put('/');
    } else {
      size_t keep = b.pathLen;
      while (keep > 0 && b.path[keep - 1] != '/') --keep;
      w.esc(b.path, keep);
    }
    w.esc(r.path, r.pathLen);
  }
  if (dots && !w.overflow) w.pos = pathStart + removeDotSegments(out + pathStart, w.pos - pathStart);
  if (queryFrom->hasQuery) {
    w.put('?');
    w.esc(queryFrom->query, queryFrom->queryLen);
  }
  return w.finish();
}

}  // namespace

Status resolveUrl(const char* base, const char* ref, char* out, size_t cap) {
  return resolve(base, ref, out, cap, false);
}

Status resolveLink(const char* base, const char* ref, char* out, size_t cap) {
  return resolve(base, ref, out, cap, true);
}

Status encodeQueryComponent(const char* text, char* out, size_t cap) {
  Writer w{out, cap};
  for (const char* s = text; s && *s; ++s) {
    const auto c = static_cast<unsigned char>(*s);
    if (isAlpha(*s) || isDigit(*s) || c == '-' || c == '.' || c == '_' || c == '~') {
      w.put(*s);
    } else {
      w.put('%');
      w.put(kHex[c >> 4]);
      w.put(kHex[c & 0xF]);
    }
  }
  return w.finish();
}

}  // namespace cyd::net
