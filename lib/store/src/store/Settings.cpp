#include "store/Settings.h"

#include <cstdio>
#include <cstring>

#include "store/AtomicWrite.h"
#include "store/KeyValue.h"
#include "store/Parse.h"
#include "store/ReadingSizes.h"

namespace cyd::store {
namespace {
constexpr const char* kDir = "/.cyd";
constexpr const char* kPath = "/.cyd/settings.txt";
constexpr uint32_t kFormatVersion = 1;
// Tempos de energia: no máximo 1 dia. Acima disso a linha é ignorada; assim s*1000 cabe no uint32 de ms.
constexpr uint32_t kMaxEnergyS = 86400;

const char* const kColorNames[] = {"tema", "claro", "sepia", "escuro"};
const char* const kSortNames[kLibrarySortCount] = {"titulo", "recentes", "autor"};
const char* const kStrengthNames[] = {"fraca", "media", "forte"};  // vibra.forca 1..3
const char* const kCueNames[] = {"nada", "som", "vibra", "ambos"};

// Índice de `v` em `names` (n nomes) ou -1.
int nameIndex(const char* v, const char* const* names, int n) {
  for (int i = 0; i < n; ++i)
    if (!std::strcmp(v, names[i])) return i;
  return -1;
}

// 1..cap-1 caracteres, só letras/dígitos ASCII e os de `extra` (nada de espaço: o valor vai inteiro para o
// configTzTime/servidor NTP).
bool validChars(const char* v, size_t cap, const char* extra) {
  const size_t n = std::strlen(v);
  if (n == 0 || n >= cap) return false;
  for (const char* p = v; *p; ++p) {
    const char c = *p;
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    if (!alnum && !std::strchr(extra, c)) return false;
  }
  return true;
}

bool validThemeId(const char* v) {
  const size_t n = std::strlen(v);
  if (n == 0 || n >= sizeof(Settings::theme)) return false;
  for (const char* p = v; *p; ++p)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) return false;
  return true;
}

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
  } else if (!std::strcmp(k, "fonte.tamanho")) {
    if (detail::parseU32(v, 255, n) && readingSizeIndex(static_cast<uint8_t>(n)) >= 0) s.fontPx = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "fonte.memoria")) {
    if (!std::strcmp(v, "flash")) s.fontInRam = false;
    else if (!std::strcmp(v, "ram")) s.fontInRam = true;
  } else if (!std::strcmp(k, "leitura.cores")) {
    for (uint8_t i = 0; i < 4; ++i)
      if (!std::strcmp(v, kColorNames[i])) s.readingColors = static_cast<ReadingColors>(i);
  } else if (!std::strcmp(k, "tema")) {
    if (validThemeId(v)) std::strcpy(s.theme, v);
  } else if (!std::strcmp(k, "leitura.ilustracoes")) {
    if (detail::parseBool(v, b)) s.illustrations = b;
  } else if (!std::strcmp(k, "brilho.auto")) {
    if (detail::parseBool(v, b)) s.autoBrightness = b;
  } else if (!std::strcmp(k, "brilho.auto_min")) {
    if (detail::parseU32(v, 100, n)) s.autoMinPct = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "brilho.ldr_claro")) {
    if (detail::parseU32(v, 4095, n)) s.ldrBright = static_cast<uint16_t>(n);
  } else if (!std::strcmp(k, "brilho.ldr_escuro")) {
    if (detail::parseU32(v, 4095, n)) s.ldrDark = static_cast<uint16_t>(n);
  } else if (!std::strcmp(k, "rede.ntp")) {
    if (validChars(v, sizeof(Settings::ntpServer), "-.")) std::strcpy(s.ntpServer, v);
  } else if (!std::strcmp(k, "biblioteca.ordem")) {
    parseLibrarySort(v, s.librarySort);
  } else if (!std::strcmp(k, "som.ligado")) {
    if (detail::parseBool(v, b)) s.soundOn = b;
  } else if (!std::strcmp(k, "som.volume")) {
    if (detail::parseU32(v, 100, n)) s.soundVolume = static_cast<uint8_t>(n);
  } else if (!std::strcmp(k, "vibra.ligada")) {
    if (detail::parseBool(v, b)) s.vibeOn = b;
  } else if (!std::strcmp(k, "vibra.forca")) {
    const int i = nameIndex(v, kStrengthNames, 3);
    if (i >= 0) s.vibeStrength = static_cast<uint8_t>(i + 1);
  } else if (!std::strcmp(k, "som.pagina") || !std::strcmp(k, "som.toque")) {
    const int i = nameIndex(v, kCueNames, 4);
    if (i >= 0) (k[4] == 'p' ? s.pageCue : s.tapCue) = static_cast<ReadingCue>(i);
  }
}
}  // namespace

const char* librarySortName(LibrarySort s) {
  const unsigned i = static_cast<unsigned>(s);
  return kSortNames[i < kLibrarySortCount ? i : 0];
}

