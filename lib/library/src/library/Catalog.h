// Catálogo da biblioteca (fase 5, issue #21): /.cyd/library.txt guarda o que a biblioteca precisa para ordenar
// sem abrir os livros de novo — o carimbo da última leitura (contador monotônico: ainda não há relógio
// confiável), o título e o autor (EPUB, dos metadados; TXT fica sem). Uma linha por livro já aberto, do lido há
// mais tempo ao mais recente:
//   versao=1
//   <carimbo>\t<caminho>\t<titulo>\t<autor>[\t<marcas>]
// <marcas> (issue #25, opcional): letras; "L" = lido até o fim. Linha sem o campo = sem marcas, como na 0.6.0
// (o cabeçalho continua versao=1). A 0.6.0 corta o que vem depois do autor: lê o arquivo novo, e só perde as
// marcas quando ela mesma regrava o catálogo.
// Limite: kCatalogMax livros (ao passar, os lidos há mais tempo saem). Gravado inteiro num .tmp e trocado
// (commitTemp, sem .bak): é derivado — perder o arquivo só esquece a ordem "Recentes" e os títulos dos EPUBs
// ainda não reabertos. Leitura em streaming (buffer de linha na pilha): nada do catálogo fica na RAM.
//
// Ordenação (sortListing): reordena uma pasta já listada (FolderListing, até LibraryScreen::kMaxEntries itens)
// usando o catálogo. As chaves (carimbo + título/autor truncados) ficam num rascunho do chamador, só durante a
// ordenação; o que não couber no rascunho usa o nome do arquivo.
#pragma once
#include <cstddef>
#include <cstdint>

#include "core/Status.h"
#include "library/FolderListing.h"
#include "store/FileSystem.h"
#include "store/Settings.h"

namespace cyd::library {

constexpr const char* kCatalogPath = "/.cyd/library.txt";
constexpr size_t kCatalogMax = 256;       // livros lembrados (= itens por pasta da biblioteca)
constexpr size_t kCatalogLineMax = 400;   // linha maior é ignorada (caminho de até 159 B + título + autor)
constexpr size_t kCatalogTitleMax = 96;   // bytes gravados por campo (com o NUL)
constexpr size_t kCatalogAuthorMax = 64;
constexpr size_t kSortTitleMax = 40;      // bytes da chave de ordenação no rascunho (com o NUL)
constexpr size_t kSortAuthorMax = 32;

struct CatalogRecord {
  uint32_t stamp;
  const char* path;    // válidos só durante o callback
  const char* title;   // "" se desconhecido
  const char* author;  // "" se desconhecido
  bool read;           // marca "L": o livro chegou ao fim (issue #25)
};

// Percorre os registros válidos (linhas ruins são puladas). NotFound sem catálogo; IoError se a leitura falhar.
Status forEachCatalog(store::FileSystem& fs, bool (*visit)(const CatalogRecord&, void*), void* ctx);

// Registra que o livro em `path` foi aberto agora: carimbo = maior + 1, título/autor atualizados (nullptr ou ""
// = desconhecido). Não grava nada se ele já é o mais recente com os mesmos dados. stampOut (opcional): carimbo.
Status touchCatalog(store::FileSystem& fs, const char* path, const char* title, const char* author,
                    uint32_t* stampOut = nullptr);

// Como touchCatalog e marca o livro como lido (chegou à última página). A marca não sai mais: reabrir o livro ou
// recomeçar mantém "lido". Não grava nada se ele já é o mais recente, lido, com os mesmos dados.
Status markCatalogRead(store::FileSystem& fs, const char* path, const char* title, const char* author,
                       uint32_t* stampOut = nullptr);

// Rascunho para ordenar n itens: o mínimo (chaves, ~14 B por item no ESP32) e o que cabe todos os textos.
size_t sortScratchMin(size_t n);
size_t sortScratchFull(size_t n);

struct SortResult {
  uint16_t matched = 0;   // itens da pasta encontrados no catálogo
  bool shortScratch = false;  // faltou rascunho para algum título/autor (usou o nome do arquivo)
};

// Reordena a pasta `folder` já carregada em `listing`. Coleções sempre primeiro, por nome. Livros:
//   Title  — título do catálogo (EPUB) ou o nome sem a extensão; empate pelo nome do arquivo;
//   Recent — carimbo decrescente; nunca abertos no fim, por título;
//   Author — autor e título; sem autor no fim, por título.
// Comparações pela colação pt-BR (text::compareTitles). Livros lidos no catálogo ganham Entry::read.
// scratch < sortScratchMin(count): nada muda (NoMemory).
// lastPath (opcional, ex.: o last.txt): o título do catálogo desse caminho vai para lastTitle ("" se não houver).
Status sortListing(store::FileSystem& fs, const char* folder, FolderListing& listing, store::LibrarySort order,
                   void* scratch, size_t scratchBytes, SortResult* result = nullptr, const char* lastPath = nullptr,
                   char* lastTitle = nullptr, size_t lastTitleCap = 0);

// Nome do arquivo sem .txt/.epub/.cydq (sem diferenciar caixa) em out.
void stripBookExtension(const char* name, char* out, size_t cap);

}  // namespace cyd::library
