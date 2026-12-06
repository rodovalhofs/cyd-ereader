// Hora de parede (fase 5, issue #21): a placa não tem RTC com bateria e, até a fase 3 trazer o NTP, o time()
// começa em 1970 a cada boot. Regra única para "a hora é confiável?": o ano é >= kMinValidYear. Sem hora
// válida, quem mostra hora não mostra nada (o cabeçalho do menu de leitura omite o relógio).
// A parte que lê o relógio do sistema fica em src/hal/WallClock.h; aqui só o que dá para testar no PC.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace cyd::core {

constexpr int kMinValidYear = 2025;
// 2025-01-01T00:00:00Z em segundos desde 1970 (UTC). Comparar em UTC basta: nenhum fuso desloca um ano.
constexpr int64_t kMinValidEpoch = 1735689600;

inline bool timeIsValid(int64_t epochSeconds) { return epochSeconds >= kMinValidEpoch; }

// "HH:MM" (24 h) em out (cap >= 6). false (out = "") se hora/minuto estiverem fora da faixa.
inline bool formatClock(int hour, int minute, char* out, size_t cap) {
  if (cap == 0) return false;
  out[0] = '\0';
  if (cap < 6 || hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
  std::snprintf(out, cap, "%02d:%02d", hour, minute);
  return true;
}

}  // namespace cyd::core
