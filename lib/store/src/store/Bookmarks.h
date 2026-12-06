// Marcadores do livro (fase 5, issue #21): /.cyd/books/<id>/bookmarks.txt, ao lado do progress.txt, gravado pelo
// protocolo .tmp/.bak (writeAtomically). Uma linha por marcador, em ordem de posição no livro:
//   versao=1
//   <capitulo>\t<offset>\t<versao_fluxo>\t<permille>\t<rotulo>\t<trecho>
// A posição segue a regra do progress.txt: TXT = byte no arquivo (capitulo 0, versao_fluxo 0); EPUB = capítulo
// no spine + byte no fluxo do capítulo, que só vale na mesma versão do conversor (outra versão: começo do
// capítulo). rotulo = capítulo para a lista (entrada do sumário; vazio no TXT); trecho = começo da página.
// Sem RAM fixa: a lista (~3,7 KB) é carregada no heap só enquanto é usada (menu, tela de marcadores, console).
#pragma once
#include <cstddef>
#include <cstdint>

#include "store/BookId.h"
#include "store/FileSystem.h"

namespace cyd::store {

constexpr uint8_t kMaxBookmarks = 40;        // por livro; cheio -> "Marcar" avisa e não grava
constexpr size_t kBookmarkLabelMax = 32;     // bytes UTF-8 com o NUL
constexpr size_t kBookmarkSnippetMax = 48;   // bytes UTF-8 com o NUL

struct Bookmark {
  uint16_t chapter = 0;
  uint16_t permille = 0;      // percentual do livro inteiro quando foi marcado (0..1000)
  uint32_t offset = 0;
  uint32_t flowVersion = 0;   // EPUB: epub::kFlowVersion do fluxo em que offset vale; TXT: 0
  char label[kBookmarkLabelMax] = {0};
  char snippet[kBookmarkSnippetMax] = {0};
};

struct BookmarkList {
  uint8_t count = 0;
  Bookmark items[kMaxBookmarks];

  // Deslocamento a usar no fluxo atual: o gravado, ou 0 (começo do capítulo) se a versão do fluxo mudou.
  static uint32_t effectiveOffset(const Bookmark& b, uint32_t currentFlowVersion) {
    return b.flowVersion == currentFlowVersion ? b.offset : 0;
  }
  // 1º marcador dentro da página [start, end) do capítulo (página sem largura: só offset == start), ou -1.
  int findInPage(uint16_t chapter, uint32_t start, uint32_t end, uint32_t flowVersion) const;
  // Insere na ordem (capítulo, offset). false se a lista está cheia.
  bool add(const Bookmark& b);
  void removeAt(uint8_t i);
  // Remove todos os marcadores da página; devolve quantos saíram.
  uint8_t removeInPage(uint16_t chapter, uint32_t start, uint32_t end, uint32_t flowVersion);
};

// Ausente -> lista vazia e NotFound; ilegível nos dois (X e X.bak) -> lista vazia e Corrupt. Linhas inválidas
// são ignoradas (o resto vale). Usa um buffer temporário no heap (NoMemory se faltar).
Status loadBookmarks(FileSystem& fs, BookId id, BookmarkList& out);
// Lista vazia também é gravada (o arquivo fica com só o cabeçalho).
Status saveBookmarks(FileSystem& fs, BookId id, const BookmarkList& list);

// Copia src em dst (cap bytes com o NUL) trocando TAB/CR/LF por espaço, juntando espaços repetidos, tirando os
// das pontas e sem cortar um code point UTF-8 no meio.
void copyField(char* dst, size_t cap, const char* src);

}  // namespace cyd::store
