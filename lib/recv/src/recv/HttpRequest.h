#pragma once
// Requisição HTTP/1.x do servidor de envio (fase 3): interpreta a linha de pedido e os cabeçalhos em
// streaming, alimentada com pedaços de qualquer tamanho (inclusive 1 byte). Guarda só o que o servidor usa
// (método, alvo, Host, Content-Length, Transfer-Encoding, Expect); o resto é descartado sem guardar. Sem heap.
// O corpo NÃO passa por aqui: feed() diz quantos bytes do pedaço eram cabeçalho; o resto já é corpo.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"

namespace cyd::recv {

constexpr size_t kMaxTarget = 640;       // caminho + query (nome do arquivo percent-encoded: até ~3 x 200 B)
constexpr size_t kMaxRequestHead = 8192;  // soma da linha de pedido e dos cabeçalhos
constexpr size_t kMaxHost = 64;

enum class Method : uint8_t { Other, Get, Head, Put, Post, Options };

struct RequestHead {
  Method method = Method::Other;
  char target[kMaxTarget] = {0};  // como veio ("/api/upload?col=..."), sem decodificar
  char host[kMaxHost] = {0};      // cabeçalho Host (minúsculas), "" se ausente
  bool hasContentLength = false;
  uint32_t contentLength = 0;
  bool chunked = false;           // Transfer-Encoding presente (não suportado no envio)
  bool expectContinue = false;    // Expect: 100-continue (curl -T)
  uint8_t minor = 1;              // HTTP/1.<minor>
};

class RequestParser {
 public:
  RequestParser() { reset(); }
  void reset();

  // Ok = quer mais; End = cabeçalhos completos (consumed = bytes deste pedaço que eram cabeçalho; o resto é
  // corpo); Corrupt = pedido inválido (errorStatus() = 400/414/431/505...). Depois de End ou erro, as
  // chamadas seguintes devolvem o mesmo resultado com consumed = 0.
  Status feed(const uint8_t* data, size_t n, size_t& consumed);
  const RequestHead& head() const { return head_; }
  uint16_t errorStatus() const { return error_; }

 private:
  enum class St : uint8_t { Method, Target, Version, LineEnd, Name, Value, Skip, Done, Failed };
  enum class Hdr : uint8_t { Other, Host, ContentLength, TransferEncoding, Expect };
  Status fail(uint16_t status);
  bool endHeaderLine();

  RequestHead head_;
  St st_ = St::Method;
  Hdr hdr_ = Hdr::Other;
  uint16_t error_ = 0;
  uint32_t total_ = 0;
  uint16_t len_ = 0;
  bool sawCr_ = false;
  bool clSeen_ = false;
  char tok_[16] = {0};   // método / versão
  char name_[24] = {0};
  char val_[96] = {0};
};

}  // namespace cyd::recv
