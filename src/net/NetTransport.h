// net::Transport do firmware (fase 3, ADR-0009 §4): TCP (NetworkClient) ou TLS (NetworkClientSecure com o
// pacote de CAs embutido; nunca sem verificação). Resolve o nome antes (erro de DNS separado do de conexão) e
// separa a falha de TCP da do handshake. Mede o heap antes e durante o handshake (o pico do TLS, ~40-50 KB).
// A conexão bloqueia sem consultar o toque: prazo curto (kConnectMs) para o TCP e para o handshake; o
// Cancelar é atendido entre o DNS e a conexão e logo depois dela (net::fetch). Um toque curto no meio do
// bloqueio não se perde: a vigia do NetMode (timer) o guarda até esses pontos.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "net/Fetch.h"

class NetworkClient;
class NetworkClientSecure;

namespace cyd::net {

struct TlsHeap {
  uint32_t freeBefore = 0;  // livre antes do handshake
  uint32_t bigBefore = 0;   // maior bloco antes
  uint32_t minDuring = 0;   // mínimo da conexão inteira, do connect ao close (0 = não medido)
  uint32_t minGlobal = 0;   // mínimo desde o boot
  int32_t tlsError = 0;     // código do mbedTLS na falha (0 = nenhum)
};

class NetTransport : public Transport {
 public:
  static constexpr uint32_t kConnectMs = 8000;   // TCP e handshake TLS (cada um)
  static constexpr uint32_t kTimeoutMs = 15000;  // leitura/escrita sem progresso

  NetTransport();
  ~NetTransport() override;

  TransportError connect(const char* host, uint16_t port, bool tls) override;
  bool write(const uint8_t* data, size_t n) override;
  int32_t read(uint8_t* buf, size_t cap) override;
  TransportError lastError() const override { return err_; }
  void close() override;

  // Consultado enquanto espera dados e entre o DNS e a conexão: true = desistir (devolve erro; o chamador sabe
  // que cancelou).
  void setAbort(bool (*fn)(void*), void* ctx) {
    abort_ = fn;
    abortCtx_ = ctx;
  }
  const TlsHeap& heap() const { return heap_; }

 private:
  NetworkClient* active();
  void stopMonitor();  // fecha a medição do mínimo de heap (minDuring)
  bool certDatesOk(const char* host);  // datas do certificado do servidor, só com a hora do NTP

  NetworkClient* tcp_ = nullptr;
  NetworkClientSecure* tls_ = nullptr;
  bool useTls_ = false;
  TransportError err_ = TransportError::None;
  bool (*abort_)(void*) = nullptr;
  void* abortCtx_ = nullptr;
  TlsHeap heap_;
  bool monitor_ = false;
};

}  // namespace cyd::net
