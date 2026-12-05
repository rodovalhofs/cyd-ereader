#include "store/Settings.h"

#include <cstdio>
#include <cstring>

#include "store/AtomicWrite.h"
#include "store/KeyValue.h"
#include "store/Parse.h"

namespace cyd::store {
namespace {
constexpr const char* kDir = "/.cyd";
constexpr const char* kPath = "/.cyd/settings.txt";
constexpr uint32_t kFormatVersion = 1;
// Tempos de energia: no máximo 1 dia. Acima disso a linha é ignorada; assim s*1000 cabe no uint32 de ms.
constexpr uint32_t kMaxEnergyS = 86400;

struct Ctx {
  Settings* s;
  bool haveVersion;
};

// Valor inválido ou fora da faixa: a linha é ignorada e a chave mantém o padrão.
void onPair(const char* k, const char* v, void* c) {
  Ctx& ctx = *static_cast<Ctx*>(c);
  Settings& s = *ctx.s;
  uint32_t n;
  bool b;
  if (!std::strcmp(k, "versao")) {
    ctx.haveVersion = detail::parseU32(v, 0xFFFFFFFFu, n) && n == kFormatVersion;
  } else if (!std::strcmp(k, "fonte.leitura")) {
    if (*v && std::strlen(v) < sizeof s.readingFont) std::strcpy(s.readingFont, v);
  } else if (!std::strcmp(k, "layout.margem_px")) {
    if (detail::parseU32(v, 255, n)) s.marginPx = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "layout.entrelinha_pct")) {
    if (detail::parseU32(v, 255, n)) s.lineSpacingPct = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "layout.recuo_px")) {
    if (detail::parseU32(v, 255, n)) s.indentPx = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "layout.justificar")) {
    if (detail::parseBool(v, b)) s.justify = b;
  } else if (!std::strcmp(k, "brilho.nivel")) {
    if (detail::parseU32(v, 100, n)) s.brightness = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "energia.escurecer_s")) {
    if (detail::parseU32(v, kMaxEnergyS, n)) s.dimAfterS = n;
  } else if (!std::strcmp(k, "energia.apagar_s")) {
    if (detail::parseU32(v, kMaxEnergyS, n)) s.offAfterS = n;
  } else if (!std::strcmp(k, "energia.dormir_s")) {
    if (detail::parseU32(v, kMaxEnergyS, n)) s.sleepAfterS = n;
  } else if (!std::strcmp(k, "bateria.instalada")) {
    if (detail::parseBool(v, b)) s.batteryInstalled = b;
  } else if (!std::strcmp(k, "bateria.divisor_x1000")) {
    if (detail::parseU32(v, 0xFFFF, n)) s.batteryDividerX1000 = static_cast<uint16_t>(n);
  } else if (!std::strcmp(k, "biblioteca.abrir_ultimo")) {
    if (detail::parseBool(v, b)) s.openLastBook = b;
  }
}
}  // namespace

Settings defaultSettings() {
  Settings s{};
  std::strcpy(s.readingFont, "literata-20.vlw");
  s.marginPx = 10;
  s.lineSpacingPct = 120;
  s.indentPx = 16;
  s.justify = false;
  s.brightness = 80;
  s.dimAfterS = 60;
  s.offAfterS = 120;
  s.sleepAfterS = 0;
  s.batteryInstalled = false;
  s.batteryDividerX1000 = 2000;
  s.openLastBook = false;
  return s;
}

Status loadSettings(FileSystem& fs, Settings& out) {
  out = defaultSettings();
  uint8_t buf[768];
  size_t n = 0;
  Settings parsed = defaultSettings();
  const auto parse = [&]() {
    parsed = defaultSettings();
    Ctx ctx{&parsed, false};
    parseKeyValues(reinterpret_cast<const char*>(buf), n, onPair, &ctx);
    return ctx.haveVersion;  // sem "versao=1": não é um settings.txt nosso
  };
  const Status st = readWithRecovery(fs, kPath, buf, sizeof buf, n);
  if (st == Status::NotFound || st == Status::IoError) return st;
  bool ok = st == Status::Ok && parse();
  // X legível mas inválido: ADR-0012 §4 manda usar X.bak.
  if (!ok) ok = readBackup(fs, kPath, buf, sizeof buf, n) == Status::Ok && parse();
  if (!ok) return Status::Corrupt;
  out = parsed;
  return Status::Ok;
}

Status saveSettings(FileSystem& fs, const Settings& s) {
  char text[512];
  const int n = std::snprintf(
      text, sizeof text,
      "versao=%u\nfonte.leitura=%s\nlayout.margem_px=%u\nlayout.entrelinha_pct=%u\nlayout.recuo_px=%u\n"
      "layout.justificar=%u\nbrilho.nivel=%u\nenergia.escurecer_s=%lu\nenergia.apagar_s=%lu\n"
      "energia.dormir_s=%lu\nbateria.instalada=%u\nbateria.divisor_x1000=%u\nbiblioteca.abrir_ultimo=%u\n",
      static_cast<unsigned>(kFormatVersion), s.readingFont, static_cast<unsigned>(s.marginPx),
      static_cast<unsigned>(s.lineSpacingPct), static_cast<unsigned>(s.indentPx), s.justify ? 1u : 0u,
      static_cast<unsigned>(s.brightness), static_cast<unsigned long>(s.dimAfterS),
      static_cast<unsigned long>(s.offAfterS), static_cast<unsigned long>(s.sleepAfterS),
      s.batteryInstalled ? 1u : 0u, static_cast<unsigned>(s.batteryDividerX1000), s.openLastBook ? 1u : 0u);
  if (n < 0 || static_cast<size_t>(n) >= sizeof text) return Status::IoError;
  if (!fs.mkdirs(kDir)) return Status::IoError;
  return writeAtomically(fs, kPath, reinterpret_cast<const uint8_t*>(text), static_cast<size_t>(n));
}

}  // namespace cyd::store
