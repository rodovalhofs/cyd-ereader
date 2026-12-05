#pragma once
#include <cstdint>
#include "store/BookId.h"
#include "store/FileSystem.h"
#include "text/Encoding.h"

namespace cyd::store {
struct BookMeta {  // meta.txt
  text::Encoding encoding;
  uint8_t paragraphMode;  // flow::ParagraphMode como número
};
struct BookProgress {  // progress.txt
  uint16_t chapter;
  uint32_t offset;
  uint16_t permille;
  uint32_t flowVersion;
  bool problem;
};
// Diretório do livro: /.cyd/books/<hex(BookId)>/ ; carga: NotFound se ausente, Corrupt se ilegível.
Status loadMeta(FileSystem& fs, BookId id, BookMeta& out);
Status saveMeta(FileSystem& fs, BookId id, const BookMeta& meta);
Status loadProgress(FileSystem& fs, BookId id, BookProgress& out);
Status saveProgress(FileSystem& fs, BookId id, const BookProgress& p);  // via writeAtomically
}  // namespace cyd::store
