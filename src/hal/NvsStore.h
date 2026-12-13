// NVS: calibração do toque, guarda de boot (RNF-08), perfil de painel forçado (ADR-0012 §5) e a intenção de
// reinício da troca Leitor <-> Rede (handoff/Intent.h, issue #45).
#pragma once
#include <stdint.h>

#include "handoff/Intent.h"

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

  // Intenção para o outro app (o chamador troca de app logo depois). Grava e mostra na serial com o tempo gasto.
  bool saveIntent(const handoff::RestartIntent& in);
  // Lê e sempre apaga. Só escreve `out` se devolver Ok (o último reset precisa ter sido por software).
  handoff::Verdict takeIntent(handoff::RestartIntent& out);

 private:
  bool ok_ = false;
};

}  // namespace cyd::hal
