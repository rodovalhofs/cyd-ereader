// Sumário do EPUB (RF-17, fase 2c): lista paginada das entradas do NCX/nav (ou do spine, "Capítulo N", se o
// livro não tiver sumário utilizável). Abre na página do capítulo corrente, com ele marcado; tocar numa entrada
// salta para o capítulo. As entradas são lidas do book.idx a cada página (sem guardar o sumário na RAM).
#pragma once
#include <stdint.h>

#include "core/Status.h"
#include "epub/Book.h"
#include "ui/UiContext.h"

namespace cyd::ui {

class EpubBook;

class TocView {
 public:
  static constexpr int kNone = -1;   // toque sem efeito (ou só trocou de página)
  static constexpr int kClose = -2;  // "Voltar": de volta à página
  static constexpr uint8_t kRows = 6;

  TocView(UiContext& ctx, EpubBook& book) : ctx_(ctx), book_(book) {}

  // Monta a 1ª página (a do capítulo corrente) e desenha. IoError/Corrupt: índice ilegível.
  Status enter();
  void draw();
  // kNone, kClose ou o índice do spine escolhido.
  int onTap(int16_t x, int16_t y);

 private:
  struct Row {
    uint16_t spine;
    uint8_t level;
    char title[epub::kMaxTocTitle];
  };
  Status loadPage();
  uint16_t pageCount() const { return count_ == 0 ? 1 : uint16_t((count_ + kRows - 1) / kRows); }

  UiContext& ctx_;
  EpubBook& book_;
  uint16_t count_ = 0;      // entradas (sumário ou spine)
  bool spineMode_ = false;  // sem sumário: lista o spine
  uint16_t page_ = 0;
  int32_t current_ = -1;    // entrada do capítulo corrente (marcada)
  uint8_t rows_ = 0;
  Row row_[kRows]{};
};

}  // namespace cyd::ui
