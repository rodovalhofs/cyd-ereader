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
  uint16_t chapter;      // EPUB: índice no spine; TXT: 0
  uint32_t offset;       // TXT: byte no arquivo; EPUB: byte no arquivo de fluxo do capítulo
  uint16_t permille;     // percentual do livro inteiro (RF-10/RF-18)
  uint32_t flowVersion;  // EPUB: epub::kFlowVersion do fluxo em que o offset vale (outro -> início do capítulo)
  bool problem;
};
// Diretório do livro: /.cyd/books/<hex(BookId)>/ ; carga: NotFound se ausente, Corrupt se ilegível.
Status loadMeta(FileSystem& fs, BookId id, BookMeta& out);
Status saveMeta(FileSystem& fs, BookId id, const BookMeta& meta);
Status loadProgress(FileSystem& fs, BookId id, BookProgress& out);
Status saveProgress(FileSystem& fs, BookId id, const BookProgress& p);  // via writeAtomically

// Caminhos do cache do EPUB (arquitetura §7, ADR-0006 §4) — buffers de kBookPathMax:
//   /.cyd/books/<id>                          bookDirPath
//   /.cyd/books/<id>/book.idx                 bookIndexPath (índice: metadados, spine, sumário)
//   /.cyd/books/<id>/thumb.565                bookThumbPath (miniatura da capa, RGB565)
//   /.cyd/books/<id>/flow/<versão>            flowDirPath
//   /.cyd/books/<id>/flow/<versão>/chNNNN.flw chapterFlowPath (NNNN = índice no spine, 4+ dígitos)
//   /.cyd/books/<id>/flow/<versão>/chNNNN.anc chapterAnchorPath (âncoras do sumário no capítulo)
//   /.cyd/books/<id>/flow/<versão>/chNNNN.img chapterImagesPath (ilustrações do capítulo, issue #45)
//   /.cyd/books/<id>/img/<chave>.bin          bookImagePath (ilustração extraída do ZIP; chave = hash do caminho)
//   /.cyd/books/<id>/cover.jpg                bookCoverPath (capa JPEG baseline, para a página da capa)
constexpr size_t kBookPathMax = 72;
void bookDirPath(BookId id, char out[kBookPathMax]);
void bookIndexPath(BookId id, char out[kBookPathMax]);
void bookThumbPath(BookId id, char out[kBookPathMax]);
void flowDirPath(BookId id, uint32_t flowVersion, char out[kBookPathMax]);
void chapterFlowPath(BookId id, uint32_t flowVersion, uint16_t chapter, char out[kBookPathMax]);
void chapterAnchorPath(BookId id, uint32_t flowVersion, uint16_t chapter, char out[kBookPathMax]);
void chapterImagesPath(BookId id, uint32_t flowVersion, uint16_t chapter, char out[kBookPathMax]);
void bookImageDirPath(BookId id, char out[kBookPathMax]);
void bookImagePath(BookId id, uint32_t key, char out[kBookPathMax]);
void bookCoverPath(BookId id, char out[kBookPathMax]);
// "<path>.tmp" (cap >= strlen(path) + 5).
void tempPathOf(const char* path, char* out, size_t cap);
// Troca o arquivo temporário completo pelo definitivo: apaga `path` se existir e renomeia `tmp` (o FatFs não
// renomeia por cima). IoError se falhar (o tmp é apagado). Para caches derivados (book.idx, fluxos, miniatura):
// não guarda .bak — perder o cache só custa reconvertê-lo.
Status commitTemp(FileSystem& fs, const char* tmp, const char* path);
}  // namespace cyd::store
