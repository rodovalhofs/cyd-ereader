// Relógio do sistema, só na Rede (0.7.0): o NTP acerta a hora ao conectar (WifiHal::startClock, fuso
// core::kTimezone) e o cabeçalho da Rede mostra HH:MM. O Leitor não mostra hora: a placa a perde sem energia e,
// sem cristal de 32 kHz, ela desvia durante o sono. Regra de validade: core::timeIsValid (ano >= 2025).
#pragma once
#include <stddef.h>
#include <stdlib.h>
#include <time.h>

#include "core/WallClock.h"

namespace cyd::hal::wallclock {

// Aplica o fuso de Brasília (core::kTimezone) ao localtime(). O configTzTime do NTP faz o mesmo; isto vale
// para a hora acertada por outro caminho (comando "hora").
inline void applyTimezone() {
  setenv("TZ", core::kTimezone, 1);
  tzset();
}

// A hora do sistema é confiável?
inline bool valid() { return core::timeIsValid(static_cast<int64_t>(time(nullptr))); }

// Hora local agora (horário de Brasília, ver applyTimezone). false sem hora válida.
inline bool now(struct tm& out) {
  const time_t t = time(nullptr);
  if (!core::timeIsValid(static_cast<int64_t>(t))) return false;
  return localtime_r(&t, &out) != nullptr;
}

// "HH:MM" local em out (cap >= 6); false e out = "" sem hora válida.
inline bool hhmm(char* out, size_t cap) {
  if (cap) out[0] = '\0';
  struct tm tm {};
  if (!now(tm)) return false;
  return core::formatClock(tm.tm_hour, tm.tm_min, out, cap);
}

}  // namespace cyd::hal::wallclock
