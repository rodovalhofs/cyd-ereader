// Relógio do sistema (fase 5, issue #21): interface mínima para a interface mostrar a hora quando ela for
// confiável. Hoje nada acerta o relógio (o time() começa em 1970 a cada boot) e o relógio nunca aparece; a
// fase 3 (Wi-Fi/NTP) acerta o relógio com settimeofday/configTzTime e tudo o que usa esta interface passa a
// mostrar a hora sem outra mudança. Regra de validade: core::timeIsValid (ano >= 2025).
#pragma once
#include <stddef.h>
#include <time.h>

#include "core/WallClock.h"

namespace cyd::hal::wallclock {

// A hora do sistema é confiável?
inline bool valid() { return core::timeIsValid(static_cast<int64_t>(time(nullptr))); }

// Hora local agora (fuso do TZ, se a fase 3 configurar). false sem hora válida.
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
