#include "hal/PowerHal.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <string.h>

#include "board_cyd2usb.h"

namespace cyd::hal {
namespace {

constexpr uint32_t kRtcMagic = 0xC1D0B00Cu;
constexpr uint32_t kNoInitMagic = 0x5EB0071Du;

// Toda a RTC dos dois apps fica neste arquivo, que os dois compilam igual: o sono da Rede acorda no Leitor e o
// noinit atravessa a troca de app, então os endereços precisam bater (tools/rtc-layout.sh, no CI; issue #45).
struct RtcBlock {
  uint32_t magic;
  uint16_t lowBatteryDivider;  // no buraco de alinhamento antes do resume: o bloco não cresce
  RtcResume resume;
};
static_assert(sizeof(RtcBlock) == 184, "RtcBlock");

// Bytes crus, não um RtcBlock (issue #30): RtcResume tem inicializadores de membro, então um RtcBlock global tem
// construtor, e o construtor roda em TODO boot — inclusive ao acordar do sono —, zerando caminho, capítulo e
// posição e deixando só o magic (sem inicializador). O livro "retomado" virava um caminho vazio ("Formato não
// suportado"). Zerada só no boot frio (seção .rtc.data); o sono profundo mantém os bytes.
RTC_DATA_ATTR uint32_t s_rtcRaw[(sizeof(RtcBlock) + 3) / 4];

RtcBlock loadRtc() {
  RtcBlock b;
  memcpy(&b, s_rtcRaw, sizeof b);
  return b;
}

void storeRtc(const RtcBlock& b) { memcpy(s_rtcRaw, &b, sizeof b); }

// Sobrevive a panic/WDT/esp_restart (não é inicializada no boot); validada pelo magic.
RTC_NOINIT_ATTR uint32_t s_noinitMagic;
RTC_NOINIT_ATTR uint32_t s_abnormalResets;
bool s_counted = false;

const gpio_num_t kLedPins[] = {gpio_num_t(board::kLedR), gpio_num_t(board::kLedG), gpio_num_t(board::kLedB)};
// Retidos por CydTouch::prepareForDeepSleep (SPI do toque); soltos aqui, antes de o driver do toque iniciar.
const gpio_num_t kTouchPins[] = {gpio_num_t(board::kTouchCs), gpio_num_t(board::kTouchClk),
                                 gpio_num_t(board::kTouchMosi)};

void countResetOnce() {
  if (s_counted) return;
  s_counted = true;
  if (s_noinitMagic != kNoInitMagic) {
    s_noinitMagic = kNoInitMagic;
    s_abnormalResets = 0;
  }
  if (PowerHal::lastResetAbnormal()) ++s_abnormalResets;
}

}  // namespace

void PowerHal::begin() {
  for (gpio_num_t p : kLedPins) gpio_hold_dis(p);
  for (gpio_num_t p : kTouchPins) gpio_hold_dis(p);
  gpio_hold_dis(gpio_num_t(board::kVibeMotor));
  gpio_deep_sleep_hold_dis();
  for (gpio_num_t p : kLedPins) {
    pinMode(p, OUTPUT);
    digitalWrite(p, board::kLedActiveLow ? HIGH : LOW);  // LED apagado
  }
  // ADC (Arduino-ESP32 3.3.12, esp32-hal-adc.c): analogSetPinAttenuation() num pino que ainda não é canal
  // ADC só registra "Pin is not configured as analog channel" (era o erro do boot na 0.2.0, com o
  // pinMode(INPUT) antes). O canal nasce na 1ª leitura (__analogInit), com a atenuação padrão do core, que
  // já é 11 dB (150–2.450 mV; ADR-0010). Depois disso a atenuação por pino vale.
  (void)analogReadMilliVolts(board::kBatteryAdc);
  (void)analogRead(board::kLdrAdc);
  analogSetPinAttenuation(board::kLdrAdc, ADC_0db);  // LDR: tensão baixa no divisor; 0 dB dá mais resolução
  countResetOnce();
}

uint16_t PowerHal::readLdrRaw() {
  uint32_t sum = 0;
  constexpr int kN = 4;
  for (int i = 0; i < kN; ++i) sum += analogRead(board::kLdrAdc);
  return uint16_t(sum / kN);
}

uint16_t PowerHal::readBatteryAdcMv() {
  uint32_t sum = 0;
  constexpr int kN = 8;
  for (int i = 0; i < kN; ++i) sum += analogReadMilliVolts(board::kBatteryAdc);
  return uint16_t(sum / kN);
}

void PowerHal::deepSleep(const RtcResume* r, bool allowTouchWake, uint16_t lowBatteryDivider) {
  RtcBlock b;
  memset(&b, 0, sizeof b);
  b.lowBatteryDivider = lowBatteryDivider;
  if (r) {
    b.resume = *r;
    b.resume.path[sizeof b.resume.path - 1] = '\0';
    b.magic = kRtcMagic;
  }
  storeRtc(b);
  // LED RGB ativo em nível baixo: prende em alto para não acender fraco (validar, ADR-0010 §11).
  for (gpio_num_t p : kLedPins) {
    digitalWrite(p, board::kLedActiveLow ? HIGH : LOW);
    gpio_hold_en(p);
  }
  // Motor de vibração: o pino solto no sono liga o módulo (vibrava sem parar). Preso em baixo; o
  // pinMode tira o PWM do pino antes.
  pinMode(board::kVibeMotor, OUTPUT);
  digitalWrite(board::kVibeMotor, LOW);
  gpio_hold_en(gpio_num_t(board::kVibeMotor));
  gpio_deep_sleep_hold_en();

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  // GPIO36 é só entrada, sem pull interno (pull-up do PENIRQ no XPT2046/placa). O ext0 mantém o domínio
  // RTC_PERIPH ligado sozinho (o IDF faz isso; nada aqui chama esp_sleep_pd_config).
  const esp_err_t e0 = allowTouchWake ? esp_sleep_enable_ext0_wakeup(gpio_num_t(board::kTouchIrq), 0) : ESP_OK;
  const esp_err_t e1 = esp_sleep_enable_ext1_wakeup(1ULL << board::kBootButton, ESP_EXT1_WAKEUP_ALL_LOW);
  Serial.printf("SONO irq=%d toque_desperta=%d ext0=%d ext1=%d retomar=%d len=%u\n", digitalRead(board::kTouchIrq),
                int(allowTouchWake), int(e0), int(e1), int(b.magic == kRtcMagic), unsigned(strlen(b.resume.path)));
  Serial.flush();
  esp_deep_sleep_start();
  for (;;) {
  }
}

WakeCause PowerHal::wakeCause(RtcResume& out, bool& hasResume, uint16_t& lowBatteryDivider) {
  hasResume = false;
  WakeCause c;
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT0: c = WakeCause::Touch; break;
    case ESP_SLEEP_WAKEUP_EXT1: c = WakeCause::BootButton; break;
    case ESP_SLEEP_WAKEUP_UNDEFINED: c = WakeCause::PowerOn; break;
    default: c = WakeCause::Other; break;
  }
  RtcBlock b = loadRtc();
  if (c != WakeCause::PowerOn && b.magic == kRtcMagic) {
    out = b.resume;
    out.path[sizeof(out.path) - 1] = '\0';
    hasResume = true;
  }
  lowBatteryDivider = c != WakeCause::PowerOn ? b.lowBatteryDivider : 0;
  b.magic = 0;  // consome
  b.lowBatteryDivider = 0;
  storeRtc(b);
  return c;
}

const char* PowerHal::resetReasonName() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "energia";
    case ESP_RST_EXT: return "externo";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "WDT int.";
    case ESP_RST_TASK_WDT: return "WDT tarefa";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_DEEPSLEEP: return "sono profundo";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "SDIO";
    default: return "desconhecido";
  }
}

bool PowerHal::lastResetPanicOrWdt() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return true;
    default:
      return false;
  }
}

bool PowerHal::lastResetAbnormal() {
  return lastResetPanicOrWdt() || esp_reset_reason() == ESP_RST_BROWNOUT;
}

uint32_t PowerHal::abnormalResetCount() {
  countResetOnce();
  return s_abnormalResets;
}

}  // namespace cyd::hal
