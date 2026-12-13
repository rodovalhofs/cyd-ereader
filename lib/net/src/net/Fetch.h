#pragma once
// Uma requisição GET completa do modo rede (fase 3): conecta, manda o pedido (buildGetRequest), alimenta o
// HttpResponseParser com o que chega, segue redirecionamentos (Redirects) e cancela quando o usuário pede.
// O transporte (TCP ou TLS) fica atrás de net::Transport: no firmware é o NetworkClient(Secure) do core
// (src/net/NetTransport), nos testes um falso que corta a conexão onde quiser. Sem heap.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "net/Http.h"

namespace cyd::net {

// Falha abaixo do HTTP (RF-27: mensagens diferentes para Wi-Fi, DNS, TLS...).
enum class TransportError : uint8_t {
  None,
  NoNetwork,  // Wi-Fi desconectado
  Dns,        // nome não resolvido
  Connect,    // TCP recusado/sem rota
  Tls,        // handshake ou certificado
  Timeout,    // sem dados no prazo
  Io,         // erro de socket no meio
};

class Transport {
 public:
  virtual ~Transport() = default;
  // host com NUL. tls = https (certificado conferido com o pacote de CAs; nunca sem verificação).
  virtual TransportError connect(const char* host, uint16_t port, bool tls) = 0;
  virtual bool write(const uint8_t* data, size_t n) = 0;
  // > 0 bytes; 0 = o servidor fechou (fim); < 0 = erro (lastError()).
  virtual int32_t read(uint8_t* buf, size_t cap) = 0;
  virtual TransportError lastError() const = 0;
  virtual void close() = 0;
};

using CancelFn = bool (*)(void* ctx);  // true = cancelar agora

struct FetchOptions {
  const char* version = "0.0.0";  // vai no User-Agent
  const char* accept = "*/*";
  uint8_t maxRedirects = kMaxRedirects;
  // Consultado antes e logo depois de conectar (a conexão bloqueia: DNS, TCP, TLS) e a cada leitura.
  CancelFn cancel = nullptr;
  void* ctx = nullptr;
  // Teto do corpo (feeds, OpenSearch): ao chegar nele para de ler e devolve Ok com o que já veio (o sink decide
  // se basta). 0 = sem teto (o download tem o seu, DownloadOptions::maxBytes).
  uint32_t maxBody = 0;
};

struct FetchResult {
  Status status = Status::Ok;  // Ok = resposta completa aceita pelo sink; senão o que falhou
  NetError net = NetError::None;              // do parser ou dos redirecionamentos (o sink tem o seu)
  TransportError transport = TransportError::None;
  uint16_t httpStatus = 0;                    // da última resposta
  uint32_t bodyBytes = 0;
  uint8_t redirects = 0;
  bool cancelled = false;
};

// url: entrada e saída (fica com a URL final, depois dos redirecionamentos — é contra ela que os hrefs de
// um feed se resolvem). cap >= kMaxUrl. buf: bloco de trabalho (pedido e leituras), >= 1 KB.
FetchResult fetch(Transport& t, char* url, size_t cap, HttpResponseParser& parser, HttpBodySink& sink, uint8_t* buf,
                  size_t bufCap, const FetchOptions& opts);

}  // namespace cyd::net
