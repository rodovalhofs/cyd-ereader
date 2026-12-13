#pragma once
#include <cstdint>
#include "reader/ReaderSession.h"

namespace cyd::reader {
class ProgressSaver {  // RF-08: grava <= 3 s depois da virada (prazo 2,5 s + ~0,5 s da troca segura)
 public:
  static constexpr uint32_t kDefaultDelayMs = 2500;
  explicit ProgressSaver(uint32_t delayMs = kDefaultDelayMs) : delayMs_(delayMs) {}
  // Registra a página exibida (rearma o prazo se a posição mudou).
  void onPageShown(Position p, uint16_t permille, uint32_t nowMs);
  bool due(uint32_t nowMs) const;  // o chamador grava com store::saveProgress
  Position pending() const { return pos_; }
  uint16_t pendingPermille() const { return permille_; }
  void markSaved() { dirty_ = false; }
  // A gravação falhou: a posição continua pendente (o flush ao fechar tenta de novo) e o prazo recomeça,
  // para um cartão com defeito não ser tentado a cada volta do laço.
  void retryLater(uint32_t nowMs) { shownAtMs_ = nowMs; }
  bool dirty() const { return dirty_; }  // há posição não gravada (para flush imediato antes de dormir)

 private:
  uint32_t delayMs_;
  Position pos_{};
  uint16_t permille_ = 0;
  uint32_t shownAtMs_ = 0;
  bool dirty_ = false;
};
}  // namespace cyd::reader
