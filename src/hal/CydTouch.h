// Toque XPT2046 (SPI por software via LovyanGFX), calibração na NVS e nível do PENIRQ (ADR-0002/0010).
#pragma once
#include <stdint.h>

namespace cyd::hal {

class CydDisplay;
class NvsStore;

class CydTouch {
 public:
  explicit CydTouch(CydDisplay& display) : display_(display) {}

  bool begin(NvsStore& nvs);  // carrega a calibração; false se não houver (exige a tela de calibração)
  bool calibrated() const { return calibrated_; }
  bool pressed() const;                  // GPIO36 em nível baixo (barato, sem SPI)
  bool read(int16_t& x, int16_t& y);     // coordenadas calibradas na rotação atual
  // Rotina da LovyanGFX (4 cantos) e gravação na NVS (RF-02). A tela de instruções é da UI.
  bool calibrate(NvsStore& nvs, uint32_t fg565, uint32_t bg565);
  // XPT2046 em power-down com o PENIRQ habilitado e os pinos do SPI do toque retidos (CS alto, CLK/DIN
  // baixos) durante o sono; o PowerHal::begin solta a retenção no boot seguinte.
  void prepareForDeepSleep();

 private:
  CydDisplay& display_;
  bool calibrated_ = false;
};

}  // namespace cyd::hal
