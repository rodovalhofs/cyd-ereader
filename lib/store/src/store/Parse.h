#pragma once
// Auxiliares internos de lib/store (não fazem parte da API pública). Sem heap.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace cyd::store::detail {

// Decimal estrito (só dígitos, sem sinal/espaço), 1 a 10 dígitos, <= max.
inline bool parseU32(const char* s, uint32_t max, uint32_t& out) {
  if (!*s) return false;
  uint64_t v = 0;
  for (const char* p = s; *p; ++p) {
    if (*p < '0' || *p > '9') return false;
    v = v * 10 + static_cast<uint64_t>(*p - '0');
    if (v > max) return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

inline bool parseBool(const char* s, bool& out) {
  if (s[0] == '0' && !s[1]) { out = false; return true; }
  if (s[0] == '1' && !s[1]) { out = true; return true; }
  return false;
}

}  // namespace cyd::store::detail
