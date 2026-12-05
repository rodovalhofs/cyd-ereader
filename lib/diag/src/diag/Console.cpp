#include "diag/Console.h"

#include <cstring>

namespace cyd::diag {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\t'; }

// Número decimal sem sinal em [b, e); false se vazio, não numérico ou maior que 32 bits.
bool parseU32(const char* b, const char* e, uint32_t& out) {
  if (b == e) return false;
  uint64_t v = 0;
  for (const char* p = b; p < e; ++p) {
    if (*p < '0' || *p > '9') return false;
    v = v * 10 + uint64_t(*p - '0');
    if (v > 0xFFFFFFFFull) return false;
  }
  out = uint32_t(v);
  return true;
}

// Último token de [b, e) (já sem espaços no fim): tb..e.
const char* lastTokenStart(const char* b, const char* e) {
  const char* p = e;
  while (p > b && !isSpace(p[-1])) --p;
  return p;
}

const char* trimEnd(const char* b, const char* e) {
  while (e > b && isSpace(e[-1])) --e;
  return e;
}

bool parseBench(const char* b, const char* e, Command& out) {
  // Números do fim: n [deslocamento].
  uint32_t nums[2];
  int count = 0;
  e = trimEnd(b, e);
  while (count < 2) {
    const char* t = lastTokenStart(b, e);
    uint32_t v;
    if (t == b || !parseU32(t, e, v)) break;  // t == b: não sobraria caminho
    nums[count++] = v;
    e = trimEnd(b, t);
  }
  if (count == 0) return false;
  out.pages = count == 2 ? nums[1] : nums[0];
  out.offset = count == 2 ? nums[0] : 0;
  if (out.pages == 0 || out.pages > Command::kMaxPages) return false;
  // Caminho: [b, e), possivelmente entre aspas.
  if (b < e && *b == '"') {
    ++b;
    if (e - b < 1 || e[-1] != '"') return false;
    --e;
  }
  const size_t len = size_t(e - b);
  if (len == 0 || len >= sizeof out.path) return false;
  std::memcpy(out.path, b, len);
  out.path[len] = '\0';
  return true;
}

}  // namespace

bool LineReader::push(char c) {
  if (c == '\n' || c == '\r') {
    const bool crlfTail = c == '\n' && lastCr_;
    lastCr_ = c == '\r';
    if (crlfTail) return false;  // o \n do \r\n: a linha já foi entregue no \r
    const bool ok = !overflow_;
    buf_[ok ? len_ : 0] = '\0';
    len_ = 0;
    overflow_ = false;
    return ok;
  }
  lastCr_ = false;
  if (len_ >= kMax) {
    overflow_ = true;
    return false;
  }
  buf_[len_++] = c;
  return false;
}

bool parseCommand(const char* line, Command& out) {
  out = Command();
  const char* b = line;
  while (isSpace(*b)) ++b;
  const char* e = trimEnd(b, b + std::strlen(b));
  if (b == e) return true;
  const char* w = b;
  while (w < e && !isSpace(*w)) ++w;
  const size_t n = size_t(w - b);
  auto is = [&](const char* name) { return std::strlen(name) == n && std::memcmp(b, name, n) == 0; };
  while (w < e && isSpace(*w)) ++w;
  if (is("help")) {
    out.kind = CmdKind::Help;
    return true;
  }
  if (is("heap")) {
    out.kind = CmdKind::Heap;
    return true;
  }
  if (is("irq")) {
    out.kind = CmdKind::Irq;
    return true;
  }
  if (is("sleep")) {
    out.kind = CmdKind::Sleep;
    return true;
  }
  if (is("bench") || is("benchb")) {
    out.kind = is("bench") ? CmdKind::Bench : CmdKind::BenchBack;
    if (parseBench(w, e, out)) return true;
    out.path[0] = '\0';
    return false;
  }
  out.kind = CmdKind::Unknown;
  return false;
}

}  // namespace cyd::diag
