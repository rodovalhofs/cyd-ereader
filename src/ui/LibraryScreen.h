// Biblioteca por pastas (RF-04): coleções (subpastas de /books) e livros, paginada. Fase 5 (issue #21): ordem
// Título | Recentes | Autor (biblioteca.ordem, pelo catálogo /.cyd/library.txt) e, na raiz, a linha "Continuar
// lendo" (o last.txt) antes de tudo.
//
// RAM: a pasta é listada inteira na memória estática de sempre (arena de 8 KB + 256 entradas; pasta maior fica
// truncada com aviso). A ordenação usa um rascunho no heap só durante o reload (até kSortScratchMax: chaves de
// 14 B por item + título/autor truncados), liberado logo depois; o catálogo é lido em streaming.
#pragma once
#include <stdint.h>

#include "core/Status.h"
#include "library/FolderListing.h"
#include "store/BookId.h"
#include "ui/UiContext.h"

namespace cyd::ui {

class LibraryScreen {
 public:
  static constexpr const char* kRoot = "/books";
  static constexpr size_t kArenaBytes = 8192;  // arquitetura §5.1
  static constexpr size_t kMaxEntries = 256;
  static constexpr size_t kPathMax = 160;      // limite de caminho do store
  static constexpr uint8_t kMaxDepth = 4;      // coleções aninhadas até 4 níveis (P-06)
  static constexpr size_t kSortScratchMax = 16384;  // rascunho da ordenação (heap, só durante o reload)

  explicit LibraryScreen(UiContext& ctx);

  // Lista a pasta atual (mantém a página se `keepPage`). IoError: cartão com problema.
  Status reload(bool keepPage = false);
  Status enterRoot();
  // Abre a pasta `dir` (/books/...; fora disso, a raiz) — volta do modo rede (fase 3).
  Status enterFolder(const char* dir);
  void draw();  // com o menu por cima, se aberto
  Nav onTap(int16_t x, int16_t y);
  void closeMenu() {
    menuOpen_ = false;
    sortOpen_ = false;
  }
  const char* selectedPath() const { return selected_; }
  // Fim do livro (issue #25): lista a pasta do livro `bookPath` (na ordem atual), na página que o mostra, e põe
  // o livro seguinte em selectedPath(). true se há um seguinte (coleções não contam). Livro fora de /books ou
  // além de kMaxDepth: nada muda (false).
  bool locateBook(const char* bookPath);
  // Console (lib list): itens da pasta atual, na ordem da tela (a linha "Continuar lendo" não conta).
  size_t count() const { return listing_.count(); }
  const library::Entry& at(size_t i) const { return listing_.at(i); }
  const char* folder() const { return folder_; }

 private:
  uint8_t rowsPerPage() const;
  uint16_t pageCount() const;
  uint8_t depth() const;
  bool goUp();
  void drawMenu();
  Nav menuTap(int16_t x, int16_t y);
  void drawSortMenu();
  Nav sortMenuTap(int16_t x, int16_t y);
  void sortListing();                        // ordena a listagem (e acha o título do "Continuar lendo")
  void loadContinue();                       // raiz: lê o last.txt (linha "Continuar lendo")
  size_t slotCount() const { return listing_.count() + (hasContinue_ ? 1 : 0); }
  const library::Entry* entryAtSlot(size_t slot) const;  // nullptr: a linha "Continuar lendo"
  void drawContinueRow(int16_t y, bool alt);
  void loadCards();                         // título/autor dos EPUBs da página (book.idx), uma vez por página
  bool comicThumb(store::File& f, store::BookId id);
  bool drawThumb(store::BookId id, int16_t y);  // miniatura da capa (thumb.565) no lugar do ícone

  UiContext& ctx_;
  library::FolderListing listing_;
  Status lastStatus_ = Status::Ok;
  char folder_[kPathMax];
  char selected_[kPathMax];
  uint16_t page_ = 0;
  bool menuOpen_ = false;  // janela "Menu" (ordem, livros por Wi-Fi, ajustes, dormir, desligar, diagnóstico)
  bool sortOpen_ = false;  // janela "Ordenar por" (Título, Recentes, Autor)
  bool hasContinue_ = false;         // raiz com last.txt de um livro que existe: 1ª linha "Continuar lendo"
  char continuePath_[kPathMax] = {0};
  char continueTitle_[64] = {0};     // título do catálogo (EPUB); vazio -> nome do arquivo
  store::BookId continueId_ = 0;     // para a capa (thumb.565) na linha "Continuar lendo"
  bool continueThumb_ = false;
};

}  // namespace cyd::ui
