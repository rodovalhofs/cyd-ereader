// Pinos e constantes da placa CYD2USB (ESP32-2432S028R, 2 USB). ÚNICO lugar com pinagem.
// Fontes: docs/pesquisa/fase1-pesquisa-tecnica.md, ADR-0003 e ADR-0010.
#pragma once
#include <stdint.h>

namespace board {

// Display: HSPI
constexpr int8_t kTftMosi = 13;
constexpr int8_t kTftMiso = 12;
constexpr int8_t kTftSck  = 14;
constexpr int8_t kTftCs   = 15;
constexpr int8_t kTftDc   = 2;
constexpr int8_t kTftRst  = -1;   // ligado ao EN da placa
constexpr int8_t kTftBl   = 21;   // backlight (PWM)

// Toque XPT2046: SPI por software (barramento próprio)
constexpr int8_t kTouchClk  = 25;
constexpr int8_t kTouchMosi = 32;
constexpr int8_t kTouchMiso = 39;
constexpr int8_t kTouchCs   = 33;
constexpr int8_t kTouchIrq  = 36; // PENIRQ, só entrada; também fonte de despertar (ext0)

// SD: VSPI
constexpr int8_t kSdSck  = 18;
constexpr int8_t kSdMiso = 19;
constexpr int8_t kSdMosi = 23;
constexpr int8_t kSdCs   = 5;

// LED RGB (ativo em nível baixo)
constexpr int8_t kLedR = 4;
constexpr int8_t kLedG = 16;
constexpr int8_t kLedB = 17;
constexpr bool   kLedActiveLow = true;

// Analógicos e botão
constexpr int8_t kLdrAdc     = 34;
constexpr int8_t kBatteryAdc = 35;
constexpr int8_t kBootButton = 0;  // despertar do sono profundo (ext1)

// Som e vibração (issue #36): alto-falante no conector SPEAK (DAC 2 = GPIO26, amplificador da placa) e motor
// de vibração no CN1 (GPIO27, por um transistor com diodo; a placa não tem driver de motor).
constexpr int8_t kSpeakerDac = 26;
constexpr int8_t kVibeMotor  = 27;

// Tela: retrato 240x320
constexpr uint16_t kScreenW = 240;
constexpr uint16_t kScreenH = 320;
constexpr uint16_t kBandH   = 40;  // altura da faixa de desenho (ADR-0009)

}  // namespace board

#ifndef CYD_SD_FREQ_HZ
#define CYD_SD_FREQ_HZ 20000000  // ADR-0003
#endif
