#include "recv/Routes.h"

#include <cstdio>
#include <cstring>

namespace cyd::recv {
namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool pathIs(const char* p, size_t n, const char* lit) { return std::strlen(lit) == n && std::memcmp(p, lit, n) == 0; }

// s[0..n) == lit sem diferenciar caixa.
bool eqiN(const char* s, size_t n, const char* lit) {
  if (std::strlen(lit) != n) return false;
  for (size_t i = 0; i < n; ++i)
    if (lower(s[i]) != lower(lit[i])) return false;
  return true;
}

}  // namespace

size_t splitTarget(const char* target, const char** query) {
  const char* q = std::strchr(target, '?');
  if (query) *query = q ? q + 1 : "";
  return q ? size_t(q - target) : std::strlen(target);
}

Route route(Method m, const char* target, const char* key) {
  const char* query = nullptr;
  const size_t n = splitTarget(target, &query);
  const bool get = m == Method::Get || m == Method::Head;
  struct R {
    const char* path;
    Route r;
    bool put;
  };
  static const R kRoutes[] = {
      {"/", Route::Page, false},          {"/index.html", Route::Page, false}, {"/api/info", Route::Info, false},
      {"/api/list", Route::List, false},  {"/api/upload", Route::Upload, true}, {"/favicon.ico", Route::Favicon, false},
  };
  for (const R& r : kRoutes) {
    if (!pathIs(target, n, r.path)) continue;
    if (!(r.put ? m == Method::Put : get)) return Route::MethodNotAllowed;
    if (r.r == Route::Info || r.r == Route::List || r.r == Route::Upload) {
      char k[kKeyLen + 2];
      if (!key || !*key || !queryParam(query, "k", k, sizeof k) || std::strcmp(k, key) != 0) return Route::Forbidden;
    }
    return r.r;
  }
  return Route::NotFound;
}

bool hostAllowed(const char* host, const char* ip) {
  if (!host || !*host) return false;
  size_t n = std::strlen(host);
  const char* colon = std::strrchr(host, ':');
  if (colon) {
    if (std::strcmp(colon, ":80") != 0) return false;
    n = size_t(colon - host);
  }
  if (n && host[n - 1] == '.') --n;  // FQDN com ponto final
  if (ip && *ip && eqiN(host, n, ip)) return true;
  char local[32];
  std::snprintf(local, sizeof local, "%s.local", kMdnsHost);
  return eqiN(host, n, kMdnsHost) || eqiN(host, n, local);
}

bool percentDecode(const char* in, size_t n, char* out, size_t cap, bool plus) {
  if (cap == 0) return false;
  size_t w = 0;
  for (size_t i = 0; i < n; ++i) {
    char c = in[i];
    if (c == '%') {
      if (i + 2 >= n) {  // "%" ou "%X" no fim
        out[0] = '\0';
        return false;
      }
      const int h = hexVal(in[i + 1]), l = hexVal(in[i + 2]);
      if (h < 0 || l < 0) {
        out[0] = '\0';
        return false;
      }
      c = char(h * 16 + l);
      i += 2;
    } else if (c == '+' && plus) {
      c = ' ';
    }
    if (uint8_t(c) < 0x20 || c == 0x7F || w + 1 >= cap) {
      out[0] = '\0';
      return false;
    }
    out[w++] = c;
  }
  out[w] = '\0';
  return true;
}

bool queryParam(const char* query, const char* key, char* out, size_t cap) {
  if (cap) out[0] = '\0';
  if (!query) return false;
  const size_t kn = std::strlen(key);
  const char* p = query;
  while (*p) {
    const char* amp = std::strchr(p, '&');
    const char* end = amp ? amp : p + std::strlen(p);
    const char* eq = static_cast<const char*>(std::memchr(p, '=', size_t(end - p)));
    const char* kEnd = eq ? eq : end;
    if (size_t(kEnd - p) == kn && std::memcmp(p, key, kn) == 0) {
      if (!eq) return percentDecode("", 0, out, cap, true);
      return percentDecode(eq + 1, size_t(end - eq - 1), out, cap, true);
    }
    if (!amp) break;
    p = amp + 1;
  }
  return false;
}

bool optionalParam(const char* query, const char* key, char* out, size_t cap) {
  if (queryParam(query, key, out, cap)) return true;
  // Ausente = ok; presente (com ou sem "=") = o valor era inválido ou longo demais.
  const size_t kn = std::strlen(key);
  for (const char* p = query ? query : ""; *p;) {
    const char* amp = std::strchr(p, '&');
    const size_t len = amp ? size_t(amp - p) : std::strlen(p);
    if (len >= kn && std::memcmp(p, key, kn) == 0 && (len == kn || p[kn] == '=')) return false;
    if (!amp) break;
    p = amp + 1;
  }
  if (cap) out[0] = '\0';
  return true;
}

size_t jsonEscape(const char* in, char* out, size_t cap) {
  if (cap == 0) return 0;
  size_t w = 0;
  for (const char* p = in; *p; ++p) {
    const uint8_t c = uint8_t(*p);
    char esc[8];
    size_t k;
    if (c == '"' || c == '\\') {
      esc[0] = '\\';
      esc[1] = char(c);
      k = 2;
    } else if (c < 0x20 || c == 0x7F) {
      std::snprintf(esc, sizeof esc, "\\u%04x", unsigned(c));
      k = 6;
    } else {
      esc[0] = char(c);
      k = 1;
    }
    if (w + k + 1 > cap) {
      out[0] = '\0';
      return 0;
    }
    std::memcpy(out + w, esc, k);
    w += k;
  }
  out[w] = '\0';
  return w;
}

const char* reasonPhrase(uint16_t status) {
  switch (status) {
    case 100: return "Continue";
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 414: return "URI Too Long";
    case 415: return "Unsupported Media Type";
    case 417: return "Expectation Failed";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    case 505: return "HTTP Version Not Supported";
    case 507: return "Insufficient Storage";
    default: return "Error";
  }
}

}  // namespace cyd::recv
