// Energia: ADC da bateria (GPIO35), sono profundo com despertar ext0/ext1 e memória RTC (ADR-0010).
#pragma once
#include <stdint.h>

namespace cyd::hal {

// Estado guardado na memória RTC ao dormir (sobrevive ao sono profundo, não ao corte de energia).
struct RtcResume {
  uint64_t bookId = 0;
  uint16_t chapter = 0;
  uint32_t offset = 0;
  char path[160] = {0};  // caminho do livro (mesmo limite dos caminhos do store)
};

enum class WakeCause : uint8_t { PowerOn, Touch, BootButton, Other };

class PowerHal {
 public:
  void begin();  // libera os pinos retidos no sono e configura o ADC

  uint16_t readBatteryAdcMv();  // GPIO35, 12 dB, analogReadMilliVolts, média de 8 amostras
  // LDR do CYD (GPIO34), 0 dB, valor bruto 0..4095 (média de 4). No CYD, mais luz -> valor MENOR (o LDR puxa
  // o nó para o GND); a calibração (brilho.ldr_claro/ldr_escuro) não depende desse sentido.
  uint16_t readLdrRaw();

  // Grava r na RTC, prende o LED apagado e dorme. ext0 (GPIO36 baixo) só se allowTouchWake; ext1 (GPIO0
  // ALL_LOW) sempre. Validar no hardware se ext0+ext1 funcionam juntos (ADR-0010 §10). lowBatteryDivider: o
  // divisor da bateria ao dormir por carga crítica (0 = outro motivo); o settings.txt só é lido depois de montar
  // o cartão, e com isto o boot confere a carga antes.
  [[noreturn]] void deepSleep(const RtcResume* r, bool allowTouchWake, uint16_t lowBatteryDivider = 0);

  // Motivo do despertar; se houver estado válido na RTC, copia para out, consome-o e devolve true em hasResume.
  // lowBatteryDivider: o que o deepSleep gravou (0 sem sono), também consumido.
  WakeCause wakeCause(RtcResume& out, bool& hasResume, uint16_t& lowBatteryDivider);

  // Motivo do último reset (texto curto) e se foi anormal (panic/WDT/brownout).
  static const char* resetReasonName();
  static bool lastResetAbnormal();
  static bool lastResetPanicOrWdt();
  // Reinícios anormais acumulados (RTC_NOINIT; zera ao faltar energia) — virada automática (§16.7 item 8).
  static uint32_t abnormalResetCount();
};

}  // namespace cyd::hal
