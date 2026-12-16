// Tela "Fim do livro" (issue #25): aparece quando o leitor avança na última página (TXT, EPUB ou quadrinho, #56).
// Mostra o título,
// o autor, a capa (EPUB com cover.jpg no cache) e 100%, sem relógio. Botões: Recomeçar (1ª página), Próximo (livro
// seguinte da pasta na ordem da biblioteca; desabilitado se não houver), Biblioteca (pasta do livro) e Voltar
// (fica na última página).
//
// RAM: o BookEndInfo (ponteiros para o livro aberto, que continua aberto enquanto a tela existe) e duas flags; o
// caminho do próximo livro fica no LibraryScreen::selectedPath() (LibraryScreen::locateBook).
#pragma once
#include <stdint.h>

#include "store/BookId.h"
#include "ui/UiContext.h"

namespace cyd::ui {

// O livro que terminou. Os textos são do leitor aberto (vivem enquanto ele estiver aberto).
struct BookEndInfo {
  store::BookId id = 0;
  const char* path = "";
  const char* title = "";   // vazio -> "Sem título"
  const char* author = "";
  bool cover = false;       // cover.jpg no cache do livro
};

class BookEndScreen {
 public:
  explicit BookEndScreen(UiContext& ctx) : ctx_(ctx) {}
  void show(bool hasNext, const BookEndInfo& book);
  void draw();              // redesenha (também na captura "shot")
  // Recomeçar -> Restart; Próximo -> OpenBook (LibraryScreen::selectedPath); Biblioteca -> Library;
  // Voltar -> Reader.
  Nav onTap(int16_t x, int16_t y);

 private:
  UiContext& ctx_;
  BookEndInfo book_;
  char title_[96] = {0};  // cópia: o título de quem chama pode ser temporário
  bool hasNext_ = false;
};

}  // namespace cyd::ui
