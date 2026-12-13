// Hora de parede (fase 5, issue #21): a placa não tem RTC com bateria e, até a fase 3 trazer o NTP, o time()
// começa em 1970 a cada boot. Regra única para "a hora é confiável?": o ano é >= kMinValidYear. Sem hora
// válida, quem mostra hora não mostra nada (o cabeçalho do menu de leitura omite o relógio).
// A parte que lê o relógio do sistema fica em src/hal/WallClock.h; aqui só o que dá para testar no PC.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace cyd::core {

// Fuso da hora mostrada: horário de Brasília, UTC-3 fixo (sem horário de verão desde o Decreto 9.772/2019).
// Formato POSIX TZ: "<-03>3" = nome "-03", 3 h a OESTE de UTC (o sinal do POSIX é invertido).
constexpr const char* kTimezone = "<-03>3";

constexpr int kMinValidYear = 2025;
// 2025-01-01T00:00:00Z em segundos desde 1970 (UTC). Comparar em UTC basta: nenhum fuso desloca um ano.
constexpr int64_t kMinValidEpoch = 1735689600;

inline bool timeIsValid(int64_t epochSeconds) { return epochSeconds >= kMinValidEpoch; }

// Data UTC de um certificado X.509, nos campos do mbedtls_x509_time (ano com 4 dígitos, mês 1..12).
struct CertTime {
  int year, mon, day, hour, min, sec;
};

// Segundos desde 1970 (UTC) no calendário gregoriano (days_from_civil, de H. Hinnant).
constexpr int64_t epochOf(const CertTime& t) {
  const int64_t y = t.year - (t.mon <= 2 ? 1 : 0);
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (t.mon + (t.mon > 2 ? -3 : 9)) + 2) / 5 + t.day - 1;
  const int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return days * 86400 + t.hour * 3600 + t.min * 60 + t.sec;
}

// O certificado vale em nowUtc (from <= agora <= to)? Só tem sentido com a hora vinda do NTP.
inline bool certValidAt(const CertTime& from, const CertTime& to, int64_t nowUtc) {
  return epochOf(from) <= nowUtc && nowUtc <= epochOf(to);
}

// "HH:MM" (24 h) em out (cap >= 6). false (out = "") se hora/minuto estiverem fora da faixa.
inline bool formatClock(int hour, int minute, char* out, size_t cap) {
  if (cap == 0) return false;
  out[0] = '\0';
  if (cap < 6 || hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
  std::snprintf(out, cap, "%02d:%02d", hour, minute);
  return true;
}

}  // namespace cyd::core
