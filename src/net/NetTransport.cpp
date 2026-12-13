#include "net/NetTransport.h"

#include <Arduino.h>
#include <Network.h>
#include <NetworkClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <lwip/sockets.h>
#include <sdkconfig.h>
#include <time.h>

#include "core/WallClock.h"
#include "hal/WifiHal.h"

// O framework recompilado com o custom_sdkconfig do platformio.ini (PR #42) pode ser trocado em silêncio pelo de
// fábrica (pacote reinstalado, sdkconfig.defaults velho na raiz): sem isto o build passaria com a janela de 5,7 KB.
static_assert(CONFIG_LWIP_TCP_WND_DEFAULT == 16384,
              "framework sem a janela TCP de 16 KB: apague sdkconfig.defaults e sdkconfig.cyd2usb* e compile de novo");
static_assert(CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN == 4096,
              "framework sem o buffer de saida TLS de 4 KB: apague sdkconfig.defaults e sdkconfig.cyd2usb* e compile de novo");
// Sem o certificado guardado depois do handshake, getPeerCertificate() volta nulo e a validade não seria conferida.
static_assert(CONFIG_MBEDTLS_SSL_KEEP_PEER_CERTIFICATE, "framework sem MBEDTLS_SSL_KEEP_PEER_CERTIFICATE");

