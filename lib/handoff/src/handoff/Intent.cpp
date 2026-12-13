#include "handoff/Intent.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace cyd::handoff {
namespace {

constexpr uint32_t kMagic = 0x49445943;  // "CYDI" na memória (little-endian)
constexpr uint8_t kVersion = 1;

// Campos de largura fixa e sem preenchimento implícito: a soma cobre só bytes definidos (o RestartIntent tem bool
// e buracos de alinhamento). Os dois apps são o mesmo alvo little-endian, como o PC dos testes.
struct Wire {
  uint32_t magic;
  uint8_t version;
  uint8_t kind;
  uint8_t netTarget;
  uint8_t useOffset;
  uint32_t offset;
  uint16_t chapter;
  char path[160];
  uint8_t reserved[2];
  uint32_t sum;
};
static_assert(sizeof(Wire) == kWireSize, "formato da intencao");
static_assert(sizeof(Wire::path) == sizeof(RestartIntent::path), "caminho da intencao");

// FNV-1a 32 bits sobre tudo antes da soma.
uint32_t checksum(const Wire& w) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&w);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < offsetof(Wire, sum); ++i) h = (h ^ p[i]) * 16777619u;
  return h;
}

}  // namespace

void encode(const RestartIntent& in, uint8_t (&out)[kWireSize]) {
  Wire w;
  memset(&w, 0, sizeof w);
  w.magic = kMagic;
  w.version = kVersion;
  w.kind = uint8_t(in.kind);
  w.netTarget = uint8_t(in.netTarget);
  w.useOffset = in.useOffset ? 1 : 0;
  w.offset = in.offset;
  w.chapter = in.chapter;
  memcpy(w.path, in.path, sizeof w.path - 1);  // o último byte fica 0: o caminho sempre termina
  w.sum = checksum(w);
  memcpy(out, &w, sizeof w);
}

Verdict decode(const uint8_t* buf, size_t len, bool softwareReset, RestartIntent& out) {
  if (len == 0) return Verdict::Empty;
  if (!softwareReset) return Verdict::NotSoftwareReset;
  if (len != kWireSize) return Verdict::BadVersion;  // outro tamanho é outro formato
  Wire w;
  memcpy(&w, buf, sizeof w);
  if (w.magic != kMagic) return Verdict::BadMagic;
  if (w.version != kVersion) return Verdict::BadVersion;
  if (w.sum != checksum(w)) return Verdict::BadSum;
  if (w.kind != uint8_t(IntentKind::Library) && w.kind != uint8_t(IntentKind::Book)) return Verdict::BadField;
  if (w.netTarget > uint8_t(NetTarget::Networks) || w.useOffset > 1) return Verdict::BadField;
  if (!memchr(w.path, '\0', sizeof w.path)) return Verdict::BadPath;
  RestartIntent r;
  r.kind = IntentKind(w.kind);
  r.netTarget = NetTarget(w.netTarget);
  r.useOffset = w.useOffset != 0;
  r.offset = w.offset;
  r.chapter = w.chapter;
  memcpy(r.path, w.path, sizeof r.path);
  out = r;
  return Verdict::Ok;
}

RestartIntent exitIntent(Verdict v, const RestartIntent& received) {
  RestartIntent r;
  if (v == Verdict::Ok) {
    r = received;
    r.netTarget = NetTarget::None;
  } else {
    r.kind = IntentKind::Library;
    strcpy(r.path, "/books");  // a raiz da biblioteca (ui::LibraryScreen::kRoot)
  }
  return r;
}

void describe(const RestartIntent& in, char* out, size_t cap) {
  snprintf(out, cap, "tipo=%s pos=%d cap=%u off=%lu caminho=\"%s\"", name(in.kind), int(in.useOffset),
           unsigned(in.chapter), (unsigned long)in.offset, in.path);
}

const char* name(Verdict v) {
  static const char* const k[] = {"ok", "vazia", "reset", "magic", "versao", "soma", "campo", "caminho"};
  return size_t(v) < sizeof k / sizeof *k ? k[size_t(v)] : "?";
}

const char* name(IntentKind k) {
  static const char* const n[] = {"nenhum", "biblioteca", "livro"};
  return size_t(k) < sizeof n / sizeof *n ? n[size_t(k)] : "?";
}

const char* name(NetTarget t) {
  static const char* const n[] = {"nenhuma", "catalogos", "receber", "redes"};
  return size_t(t) < sizeof n / sizeof *n ? n[size_t(t)] : "?";
}

}  // namespace cyd::handoff
