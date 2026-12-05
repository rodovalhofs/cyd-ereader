// Âncora da repaginação (fase 2b): ao trocar o tamanho da fonte, as margens ou o espaçamento, a página nova
// abre na linha que contém a âncora (ReaderSession::openAt). A âncora é o início da página que o usuário
// estava lendo quando começou a ajustar; ela fica a mesma enquanto ele só ajusta (A+, A+, A−...), para os
// ajustes não "andarem" o texto para trás a cada passo, e é esquecida na próxima virada de página.
#pragma once
#include "flow/FlowSource.h"

namespace cyd::reader {

class ResizeAnchor {
 public:
  // Deslocamento para reabrir: a âncora guardada, ou pageStart se não houver (e passa a guardá-lo).
  flow::Offset anchorFor(flow::Offset pageStart) {
    if (!valid_) {
      anchor_ = pageStart;
      valid_ = true;
    }
    return anchor_;
  }
  void onPageTurned() { valid_ = false; }  // virada, abrir outro livro: a próxima repaginação parte da página
  bool valid() const { return valid_; }

 private:
  flow::Offset anchor_ = 0;
  bool valid_ = false;
};

}  // namespace cyd::reader
