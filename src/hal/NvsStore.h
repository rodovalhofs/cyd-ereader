// NVS: calibração do toque, guarda de boot (RNF-08) e perfil de painel forçado (ADR-0012 §5).
#pragma once
#include <stdint.h>

namespace cyd::hal {

class NvsStore {
 public:
  static constexpr uint8_t kTouchCalWords = 8;  // calibrateTouch() da LovyanGFX

  bool begin();

  bool loadTouchCal(uint16_t out[kTouchCalWords]);
  bool saveTouchCal(const uint16_t cal[kTouchCalWords]);
  void clearTouchCal();

  // Guarda de boot: o BookId do livro aberto, gravado ao abrir e apagado ao sair ou dormir.
  bool bootGuard(uint64_t& bookId);
  void setBootGuard(uint64_t bookId);
  void clearBootGuard();

  uint8_t panelForce();  // 0 = nenhum, 1 = ST7789, 2 = ILI9341
  void setPanelForce(uint8_t v);

 private:
  bool ok_ = false;
};

}  // namespace cyd::hal
