// Tela "Fim do livro" (issue #25): aparece quando o leitor avança na última página (TXT ou EPUB). Mostra o título,
// o autor, a capa (EPUB com cover.jpg no cache) e 100%, sem relógio. Botões: Recomeçar (1ª página), Próximo (livro
// seguinte da pasta na ordem da biblioteca; desabilitado se não houver), Biblioteca (pasta do livro) e Voltar
// (fica na última página).
//
// RAM: nada além de duas flags. O título e o autor vêm do livro aberto (ReaderScreen) na hora de desenhar; o caminho
// do próximo livro fica no LibraryScreen::selectedPath() (LibraryScreen::locateBook).
#pragma once
#include <stdint.h>

#include "ui/UiContext.h"

namespace cyd::ui {

class ReaderScreen;

class BookEndScreen {
 public:
  BookEndScreen(UiContext& ctx, ReaderScreen& reader) : ctx_(ctx), reader_(reader) {}
  void show(bool hasNext);  // confere a capa e desenha
  void draw();              // redesenha (também na captura "shot")
  // Recomeçar -> Restart; Próximo -> OpenBook (LibraryScreen::selectedPath); Biblioteca -> Library;
  // Voltar -> Reader.
  Nav onTap(int16_t x, int16_t y);

 private:
  UiContext& ctx_;
  ReaderScreen& reader_;
  bool hasNext_ = false;
  bool hasCover_ = false;
};

}  // namespace cyd::ui
