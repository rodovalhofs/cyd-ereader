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

// Caminho em [b, e), possivelmente entre aspas.
bool parsePath(const char* b, const char* e, Command& out) {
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
  return parsePath(b, e, out);
}

bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

// put <caminho> <bytes> <md5>: o MD5 e o tamanho saem do fim da linha; o resto é o caminho (absoluto).
bool parsePut(const char* b, const char* e, Command& out) {
  e = trimEnd(b, e);
  const char* t = lastTokenStart(b, e);
  if (t == b || e - t != 32) return false;
  for (const char* p = t; p < e; ++p) {
    if (!isHex(*p)) return false;
    out.md5[p - t] = (*p >= 'A' && *p <= 'F') ? char(*p - 'A' + 'a') : *p;
  }
  out.md5[32] = '\0';
  e = trimEnd(b, t);
  t = lastTokenStart(b, e);
  if (t == b || !parseU32(t, e, out.bytes)) return false;
  if (out.bytes == 0 || out.bytes > Command::kPutMax) return false;
  e = trimEnd(b, t);
  if (!parsePath(b, e, out)) return false;
  if (out.path[0] != '/') return false;
  // Sem ".." (nada fora do cartão montado) e sem barra no fim (precisa ser um arquivo).
  for (const char* p = out.path; *p; ++p)
    if (p[0] == '.' && p[1] == '.' && (p == out.path || p[-1] == '/') && (p[2] == '/' || p[2] == '\0')) return false;
  return out.path[std::strlen(out.path) - 1] != '/';
}

// Inteiro decimal sem sinal em [b, e) < lim.
bool parseCoord(const char* b, const char* e, uint32_t lim, int16_t& out) {
  uint32_t v;
  if (!parseU32(b, e, v) || v >= lim) return false;
  out = int16_t(v);
  return true;
}

// tap <x> <y> [ms]: ms = tempo com o dedo na tela (tocar e segurar); sem ele, toque curto.
bool parseTap(const char* b, const char* e, Command& out) {
  e = trimEnd(b, e);
  const char* xe = b;
  while (xe < e && !isSpace(*xe)) ++xe;
  const char* yb = xe;
  while (yb < e && isSpace(*yb)) ++yb;
  const char* ye = yb;
  while (ye < e && !isSpace(*ye)) ++ye;
  const char* mb = ye;
  while (mb < e && isSpace(*mb)) ++mb;
  out.holdMs = 0;
  if (mb != e && (!parseU32(mb, e, out.holdMs) || out.holdMs == 0 || out.holdMs > Command::kHoldMax)) return false;
  return parseCoord(b, xe, Command::kScreenW, out.x) && parseCoord(yb, ye, Command::kScreenH, out.y);
}

// Token em [b, e): "entre aspas" (com \" e \) ou uma sequência sem espaços. Copia para out (cap com NUL)
// e devolve o fim do token; nullptr se malformado ou longo demais.
const char* token(const char* b, const char* e, char* out, size_t cap) {
  size_t w = 0;
  if (b < e && *b == '"') {
    const char* p = b + 1;
    for (; p < e && *p != '"'; ++p) {
      char c = *p;
      if (c == '\\' && p + 1 < e && (p[1] == '"' || p[1] == '\\')) c = *++p;
      if (w + 1 >= cap) return nullptr;
      out[w++] = c;
    }
    if (p >= e) return nullptr;  // aspas sem fechar
    out[w] = '\0';
    return p + 1;
  }
  const char* p = b;
  for (; p < e && !isSpace(*p); ++p) {
    if (w + 1 >= cap) return nullptr;
    out[w++] = *p;
  }
  out[w] = '\0';
  return p;
}

// Resto de [b, e) aparado; aspas nas duas pontas são tiradas. false se longo demais.
bool rest(const char* b, const char* e, char* out, size_t cap) {
  while (b < e && isSpace(*b)) ++b;
  e = trimEnd(b, e);
  if (e - b >= 2 && *b == '"' && e[-1] == '"') {
    const char* t = token(b, e, out, cap);
    return t == e;
  }
  const size_t n = size_t(e - b);
  if (n >= cap) return false;
  std::memcpy(out, b, n);
  out[n] = '\0';
  return true;
}

bool parseWifi(const char* b, const char* e, Command& out) {
  const char* w = b;
  while (w < e && !isSpace(*w)) ++w;
  const size_t n = size_t(w - b);
  while (w < e && isSpace(*w)) ++w;
  auto is = [&](const char* s) { return std::strlen(s) == n && std::memcmp(b, s, n) == 0; };
  if (is("scan")) {
    out.wifiOp = WifiOp::Scan;
    return w == e;
  }
  if (is("status")) {
    out.wifiOp = WifiOp::Status;
    return w == e;
  }
  if (is("forget")) {
    out.wifiOp = WifiOp::Forget;
    return rest(w, e, out.ssid, sizeof out.ssid) && out.ssid[0];
  }
  if (is("join")) {
    out.wifiOp = WifiOp::Join;
    const char* t = token(w, e, out.ssid, sizeof out.ssid);
    if (!t || !out.ssid[0]) return false;
    if (t < e && !isSpace(*t)) return false;
    return rest(t, e, out.secret, sizeof out.secret);
  }
  return false;
}

// Próxima palavra de [b, e) em [wb, we); b avança para depois dela (e dos espaços).
void nextWord(const char*& b, const char* e, const char*& wb, const char*& we) {
  while (b < e && isSpace(*b)) ++b;
  wb = b;
  while (b < e && !isSpace(*b)) ++b;
  we = b;
  while (b < e && isSpace(*b)) ++b;
}

