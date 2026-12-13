#pragma once
// Destino de download (RF-25, ADR-0009 §6): grava o corpo HTTP em "<destino>.part" e, no commit, confere o
// tamanho e renomeia para o destino. Falha, cancelamento ou destruição sem commit apagam o parcial.
// Retomada não é suportada. É um HttpBodySink: ligue-o ao HttpResponseParser.
//
// Uso (com redirecionamentos):
//   DownloadSink sink(fs, "/books/Downloads/Dom Casmurro.epub", opts);
//   Redirects redirs;  // url = aquisição escolhida
//   loop: conecta em url, envia buildGetRequest, parser.reset(), feed(...) até != Ok (finish() no EOF);
//         se isRedirectStatus(parser.head().status): redirs.next(url, head, url) e repete; senão sai.
//   se o feed terminou em End: sink.commit(); senão: sink.abort() (ou deixe o destrutor apagar).
#include <cstddef>
#include <cstdint>
#include <memory>
#include "core/Status.h"
#include "net/Http.h"
#include "store/FileSystem.h"

namespace cyd::net {

constexpr size_t kMaxPath = 160;  // buffer de caminho com NUL, igual ao do store/leitor (ADR-0012)

// done/total em bytes (total = 0 se o servidor não informou). Devolve false para cancelar.
using ProgressFn = bool (*)(uint32_t done, uint32_t total, void* ctx);

struct DownloadOptions {
  uint32_t maxBytes = 32u * 1024u * 1024u;  // teto do arquivo
  uint32_t freeBytes = 0;                   // espaço livre no cartão; 0 = desconhecido (não confere)
  uint32_t reserveBytes = 256u * 1024u;     // folga deixada no cartão (a mesma do envio, recv::UploadLimits)
  // EPUB: começa com "PK\3\4"; HTML (portal cativo) é recusado. Sem Content-Length nem chunked (corpo até o
  // fechamento, que uma queda também produz), o fim precisa ser o registro final do ZIP ("PK\5\6").
  bool requireZip = true;
  uint32_t progressStep = 8192;             // chama onProgress a cada N bytes (e no fim)
  ProgressFn onProgress = nullptr;
  void* ctx = nullptr;
};

class DownloadSink : public HttpBodySink {
 public:
  DownloadSink(store::FileSystem& fs, const char* finalPath, const DownloadOptions& opts);
  ~DownloadSink() override;
  DownloadSink(const DownloadSink&) = delete;
  DownloadSink& operator=(const DownloadSink&) = delete;

  // 3xx -> End sem criar nada (o chamador segue o redirecionamento com o mesmo sink).
  // 200 -> confere tamanho/espaço/tipo e abre o .part. Outro status -> Unsupported (error() = HttpStatus).
  Status onHead(const HttpHead& head) override;
  Status onBody(const uint8_t* data, size_t n) override;

  // Depois do End do parser: flush, confere o Content-Length, renomeia .part -> destino.
  // Ok; Truncated (Incomplete); IoError (WriteFailed); Empty se nada foi aberto.
  Status commit();
  void abort();  // apaga o .part (idempotente)

  NetError error() const { return error_; }
  uint32_t written() const { return written_; }
  uint32_t total() const { return total_; }
  bool committed() const { return committed_; }

  // Falhas devolvidas por onHead/onBody: Unsupported (HttpStatus, UnexpectedContent, UnsupportedEncoding),
  // NoMemory (TooLarge, NoSpace), IoError (WriteFailed, Exists, caminho longo), Empty (Cancelled).

 private:
  // shortcut: comentário de ZIP > 42 B não cabe na cauda e o EPUB sem Content-Length é recusado; aumente kTail
  // se aparecer um servidor assim.
  static constexpr size_t kTail = 64;

  Status failWith(Status st, NetError e);
  bool zipEnds() const;
  bool fits(uint32_t bytes) const;

  store::FileSystem& fs_;
  DownloadOptions opts_;
  std::unique_ptr<store::File> file_;
  char final_[kMaxPath] = {0};
  char part_[kMaxPath] = {0};
  bool pathOk_ = false;
  bool opened_ = false;
  bool committed_ = false;
  bool hasLength_ = false;
  bool untilClose_ = false;  // sem Content-Length nem chunked
  NetError error_ = NetError::None;
  uint32_t total_ = 0;
  uint32_t written_ = 0;
  uint32_t nextProgress_ = 0;
  uint8_t magic_[4] = {0};
  uint8_t tail_[kTail] = {0};  // últimos bytes gravados (registro final do ZIP)
};

}  // namespace cyd::net