namespace cyd::net {

// O mbedTLS do framework vem sem MBEDTLS_HAVE_TIME_DATE: a cadeia é conferida, as datas não. Sem hora certa
// (antes do NTP) fica assim, como antes; com a hora do NTP, o certificado do servidor fora da validade é
// recusado. Só o do servidor: intermediários com cruzamento vencido (como o DST Root X3) ainda valem.
bool NetTransport::certDatesOk(const char* host) {
  if (!hal::WifiHal::clockSynced()) return true;
  const mbedtls_x509_crt* crt = tls_->getPeerCertificate();
  if (!crt) return false;  // com KEEP_PEER_CERTIFICATE sempre há: nulo é falha, não "sem conferir"
  const auto conv = [](const mbedtls_x509_time& t) {
    return core::CertTime{t.year, t.mon, t.day, t.hour, t.min, t.sec};
  };
  const int64_t now = static_cast<int64_t>(time(nullptr));
  if (core::certValidAt(conv(crt->valid_from), conv(crt->valid_to), now)) return true;
  log_w("tls: certificado fora da validade host=%s agora=%lld", host, static_cast<long long>(now));
  return false;
}

NetTransport::NetTransport() {}

NetTransport::~NetTransport() {
  close();
  delete tls_;
  delete tcp_;
}

NetworkClient* NetTransport::active() {
  return useTls_ ? static_cast<NetworkClient*>(tls_) : tcp_;
}

TransportError NetTransport::connect(const char* host, uint16_t port, bool tls) {
  close();
  err_ = TransportError::None;
  heap_ = TlsHeap{};
  if (WiFi.status() != WL_CONNECTED) return err_ = TransportError::NoNetwork;
  IPAddress ip;
  if (!Network.hostByName(host, ip) || ip == IPAddress(uint32_t(0))) return err_ = TransportError::Dns;
  if (abort_ && abort_(abortCtx_)) return err_ = TransportError::Io;  // Cancelar durante o DNS: nem conecta
  useTls_ = tls;
  heap_.freeBefore = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  heap_.bigBefore = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  // Atenção: minGlobal soma o mínimo histórico de cada região (momentos diferentes) e inclui a retenção proposital
  // do maior bloco na montagem do SD; fica ~2,4 KB na Rede sem o heap ter chegado lá. O número real é minDuring.
  // Lido antes de ligar o monitor: com ele ligado, a mesma função devolve o mínimo local.
  heap_.minGlobal = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
  monitor_ = heap_caps_monitor_local_minimum_free_size_start() == ESP_OK;
  bool ok = false;
  if (tls) {
    if (!tls_) tls_ = new (std::nothrow) NetworkClientSecure();
    if (!tls_) {
      stopMonitor();
      return err_ = TransportError::Io;
    }
    tls_->useBuiltinCACertBundle();
    tls_->setConnectionTimeout(kConnectMs);  // ms (TCP); o handshake tem o seu, em segundos
    tls_->setHandshakeTimeout(kConnectMs / 1000);
    // ip + host: o nome vai no SNI e na conferência do certificado; sem CA explícita vale o pacote embutido.
    ok = tls_->connect(ip, port, host, nullptr, nullptr, nullptr) == 1;
    if (!ok) {
      char msg[96];
      heap_.tlsError = tls_->lastError(msg, sizeof msg);
      // -1: o socket (TCP) falhou antes do TLS; outro negativo: erro do mbedTLS no handshake/certificado.
      err_ = heap_.tlsError == -1 || heap_.tlsError == 0 ? TransportError::Connect : TransportError::Tls;
      log_w("tls: falhou host=%s erro=%ld (%s)", host, long(heap_.tlsError), msg);
    } else if (!certDatesOk(host)) {
      tls_->stop();
      heap_.tlsError = MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
      err_ = TransportError::Tls;
      ok = false;
    }
  } else {
    if (!tcp_) tcp_ = new (std::nothrow) NetworkClient();
    if (!tcp_) {
      stopMonitor();
      return err_ = TransportError::Io;
    }
    ok = tcp_->connect(ip, port, int32_t(kConnectMs)) == 1;
    if (!ok) err_ = TransportError::Connect;
  }
  if (!ok) stopMonitor();  // com a conexão aberta, o monitor segue até o close(): mede a transferência inteira
  if (ok) active()->setNoDelay(true);
  return err_;
}

bool NetTransport::write(const uint8_t* data, size_t n) {
  NetworkClient* c = active();
  if (!c || !c->connected()) {
    err_ = TransportError::Io;
    return false;
  }
  size_t done = 0;
  const uint32_t t0 = millis();
  while (done < n) {
    const size_t w = c->write(data + done, n - done);
    if (w > 0) {
      done += w;
      continue;
    }
    if (!c->connected() || millis() - t0 > kTimeoutMs) {
      err_ = millis() - t0 > kTimeoutMs ? TransportError::Timeout : TransportError::Io;
      return false;
    }
    delay(2);
  }
  return true;
}

int32_t NetTransport::read(uint8_t* buf, size_t cap) {
  NetworkClient* c = active();
  if (!c) {
    err_ = TransportError::Io;
    return -1;
  }
  uint32_t last = millis();
  for (;;) {
    const int avail = c->available();
    if (avail > 0) {
      const int n = c->read(buf, cap < size_t(avail) ? cap : size_t(avail));
      if (n > 0) return n;
    }
    if (!c->connected() && c->available() <= 0) return 0;  // o servidor fechou: fim
    if (WiFi.status() != WL_CONNECTED) {
      err_ = TransportError::NoNetwork;
      return -1;
    }
    if (abort_ && abort_(abortCtx_)) {
      err_ = TransportError::Io;
      return -1;
    }
    if (millis() - last > kTimeoutMs) {
      err_ = TransportError::Timeout;
      return -1;
    }
    // Dorme até chegar algo no socket (ou 50 ms, para conferir o Cancelar e o Wi-Fi), em vez de girar.
    const int fd = c->fd();
    if (fd >= 0) {
      fd_set rd;
      FD_ZERO(&rd);
      FD_SET(fd, &rd);
      timeval tv{0, 50000};
      select(fd + 1, &rd, nullptr, nullptr, &tv);
    } else {
      delay(2);
    }
  }
}

void NetTransport::stopMonitor() {
  if (!monitor_) return;
  heap_.minDuring = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
  heap_caps_monitor_local_minimum_free_size_stop();
  monitor_ = false;
}

void NetTransport::close() {
  if (tls_) tls_->stop();
  if (tcp_) tcp_->stop();
  stopMonitor();
}

}  // namespace cyd::net
