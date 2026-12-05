#pragma once
#include <cstdint>
#include "store/FileSystem.h"

namespace cyd::store {
// /.cyd/settings.txt (arquitetura §15). Chaves: fonte.leitura, layout.margem_px, layout.entrelinha_pct,
// layout.recuo_px, layout.justificar, brilho.nivel, energia.escurecer_s, energia.apagar_s,
// energia.dormir_s, bateria.instalada, bateria.divisor_x1000, biblioteca.abrir_ultimo.
// energia.*_s: 0..86400 (1 dia); fora da faixa a linha é ignorada (padrão).
struct Settings {
  char     readingFont[48];      // fonte.leitura
  uint8_t  marginPx;             // layout.margem_px
  uint8_t  lineSpacingPct;       // layout.entrelinha_pct
  uint8_t  indentPx;             // layout.recuo_px
  bool     justify;              // layout.justificar
  uint8_t  brightness;           // brilho.nivel 0..100
  uint32_t dimAfterS;            // energia.escurecer_s
  uint32_t offAfterS;            // energia.apagar_s
  uint32_t sleepAfterS;          // energia.dormir_s (0 = nunca)
  bool     batteryInstalled;     // bateria.instalada
  uint16_t batteryDividerX1000;  // bateria.divisor_x1000
  bool     openLastBook;         // biblioteca.abrir_ultimo
};
// literata-20.vlw, 10, 120, 16, false, 80, 60, 120, 0, false, 2000, false.
Settings defaultSettings();
// Ausente ou corrompido -> `out` = padrões e Status informativo (NotFound / Corrupt); Ok se lido.
Status loadSettings(FileSystem& fs, Settings& out);
Status saveSettings(FileSystem& fs, const Settings& s);
}  // namespace cyd::store