bool parseLibrarySort(const char* v, LibrarySort& out) {
  for (uint8_t i = 0; i < kLibrarySortCount; ++i) {
    if (!std::strcmp(v, kSortNames[i])) {
      out = static_cast<LibrarySort>(i);
      return true;
    }
  }
  return false;
}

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
  s.sleepAfterS = 600;  // ADR-0010 §8: dorme 10 min depois da última atividade
  s.batteryInstalled = false;
  s.batteryDividerX1000 = 2000;
  s.openLastBook = false;
  s.fontPx = kDefaultReadingSize;
  s.fontInRam = false;
  s.readingColors = ReadingColors::Theme;
  std::strcpy(s.theme, "classico");
  s.autoBrightness = false;
  s.autoMinPct = 10;
  s.ldrBright = 100;
  s.ldrDark = 2500;
  std::strcpy(s.ntpServer, "pool.ntp.org");
  s.librarySort = LibrarySort::Title;
  s.soundOn = true;
  s.soundVolume = 60;
  s.vibeOn = true;
  s.vibeStrength = 3;  // motor em 3,3 V: a "forte" é a que se sente
  s.pageCue = ReadingCue::None;
  s.tapCue = ReadingCue::None;
  s.illustrations = true;
  return s;
}

Status loadSettings(FileSystem& fs, Settings& out) {
  out = defaultSettings();
  uint8_t buf[1024];
  size_t n = 0;
  Settings parsed = defaultSettings();
  const auto parse = [&](Status st) {
    if (st == Status::Truncated) {  // editado à mão além de 1 KB: vale o que coube, menos a última linha cortada
      n = sizeof buf;
      while (n > 0 && buf[n - 1] != '\n') --n;
    } else if (st != Status::Ok) {
      return false;
    }
    parsed = defaultSettings();
    Ctx ctx{&parsed, false};
    parseKeyValues(reinterpret_cast<const char*>(buf), n, onPair, &ctx);
    return ctx.haveVersion;  // sem "versao=1": não é um settings.txt nosso
  };
  const Status st = readWithRecovery(fs, kPath, buf, sizeof buf, n);
  if (st == Status::NotFound || st == Status::IoError) return st;
  bool ok = parse(st);
  // X legível mas inválido: ADR-0012 §4 manda usar X.bak.
  if (!ok) ok = parse(readBackup(fs, kPath, buf, sizeof buf, n));
  if (!ok) return Status::Corrupt;
  out = parsed;
  return Status::Ok;
}

Status saveSettings(FileSystem& fs, const Settings& s) {
  char text[1024];
  const unsigned colors = static_cast<unsigned>(s.readingColors) < 4 ? static_cast<unsigned>(s.readingColors) : 0u;
  const int n = std::snprintf(
      text, sizeof text,
      "versao=%u\nfonte.leitura=%s\nlayout.margem_px=%u\nlayout.entrelinha_pct=%u\nlayout.recuo_px=%u\n"
      "layout.justificar=%u\nbrilho.nivel=%u\nenergia.escurecer_s=%lu\nenergia.apagar_s=%lu\n"
      "energia.dormir_s=%lu\nbateria.instalada=%u\nbateria.divisor_x1000=%u\nbiblioteca.abrir_ultimo=%u\n"
      "fonte.tamanho=%u\nfonte.memoria=%s\nleitura.cores=%s\ntema=%s\nbrilho.auto=%u\nbrilho.auto_min=%u\n"
      "brilho.ldr_claro=%u\nbrilho.ldr_escuro=%u\nbiblioteca.ordem=%s\nrede.ntp=%s\nsom.ligado=%u\nsom.volume=%u\n"
      "vibra.ligada=%u\nvibra.forca=%s\nsom.pagina=%s\nsom.toque=%s\nleitura.ilustracoes=%u\n",
      static_cast<unsigned>(kFormatVersion), s.readingFont, static_cast<unsigned>(s.marginPx),
      static_cast<unsigned>(s.lineSpacingPct), static_cast<unsigned>(s.indentPx), s.justify ? 1u : 0u,
      static_cast<unsigned>(s.brightness), static_cast<unsigned long>(s.dimAfterS),
      static_cast<unsigned long>(s.offAfterS), static_cast<unsigned long>(s.sleepAfterS),
      s.batteryInstalled ? 1u : 0u, static_cast<unsigned>(s.batteryDividerX1000), s.openLastBook ? 1u : 0u,
      static_cast<unsigned>(s.fontPx), s.fontInRam ? "ram" : "flash", kColorNames[colors], s.theme,
      s.autoBrightness ? 1u : 0u, static_cast<unsigned>(s.autoMinPct), static_cast<unsigned>(s.ldrBright),
      static_cast<unsigned>(s.ldrDark), librarySortName(s.librarySort), s.ntpServer, s.soundOn ? 1u : 0u,
      static_cast<unsigned>(s.soundVolume), s.vibeOn ? 1u : 0u,
      kStrengthNames[s.vibeStrength >= 1 && s.vibeStrength <= 3 ? s.vibeStrength - 1 : 1],
      kCueNames[static_cast<unsigned>(s.pageCue) & 3], kCueNames[static_cast<unsigned>(s.tapCue) & 3],
      s.illustrations ? 1u : 0u);
  if (n < 0 || static_cast<size_t>(n) >= sizeof text) return Status::IoError;
  if (!fs.mkdirs(kDir)) return Status::IoError;
  return writeAtomically(fs, kPath, reinterpret_cast<const uint8_t*>(text), static_cast<size_t>(n));
}

}  // namespace cyd::store
