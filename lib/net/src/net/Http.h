#pragma once
// HTTP/1.1 do modo rede (ADR-0009), sem depender do HTTPClient do Arduino: monta o GET e interpreta a
// resposta em streaming, alimentada com pedaços de qualquer tamanho (inclusive 1 byte) vindos do
// NetworkClient(Secure). Buffers fixos e pequenos, sem heap por cabeçalho: cabeçalhos que não interessam
// são descartados sem guardar, e o total de cabeçalhos tem teto.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "net/Url.h"

namespace cyd::net {

constexpr size_t kMaxUrl = 384;           // URL guardada (Location, links resolvidos)
constexpr size_t kMaxHeaderBytes = 16384;  // soma dos cabeçalhos de uma resposta
constexpr uint8_t kMaxRedirects = 5;

// Motivo de uma falha de rede/HTTP, para a mensagem certa na tela (RF-27).
enum class NetError : uint8_t {
  None,
  BadUrl,               // URL malformada
  UnsupportedScheme,    // nem http nem https
  InsecureRedirect,     // https -> http (RNF-16)
  TooManyRedirects,
  MissingLocation,      // 3xx sem Location (ou longa demais)
  Protocol,             // resposta que não é HTTP/1.x válido, chunked quebrado...
  HeadersTooLarge,
  UnsupportedEncoding,  // Content-Encoding/Transfer-Encoding que não pedimos
  HttpStatus,           // status inesperado (ver HttpHead::status)
  TooLarge,             // passa do limite de tamanho
  NoSpace,              // tamanho anunciado não cabe no espaço livre
  WriteFailed,          // erro de escrita no cartão
  Incomplete,           // conexão fechou antes do fim
  Cancelled,
  Exists,               // destino já existe
  UnexpectedContent,    // não é o que se esperava (HTML no lugar do EPUB, feed que não é OPDS)
};

enum class HttpClass : uint8_t { Informational, Ok, Redirect, AuthRequired, NotFound, ClientError, ServerError, Invalid };
HttpClass classifyStatus(uint16_t status);
bool isRedirectStatus(uint16_t status);  // 301, 302, 303, 307, 308

struct HttpHead {
  uint16_t status = 0;
  bool hasContentLength = false;
  uint32_t contentLength = 0;
  bool chunked = false;
  bool unsupportedEncoding = false;  // Content-Encoding != identity, ou Transfer-Encoding != chunked
  bool locationTooLong = false;
  char location[kMaxUrl] = {0};
  char contentType[48] = {0};  // tipo de mídia em minúsculas, sem parâmetros ("application/atom+xml")
  char charset[24] = {0};      // parâmetro charset em minúsculas ("utf-8"), "" se ausente
};

// Destino do corpo já decodificado (sem o chunked).
class HttpBodySink {
 public:
  virtual ~HttpBodySink() = default;
  // Chamado uma vez, ao fim dos cabeçalhos (depois de pular respostas 1xx). Ok = receber o corpo;
  // End = parar aqui (redirecionamento, erro HTTP); outro Status aborta e é devolvido pelo feed.
  virtual Status onHead(const HttpHead& head) {
    (void)head;
    return Status::Ok;
  }
  // Ok = continuar; outro Status aborta e é devolvido pelo feed.
  virtual Status onBody(const uint8_t* data, size_t n) = 0;
};

class HttpResponseParser {
 public:
  HttpResponseParser() { reset(); }
  void reset();

  // Ok = quer mais bytes; End = mensagem completa (ou o sink parou em onHead); Corrupt = protocolo
  // inválido; Unsupported = codificação não suportada; outro = o que o sink devolveu. Depois de um
  // resultado diferente de Ok, as próximas chamadas devolvem o mesmo resultado (sem reprocessar).
  Status feed(const uint8_t* data, size_t n, HttpBodySink& sink);
  // A conexão fechou. End se a mensagem terminou (ou se o corpo ia até o fechamento); Truncated se não.
  Status finish(HttpBodySink& sink);

  const HttpHead& head() const { return head_; }
  bool headComplete() const { return headDone_; }
  uint32_t bodyBytes() const { return bodyBytes_; }
  NetError error() const { return error_; }

 private:
  enum class St : uint8_t {
    StatusLine, StatusRest, HeaderName, HeaderValue, HeaderSkip, Body, ChunkSize, ChunkExt,
    ChunkData, ChunkDataCr, ChunkDataLf, Trailer, Done, Failed
  };
  enum class Body : uint8_t { None, Length, Chunked, UntilClose };
  enum class Hdr : uint8_t { Other, ContentLength, TransferEncoding, Location, ContentType, ContentEncoding };

  Status fail(Status st, NetError e);
  Status endOfHeaders(HttpBodySink& sink);
  void endOfHeaderLine();
  bool beginLine();  // conta o teto de cabeçalhos

  HttpHead head_;
  St st_ = St::StatusLine;
  Body body_ = Body::None;
  Hdr hdr_ = Hdr::Other;
  Status result_ = Status::Ok;
  NetError error_ = NetError::None;
  bool headDone_ = false;
  bool lineEmpty_ = true;
  bool chunkDigits_ = false;
  uint32_t headerBytes_ = 0;
  uint32_t remaining_ = 0;
  uint32_t bodyBytes_ = 0;
  uint8_t nameLen_ = 0;
  uint16_t valLen_ = 0;
  char name_[24] = {0};
  char val_[64] = {0};
};

// Segue redirecionamentos com teto de saltos. next() devolve None e a nova URL em `out` quando `head` é
// um 301/302/303/307/308 válido; HttpStatus quando não é redirecionamento (siga com a resposta);
// MissingLocation, BadUrl, UnsupportedScheme, InsecureRedirect (https -> http) ou TooManyRedirects.
// `out` pode ser o mesmo buffer de `currentUrl` (usa ~384 B de pilha).
class Redirects {
 public:
  explicit Redirects(uint8_t maxHops = kMaxRedirects) : max_(maxHops) {}
  NetError next(const char* currentUrl, const HttpHead& head, char* out, size_t cap);
  uint8_t hops() const { return hops_; }

 private:
  uint8_t max_;
  uint8_t hops_ = 0;
};

// Página do projeto no User-Agent. Os termos do Gutenberg pedem "a proper user-agent" a apps OPDS; o acesso
// do aparelho é interativo, de baixo volume e iniciado pelo usuário. Nunca pôr e-mail pessoal aqui.
constexpr const char* kProjectUrl = "https://github.com/rodovalhofs/cyd-ereader";

// "cyd-ereader/<versão> (+<kProjectUrl>)". Truncated se não couber (out = "").
Status formatUserAgent(const char* version, char* out, size_t cap);

// Monta "GET <caminho> HTTP/1.1" com Host, User-Agent (formatUserAgent(version)), Accept,
// Accept-Encoding: identity e Connection: close. len = bytes escritos (sem NUL). Truncated se não couber.
Status buildGetRequest(const Url& url, const char* version, const char* accept, char* out, size_t cap, size_t& len);

}  // namespace cyd::net
