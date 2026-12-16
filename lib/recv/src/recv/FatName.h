#pragma once
// Nomes seguros para o microSD (FAT32) no envio de livros pelo Wi-Fi (fase 3): a MESMA regra do site
// (site/assets/js/lib/fatname.js), replicada aqui porque o servidor do aparelho nunca confia no nome que o
// navegador manda. Diferenças conscientes, documentadas nos testes:
//   - NFC só para as letras latinas com acento combinante (o JS usa normalize("NFC") completo; a página já
//     manda o nome em NFC, isto cobre um cliente que não normalize, como o curl com nomes do macOS);
//   - UTF-8 inválido vira "_" (no JS a string nunca é inválida);
//   - o caminho tem no máximo kMaxUploadPath bytes (154, não 159): sobra lugar para o ".part" no buffer de
//     160 B do store/leitor (como no download do catálogo, catalog::kMaxBookPath).
// Sem heap; os buffers são do chamador.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "store/FileSystem.h"

namespace cyd::recv {

constexpr const char* kBooksRoot = "/books";
constexpr size_t kMaxUploadPath = 154;    // bytes sem NUL; + ".part" + NUL = 160
constexpr size_t kMaxCollectionDepth = 4;  // = LibraryScreen::kMaxDepth
constexpr size_t kMaxSegment = 255;        // bytes de um componente (nome longo do FAT)
constexpr uint8_t kMaxSuffix = 99;         // " (2)" ... " (99)"

// Componente de caminho (nome sem extensão ou coleção): NFC (latinas), controles viram espaço, \ / : * ? " < >
// | viram "_", espaços repetidos (qualquer espaço Unicode do \s do JS) viram um, sem pontos/espaços nas pontas,
// nomes reservados do Windows (CON, PRN, AUX, NUL, COM1-9, LPT1-9, nome inteiro) ganham "_" na frente.
// out precisa de cap >= 1; devolve o tamanho em bytes (0 se nada sobrou ou não coube em cap - 1).
size_t sanitizeSegment(const char* in, size_t inLen, char* out, size_t cap);

// "Livro.Final.TXT" -> base "Livro.Final", ext ".txt" (minúsculas ASCII). Sem ponto (ou ponto no início ou no
// fim): ext vazia. baseLen = bytes da base em `name`.
void splitExtension(const char* name, size_t len, size_t& baseLen, char* ext, size_t extCap);

// .txt, .epub ou .cydq (quadrinho convertido no navegador), sem diferenciar caixa.
bool isBookFile(const char* name, size_t len);

// Nome de arquivo seguro: base saneada (vazia -> "book") + extensão em minúsculas sem caracteres proibidos.
size_t safeFileName(const char* name, size_t len, char* out, size_t cap);

// "Clássicos / Machado\Contos" -> "Clássicos/Machado/Contos" (partes saneadas, vazias ignoradas: ".." some).
// Ok; Unsupported se passar de kMaxCollectionDepth níveis; Truncated se não couber em cap.
Status parseCollection(const char* in, size_t len, char* out, size_t cap, uint8_t* depth = nullptr);

// Caminho final livre no fs: /books[/coleção]/<nome seguro>, encurtando a base (nunca a extensão nem a
// coleção) para caber em maxBytes e acrescentando " (2)".." (99)" se o nome já existir (ou se o .part dele
// existir: outro envio em andamento). `collection` já normalizada por parseCollection ("" = /books).
// Ok; Truncated (nem 1 caractere da base cabe, ou cap pequeno); IoError (sem nome livre).
Status buildUploadPath(store::FileSystem& fs, const char* collection, const char* fileName, char* out, size_t cap,
                       size_t maxBytes = kMaxUploadPath);

}  // namespace cyd::recv
