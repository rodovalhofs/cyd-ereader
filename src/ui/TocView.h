// Sumário do EPUB (RF-17, fase 2c): lista paginada das entradas do NCX/nav (ou do spine, "Capítulo N", se o
// livro não tiver sumário utilizável). Abre na página da entrada corrente (a última cuja âncora #id ficou para
// trás), com ela marcada; tocar numa entrada salta para a âncora dela (a página começa no título). As entradas são lidas do book.idx a cada página (sem guardar o sumário na RAM).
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

  // Monta a 1ª página (a da entrada corrente para a posição pos do capítulo aberto) e desenha. IoError/Corrupt:
  // índice ilegível.
  Status enter(uint32_t pos);
  void draw();
  // kNone, kClose ou a linha escolhida (spineOf/fragmentOf dão o destino).
  int onTap(int16_t x, int16_t y);
  uint16_t spineOf(int row) const { return row_[row].spine; }
  uint32_t fragmentOf(int row) const { return row_[row].fragment; }  // 0: início do item do spine

 private:
  struct Row {
    uint16_t spine;
    uint32_t fragment;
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
