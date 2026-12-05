#include "hal/CydTouch.h"

#include <Arduino.h>

#include "hal/CydDisplay.h"
#include "hal/NvsStore.h"

namespace cyd::hal {

bool CydTouch::begin(NvsStore& nvs) {
  pinMode(board::kTouchIrq, INPUT);  // só entrada; pull-up externo R3 (ADR-0010)
  uint16_t cal[NvsStore::kTouchCalWords];
  calibrated_ = nvs.loadTouchCal(cal);
  if (calibrated_) display_.gfx().setTouchCalibrate(cal);
  return calibrated_;
}

bool CydTouch::pressed() const { return digitalRead(board::kTouchIrq) == LOW; }

bool CydTouch::read(int16_t& x, int16_t& y) {
  lgfx::touch_point_t tp;
  if (display_.gfx().getTouch(&tp, 1) == 0) return false;
  if (tp.x < 0 || tp.y < 0 || tp.x >= CydDisplay::kW || tp.y >= CydDisplay::kH) return false;
  x = tp.x;
  y = tp.y;
  return true;
}

bool CydTouch::calibrate(NvsStore& nvs, uint32_t fg565, uint32_t bg565) {
  uint16_t cal[NvsStore::kTouchCalWords];
  auto& g = display_.gfx();
  g.calibrateTouch(cal, lgfx::rgb565_t(uint16_t(fg565)), lgfx::rgb565_t(uint16_t(bg565)), 15);
  calibrated_ = true;
  return nvs.saveTouchCal(cal);
}

void CydTouch::prepareForDeepSleep() {
  // Toda leitura da LovyanGFX termina com o comando 0x80 (PD1=PD0=0: power-down entre conversões, PENIRQ
  // habilitado). Uma leitura bruta garante esse estado mesmo se o toque nunca foi lido neste boot.
  // (Conferir no datasheet do XPT2046 — ADR-0010.)
  lgfx::touch_point_t tp;
  auto cfg = display_.gfx().touch()->config();
  // Com pin_int configurado a leitura é pulada quando não há toque; força a transação desligando-o.
  auto forced = cfg;
  forced.pin_int = -1;
  display_.gfx().touch()->config(forced);
  display_.gfx().getTouchRaw(&tp, 1);
  display_.gfx().touch()->config(cfg);
}

}  // namespace cyd::hal
