#include "hal/CydTouch.h"

#include <Arduino.h>
#include <driver/gpio.h>

#include "hal/CydDisplay.h"
#include "hal/NvsStore.h"

namespace cyd::hal {

bool CydTouch::begin(NvsStore& nvs) {
  pinMode(board::kTouchIrq, INPUT);  // só entrada; pull-up externo R3 (ADR-0010)
  uint16_t cal[NvsStore::kTouchCalWords];
  calibrated_ = nvs.loadTouchCal(cal);
  if (calibrated_) display_.device().setTouchCalibrate(cal);
  return calibrated_;
}

bool CydTouch::pressed() const { return digitalRead(board::kTouchIrq) == LOW; }

bool CydTouch::read(int16_t& x, int16_t& y) {
  lgfx::touch_point_t tp;
  if (display_.device().getTouch(&tp, 1) == 0) return false;
  if (tp.x < 0 || tp.y < 0 || tp.x >= CydDisplay::kW || tp.y >= CydDisplay::kH) return false;
  x = tp.x;
  y = tp.y;
  return true;
}

bool CydTouch::calibrate(NvsStore& nvs, uint32_t fg565, uint32_t bg565) {
  uint16_t cal[NvsStore::kTouchCalWords];
  auto& g = display_.device();
  g.calibrateTouch(cal, lgfx::rgb565_t(uint16_t(fg565)), lgfx::rgb565_t(uint16_t(bg565)), 15);
  calibrated_ = true;
  return nvs.saveTouchCal(cal);
}

void CydTouch::prepareForDeepSleep() {
  // Toda leitura da LovyanGFX termina com o comando 0x80 (PD1=PD0=0: power-down entre conversões, PENIRQ
  // habilitado). Uma leitura bruta garante esse estado mesmo se o toque nunca foi lido neste boot.
  // (Conferir no datasheet do XPT2046 — ADR-0010.)
  lgfx::touch_point_t tp;
  auto cfg = display_.device().touch()->config();
  // Com pin_int configurado a leitura é pulada quando não há toque; força a transação desligando-o.
  auto forced = cfg;
  forced.pin_int = -1;
  display_.device().touch()->config(forced);
  display_.device().getTouchRaw(&tp, 1);
  display_.device().touch()->config(cfg);

  // Bug do "Dormir" sem despertar pelo toque: no sono profundo os pinos do SPI por software do toque
  // soltam (flutuam). Com o CS flutuando baixo, ruído no CLK grava comandos-lixo no XPT2046 (ex.: PD=11,
  // PENIRQ desabilitado) e o GPIO36 nunca desce. Prende CS alto (chip desselecionado), CLK e DIN baixos;
  // 25/32/33 são RTC e o hold vale no sono (gpio_deep_sleep_hold_en no PowerHal). O PowerHal::begin solta.
  const struct {
    int8_t pin;
    uint32_t level;
  } kHold[] = {{board::kTouchCs, 1}, {board::kTouchClk, 0}, {board::kTouchMosi, 0}};
  for (const auto& h : kHold) {
    const gpio_num_t p = gpio_num_t(h.pin);
    gpio_hold_dis(p);
    gpio_set_direction(p, GPIO_MODE_OUTPUT);
    gpio_set_level(p, h.level);
    gpio_hold_en(p);
  }
}

}  // namespace cyd::hal
