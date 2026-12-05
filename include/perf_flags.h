// Chave do build A/B de desempenho da issue #3 (um só lugar). CYD_PERF_LEGACY=1 (ambiente
// cyd2usb_legacy) volta ao caminho da fase 1: fonte lida do SD a cada glifo, sem cache de texto da
// página, abertura com leituras repetidas e toque consultado a cada 10 ms.
#pragma once

#ifndef CYD_PERF_LEGACY
#define CYD_PERF_LEGACY 0
#endif

namespace cyd {
constexpr bool kPerfLegacy = CYD_PERF_LEGACY != 0;
}  // namespace cyd
