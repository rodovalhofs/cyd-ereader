#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "store/FileSystem.h"

namespace cyd::library {
enum class EntryKind : uint8_t { Collection, Book };
enum class BookFormat : uint8_t { Txt, Epub, Comic, Unsupported };  // Comic = .cydq (issue #54)
struct Entry {
  EntryKind kind;
  BookFormat format;
  bool read;         // lido até o fim (catálogo, issue #25): só vale depois de library::sortListing. Fica no
                     // preenchimento depois de format: a struct não cresce (256 entradas estáticas).
  const char* name;  // aponta para a arena
  uint32_t size;
};
BookFormat formatFromName(const char* name);  // sem diferenciar caixa

class FolderListing {
 public:
  // Memória fornecida pelo chamador: arena de nomes (NUL-terminados) e vetor de entradas.
  FolderListing(char* arena, size_t arenaBytes, Entry* entries, size_t maxEntries)
      : arena_(arena), arenaBytes_(arenaBytes), entries_(entries), maxEntries_(maxEntries) {}
  // Ordena: coleções primeiro, depois livros, por compareTitles. Ignora nomes que começam com "." e
  // formatos não suportados (.txt e, desde a 0.4.0, .epub aparecem; .cydq desde a 1.2.0).
  // Status::Truncated se a arena ou as entradas acabarem (o que coube fica disponível).
  Status load(store::FileSystem& fs, const char* folderPath);
  size_t count() const { return count_; }
  const Entry& at(size_t i) const { return entries_[i]; }
  // Reordena: a posição i passa a ter a entrada que estava em order[i] (order é uma permutação de 0..count-1,
  // count <= 32768). Sem memória extra: order é destruído (usado para marcar os ciclos já feitos).
  void permute(uint16_t* order);
  void setRead(size_t i, bool read) { entries_[i].read = read; }

 private:
  char* arena_;
  size_t arenaBytes_;
  Entry* entries_;
  size_t maxEntries_;
  size_t arenaUsed_ = 0;
  size_t count_ = 0;
};
// Fim do livro (issue #25): posição do livro `name` na listagem (-1 se não está) e o livro seguinte a ele na
// ordem atual, pulando coleções (-1 se é o último ou se não está na listagem).
int indexOfBook(const FolderListing& listing, const char* name);
int nextBookIndex(const FolderListing& listing, const char* name);

}  // namespace cyd::library
