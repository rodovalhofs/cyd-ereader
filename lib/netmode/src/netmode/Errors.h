#pragma once
// Classificação das falhas do modo rede para a mensagem certa na tela (RF-27). Puro: a tela traduz cada
// ErrorKind num texto pt-BR de src/ui/Strings.h.
#include <cstdint>
#include "net/Fetch.h"
#include "net/Http.h"

namespace cyd::netmode {

enum class ErrorKind : uint8_t {
  None,
  NoWifi,       // Wi-Fi caiu / sem rede
  Dns,          // endereço não encontrado
  Connect,      // servidor recusou / fora do ar
  Tls,          // conexão segura falhou (certificado, relógio)
  Timeout,      // demorou demais
  NotFound,     // 404/410
  Denied,       // 401/403 (catálogo exige conta)
  ClientError,  // outros 4xx
  ServerError,  // 5xx
  BadUrl,       // endereço inválido ou esquema não suportado
  Redirect,     // redirecionamentos demais ou para http
  BadContent,   // não é OPDS/EPUB (HTML de portal cativo, XML quebrado)
  TooLarge,     // livro grande demais
  CardFull,     // cartão cheio (ou falha de escrita)
  Incomplete,   // conexão caiu no meio
  Cancelled,
};

// sinkError: o NetError do sink usado (DownloadSink::error(), opds::FeedSink::error()); wifiUp: o Wi-Fi
// estava conectado no fim.
ErrorKind classify(const net::FetchResult& r, net::NetError sinkError, bool wifiUp);

// Para o console ("erro=dns"...).
const char* errorCode(ErrorKind k);

}  // namespace cyd::netmode