bool wordIs(const char* wb, const char* we, const char* s) {
  const size_t n = std::strlen(s);
  return size_t(we - wb) == n && std::memcmp(wb, s, n) == 0;
}

// bm add | bm list | bm go <n> | bm del <n>
bool parseBookmark(const char* b, const char* e, Command& out) {
  const char *wb, *we;
  nextWord(b, e, wb, we);
  if (wordIs(wb, we, "add")) out.bmOp = BmOp::Add;
  else if (wordIs(wb, we, "list")) out.bmOp = BmOp::List;
  else if (wordIs(wb, we, "go")) out.bmOp = BmOp::Go;
  else if (wordIs(wb, we, "del")) out.bmOp = BmOp::Del;
  else return false;
  if (out.bmOp == BmOp::Add || out.bmOp == BmOp::List) return b == e;
  nextWord(b, e, wb, we);
  return b == e && parseU32(wb, we, out.index) && out.index >= 1 && out.index <= 255;
}

// lib sort <recent|title|author> | lib list
bool parseLibrary(const char* b, const char* e, Command& out) {
  const char *wb, *we;
  nextWord(b, e, wb, we);
  if (wordIs(wb, we, "list")) {
    out.libOp = LibOp::List;
    return b == e;
  }
  if (!wordIs(wb, we, "sort")) return false;
  out.libOp = LibOp::Sort;
  nextWord(b, e, wb, we);
  if (b != e) return false;
  if (wordIs(wb, we, "recent")) out.libSort = LibSortKey::Recent;
  else if (wordIs(wb, we, "title")) out.libSort = LibSortKey::Title;
  else if (wordIs(wb, we, "author")) out.libSort = LibSortKey::Author;
  else return false;
  return true;
}

}  // namespace

bool isSecretLine(const char* line) {
  while (isSpace(*line)) ++line;
  return std::strncmp(line, "wifi", 4) == 0 && (line[4] == '\0' || isSpace(line[4]));
}

void wipeCommand(Command& c) {
  volatile uint8_t* p = reinterpret_cast<volatile uint8_t*>(&c);
  for (size_t i = 0; i < sizeof c; ++i) p[i] = 0;
}

void LineReader::wipe() {
  volatile char* p = buf_;
  for (size_t i = 0; i < sizeof buf_; ++i) p[i] = 0;
  len_ = 0;
}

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
  if (is("shot")) {
    out.kind = CmdKind::Shot;
    return w == e;
  }
  if (is("ldr")) {
    out.kind = CmdKind::Ldr;
    return w == e;
  }
  if (is("tap")) {
    out.kind = CmdKind::Tap;
    return parseTap(w, e, out);
  }
  if (is("put")) {
    out.kind = CmdKind::Put;
    if (parsePut(w, e, out)) return true;
    out.path[0] = '\0';
    return false;
  }
  if (is("fonte")) {
    out.kind = CmdKind::Font;
    const size_t m = size_t(e - w);
    if (m == 5 && std::memcmp(w, "flash", 5) == 0) out.fontMem = FontMem::Flash;
    else if (m == 3 && std::memcmp(w, "ram", 3) == 0) out.fontMem = FontMem::Ram;
    else return false;
    return true;
  }
  if (is("glifos")) {
    out.kind = CmdKind::Glyphs;
    const size_t m = size_t(e - w);
    if (m == 6 && std::memcmp(w, "rapido", 6) == 0) out.fastGlyphs = true;
    else if (m == 4 && std::memcmp(w, "lgfx", 4) == 0) out.fastGlyphs = false;
    else return false;
    return true;
  }
  if (is("wifi")) {
    out.kind = CmdKind::Wifi;
    if (parseWifi(w, e, out)) return true;
    wipeCommand(out);
    out.kind = CmdKind::Wifi;
    return false;
  }
  if (is("net")) {
    out.kind = CmdKind::NetGet;
    if (e - w < 4 || std::memcmp(w, "get", 3) != 0 || !isSpace(w[3])) return false;
    return rest(w + 4, e, out.url, sizeof out.url) && out.url[0] && !std::strchr(out.url, ' ');
  }
  if (is("opds")) {
    out.kind = CmdKind::Opds;
    out.count = Command::kOpdsDefault;
    const char* t = token(w, e, out.url, sizeof out.url);
    if (!t || !out.url[0]) return false;
    while (t < e && isSpace(*t)) ++t;
    if (t < e) {
      uint32_t v;
      if (!parseU32(t, e, v) || v == 0 || v > Command::kOpdsMax) return false;
      out.count = uint16_t(v);
    }
    return true;
  }
  if (is("recv")) {
    out.kind = CmdKind::Recv;
    const size_t m = size_t(e - w);
    if (m == 2 && std::memcmp(w, "on", 2) == 0) out.on = true;
    else if (m == 3 && std::memcmp(w, "off", 3) == 0) out.on = false;
    else return false;
    return true;
  }
  if (is("bm")) {
    out.kind = CmdKind::Bookmark;
    return parseBookmark(w, e, out);
  }
  if (is("lib")) {
    out.kind = CmdKind::Library;
    return parseLibrary(w, e, out);
  }
  if (is("hora")) {
    out.kind = CmdKind::Clock;
    if (w == e) return true;
    out.setClock = true;
    return parseU32(w, e, out.epoch);
  }
  if (is("fim")) {
    out.kind = CmdKind::BookEnd;
    return w == e;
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
