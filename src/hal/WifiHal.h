// Wi-Fi do modo rede (fase 3, ADR-0009 §9): estação, busca assíncrona, conexão com motivo da falha, redes
// salvas na NVS (namespace próprio, nunca no cartão nem no log), mDNS e relógio por NTP. Fora do modo rede o
// rádio fica desligado (nada aqui é chamado antes de start()).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "netmode/Credentials.h"
#include "netmode/Session.h"

namespace cyd::hal {

enum class WifiLink : uint8_t { Off, Idle, Connecting, Connected, Failed };

class WifiHal {
 public:
  static constexpr uint32_t kConnectTimeoutMs = 20000;

  bool start();  // modo estação, sem gravar nada na NVS do Wi-Fi do core (persistent false), sem economia
  void stop();   // desconecta e desliga o rádio
  bool on() const { return on_; }

  bool startScan();  // assíncrona
  // -1 = ainda buscando; -2 = falhou; >= 0 = itens copiados (sem arrumar: netmode::tidyScan).
  int scanResult(netmode::ScanItem* out, uint8_t max);

  void connect(const char* ssid, const char* pass);
  WifiLink poll();  // estado atual (e o timeout da conexão)
  netmode::ConnectFail failReason() const { return fail_; }
  bool connected() const;
  void ipString(char* out, size_t cap) const;
  int8_t rssi() const;
  const char* ssid() const { return ssid_; }

  // Redes salvas (blob netmode::Credentials na NVS "cydwifi"). load: false se não houver/for inválido.
  static bool loadSaved(netmode::Credentials& out);
  static bool storeSaved(const netmode::Credentials& in);

  bool startMdns();  // http://cyd-ereader.local/ (serviço _http._tcp na porta 80)
  // NTP em segundo plano, fuso de Brasília (core::kTimezone). A hora se lê por hal::wallclock (WallClock.h).
  void startClock(const char* server);
  // A hora do sistema veio do NTP nesta sessão (não do comando "hora" nem do boot): só então o transporte
  // confere a validade (datas) do certificado do servidor.
  static bool clockSynced();

 private:
  bool on_ = false;
  bool mdns_ = false;
  WifiLink link_ = WifiLink::Off;
  netmode::ConnectFail fail_ = netmode::ConnectFail::None;
  uint32_t connectMs_ = 0;
  char ssid_[netmode::kMaxSsid + 1] = {0};
};

}  // namespace cyd::hal
