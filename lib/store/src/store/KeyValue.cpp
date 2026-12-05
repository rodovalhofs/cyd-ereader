#include "store/KeyValue.h"

#include <cstring>

namespace cyd::store {
namespace {
constexpr size_t kMaxLine = 255;

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

void handleLine(char* line, size_t n, void (*onPair)(const char*, const char*, void*), void* ctx) {
  line[n] = '\0';
  if (std::strlen(line) != n) return;  // NUL embutido: linha ruim
  size_t b = 0;
  while (b < n && isSpace(line[b])) ++b;
  if (b == n || line[b] == '#') return;
  char* eq = std::strchr(line + b, '=');
  if (!eq) return;
  char* kEnd = eq;
  while (kEnd > line + b && isSpace(kEnd[-1])) --kEnd;
  if (kEnd == line + b) return;  // chave vazia
  *kEnd = '\0';
  char* v = eq + 1;
  while (isSpace(*v)) ++v;
  char* vEnd = line + n;
  while (vEnd > v && isSpace(vEnd[-1])) --vEnd;
  *vEnd = '\0';
  onPair(line + b, v, ctx);
}
}  // namespace

Status parseKeyValues(const char* text, size_t len,
                      void (*onPair)(const char* key, const char* value, void* ctx), void* ctx) {
  char line[kMaxLine + 1];
  size_t n = 0;
  bool overflow = false;
  for (size_t i = 0; i <= len; ++i) {
    if (i == len || text[i] == '\n') {
      if (!overflow) handleLine(line, n, onPair, ctx);
      n = 0;
      overflow = false;
    } else if (n < kMaxLine) {
      line[n++] = text[i];
    } else {
      overflow = true;
    }
  }
  return Status::Ok;
}

}  // namespace cyd::store
