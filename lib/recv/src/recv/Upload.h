#pragma once
// Um arquivo recebido pelo servidor de envio (fase 3), gravado em streaming no cartão: nada do arquivo fica
// na RAM além do bloco de trabalho do chamador. Grava em "<destino>.part" e só renomeia no fim, com o tamanho
// conferido; falha, cancelamento ou destruição sem commit apagam o parcial (como net::DownloadSink).
//
// Segurança: o destino é SEMPRE /books[/coleção]/<nome seguro>.<txt|epub|cydq> (recv::FatName): o nome e a coleção
// do cliente passam pela regra do site, ".." e barras somem, a extensão precisa ser de livro, o tamanho tem
// teto e precisa caber no espaço livre (com reserva), e um nome existente nunca é sobrescrito.
#include <cstddef>
#include <cstdint>
#include <memory>
#include "recv/FatName.h"
#include "store/FileSystem.h"

namespace cyd::recv {

enum class UploadError : uint8_t {
  None,
  NoLength,      // sem Content-Length (411)
  Empty,         // arquivo vazio (400)
  BadName,       // nome vazio/inválido (400)
  BadExtension,  // não é .txt/.epub/.cydq (415)
  BadCollection, // coleção funda demais/longa demais (400)
  PathTooLong,   // nem 1 caractere do nome cabe (400)
  NameTaken,     // " (99)" já existe (409)
  TooLarge,      // passa do teto (413)
  NoSpace,       // não cabe no espaço livre (507)
  Mkdir,         // não criou a pasta (500)
  Open,          // não abriu o .part (500)
  Write,         // escrita falhou: cartão cheio ou com defeito (507)
  Incomplete,    // a conexão acabou antes do tamanho anunciado (400)
  Rename,        // não renomeou o .part (500)
  Busy,          // já há um envio em andamento (503)
};

uint16_t httpStatus(UploadError e);
const char* errorCode(UploadError e);  // "sem_espaco"... (JSON da resposta e console)

struct UploadLimits {
  uint32_t maxBytes = 256u * 1024u * 1024u;  // teto por arquivo: um volume de mangá em .cydq passa de 60 MB
  uint64_t freeBytes = 0;                    // espaço livre no cartão; 0 = desconhecido (não confere)
  uint32_t reserveBytes = 256u * 1024u;      // folga deixada no cartão (cache dos livros, progresso)
};

// Apaga os "*.part" que uma queda de energia deixou sob /books (envio ou download do catálogo interrompidos):
// só arquivos terminados em ".part", até kMaxCollectionDepth níveis de coleção, sem entrar em pastas ocultas
// nem passar de kMaxUploadPath (os nossos sempre cabem). Devolve quantos apagou. Rode sem transferência em
// andamento (o .part dela também seria apagado).
uint16_t removeStaleParts(store::FileSystem& fs);

class Upload {
 public:
  // stage/stageCap: bloco de trabalho do chamador (ex.: 4 KB). As escritas no cartão saem em blocos
  // inteiros desse tamanho (alinhados ao setor de 4 KB do FatFs), menos a última. nullptr = repassa direto.
  Upload(store::FileSystem& fs, uint8_t* stage, size_t stageCap);
  ~Upload();
  Upload(const Upload&) = delete;
  Upload& operator=(const Upload&) = delete;

  // collection e fileName já percent-decodificados (UTF-8). Escolhe o nome livre, cria a pasta e o .part.
  UploadError begin(const char* collection, const char* fileName, uint32_t length, const UploadLimits& lim);
  UploadError write(const uint8_t* data, size_t n);  // recusa passar do tamanho anunciado (TooLarge)
  UploadError finish();                              // tudo recebido: grava o resto, confere, renomeia
  void abort();                                      // apaga o .part (idempotente)

  bool active() const { return file_ != nullptr; }
  bool committed() const { return committed_; }
  uint32_t received() const { return received_; }
  uint32_t length() const { return length_; }
  const char* path() const { return final_; }   // destino (/books/...)
  const char* name() const;                     // só o nome do arquivo
  const char* collection() const { return coll_; }  // normalizada ("" = /books)
  UploadError error() const { return error_; }

 private:
  UploadError fail(UploadError e);
  bool flushStage();

  store::FileSystem& fs_;
  uint8_t* stage_;
  size_t stageCap_;
  size_t staged_ = 0;
  std::unique_ptr<store::File> file_;
  char final_[kMaxUploadPath + 1] = {0};
  char part_[kMaxUploadPath + 8] = {0};
  char coll_[kMaxUploadPath + 1] = {0};
  uint32_t length_ = 0;
  uint32_t received_ = 0;
  bool committed_ = false;
  UploadError error_ = UploadError::None;
};

}  // namespace cyd::recv
