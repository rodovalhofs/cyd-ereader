// Biblioteca por pastas (RF-04): coleções (subpastas de /books) e livros, paginada.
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

  explicit LibraryScreen(UiContext& ctx);

  // Lista a pasta atual (mantém a página se `keepPage`). IoError: cartão com problema.
  Status reload(bool keepPage = false);
  Status enterRoot();
  // Abre a pasta `dir` (/books/...; fora disso, a raiz) — volta do modo rede (fase 3).
  Status enterFolder(const char* dir);
  const char* folder() const { return folder_; }
  void draw();  // com o menu por cima, se aberto
  Nav onTap(int16_t x, int16_t y);
  void closeMenu() { menuOpen_ = false; }
  const char* selectedPath() const { return selected_; }

 private:
  uint8_t rowsPerPage() const;
  uint16_t pageCount() const;
  uint8_t depth() const;
  bool goUp();
  void drawMenu();
  Nav menuTap(int16_t x, int16_t y);
  void loadCards();                         // título/autor dos EPUBs da página (book.idx), uma vez por página
  bool drawThumb(store::BookId id, int16_t y);  // miniatura da capa (thumb.565) no lugar do ícone

  UiContext& ctx_;
  library::FolderListing listing_;
  Status lastStatus_ = Status::Ok;
  char folder_[kPathMax];
  char selected_[kPathMax];
  uint16_t page_ = 0;
  bool menuOpen_ = false;  // janela "Menu" (catálogos, receber, configurações, diagnóstico, dormir, desligar)
};

}  // namespace cyd::ui
