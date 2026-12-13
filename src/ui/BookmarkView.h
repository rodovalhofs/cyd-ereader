// Tela "Marcadores" (fase 5, issue #21): lista paginada dos marcadores do livro aberto — trecho do começo da
// página e "percentual · capítulo". Tocar num marcador abre a página; "Apagar" liga o modo de apagar (cada toque
// no "x" de uma linha remove aquele marcador e grava) até "Pronto". A lista (store::BookmarkList, ~3,7 KB) fica
// no heap só enquanto a tela está aberta.
#pragma once
#include <stdint.h>

#include <memory>

#include "core/Status.h"
#include "store/BookId.h"
#include "store/Bookmarks.h"
#include "ui/UiContext.h"

namespace cyd::ui {

class BookmarkView {
 public:
  static constexpr int kNone = -1;   // toque sem efeito (trocou de página, apagou, ligou o modo de apagar)
  static constexpr int kClose = -2;  // "Voltar": de volta à página
  static constexpr uint8_t kRows = 6;

  explicit BookmarkView(UiContext& ctx) : ctx_(ctx) {}

  // Lê os marcadores do livro e desenha a 1ª página. NoMemory/IoError: a tela não abre.
  Status enter(store::BookId id);
  void leave();  // libera a lista
  bool isOpen() const { return list_ != nullptr; }
  void draw();
  // kNone, kClose ou o índice do marcador escolhido (válido em at() até leave()).
  int onTap(int16_t x, int16_t y);
  const store::Bookmark* at(int i) const;

 private:
  uint16_t pageCount() const;

  UiContext& ctx_;
  std::unique_ptr<store::BookmarkList> list_;
  store::BookId id_ = 0;
  uint16_t page_ = 0;
  bool deleting_ = false;
  uint32_t removedMs_ = 0;  // última remoção (millis): trava o toque seguinte por um instante
};

}  // namespace cyd::ui
