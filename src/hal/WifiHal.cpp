#include "hal/WifiHal.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <string.h>
#include <time.h>

#include "core/WallClock.h"
#include "recv/Routes.h"

namespace cyd::hal {
namespace {

constexpr const char* kNvsNs = "cydwifi";
constexpr const char* kNvsKey = "redes";

// Motivo da última desconexão (evento do Wi-Fi, outra tarefa): lido no poll().
volatile uint8_t s_reason = 0;
volatile bool s_disconnected = false;
bool s_handler = false;
volatile bool s_ntpSynced = false;  // escrito pela tarefa do lwIP (callback do SNTP)

void onTimeSync(struct timeval*) { s_ntpSynced = true; }

void onWifiEvent(arduino_event_id_t ev, arduino_event_info_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    const uint8_t r = info.wifi_sta_disconnected.reason;
    if (r == WIFI_REASON_ASSOC_LEAVE) return;  // o nosso próprio disconnect() antes de conectar
    s_reason = r;
    s_disconnected = true;
  }
}

netmode::ConnectFail mapReason(uint8_t r) {
  switch (r) {
    case WIFI_REASON_NO_AP_FOUND:
#ifdef WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
#endif
      return netmode::ConnectFail::NotFound;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_802_1X_AUTH_FAILED:
      return netmode::ConnectFail::WrongPassword;
    default:
      return netmode::ConnectFail::Other;
  }
}

}  // namespace

bool WifiHal::start() {
  if (on_) return true;
  if (!s_handler) {
    WiFi.onEvent(onWifiEvent);
    s_handler = true;
  }
  WiFi.persistent(false);  // credenciais só no nosso namespace (o core gravaria SSID/senha na NVS dele)
  WiFi.setAutoReconnect(false);
  WiFi.setHostname(recv::kMdnsHost);
  if (!WiFi.mode(WIFI_STA)) {
    log_e("wifi: nao iniciou");
    return false;
  }
  WiFi.setSleep(false);  // modo rede: latência e vazão (o rádio desliga ao sair, com o reinício)
  on_ = true;
  link_ = WifiLink::Idle;
  return true;
}

void WifiHal::stop() {
  if (!on_) return;
  if (mdns_) MDNS.end();
  mdns_ = false;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  on_ = false;
  link_ = WifiLink::Off;
}

bool WifiHal::startScan() {
  if (!on_) return false;
  if (link_ == WifiLink::Connecting) WiFi.disconnect(false);
  WiFi.scanDelete();
  return WiFi.scanNetworks(true, false) == WIFI_SCAN_RUNNING;
}

int WifiHal::scanResult(netmode::ScanItem* out, uint8_t max) {
  const int16_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return -1;
  if (n < 0) return -2;
  uint8_t k = 0;
  for (int16_t i = 0; i < n && k < max; ++i) {
    netmode::ScanItem& it = out[k];
    const String s = WiFi.SSID(i);
    if (s.length() == 0 || s.length() > netmode::kMaxSsid) continue;
    strlcpy(it.ssid, s.c_str(), sizeof it.ssid);
    const int32_t r = WiFi.RSSI(i);
    it.rssi = int8_t(r < -127 ? -127 : (r > 0 ? 0 : r));
    it.secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    ++k;
  }
  WiFi.scanDelete();
  return k;
}

void WifiHal::connect(const char* ssid, const char* pass) {
  if (!on_) return;
  strlcpy(ssid_, ssid, sizeof ssid_);
  s_disconnected = false;
  s_reason = 0;
  fail_ = netmode::ConnectFail::None;
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) esp_wifi_scan_stop();  // conectar no meio de uma busca falha
  WiFi.scanDelete();
  WiFi.disconnect(false);
  WiFi.begin(ssid, pass && *pass ? pass : nullptr);
  connectMs_ = millis();
  link_ = WifiLink::Connecting;
  log_i("wifi: conectando a \"%s\"", ssid);  // nunca a senha
}

WifiLink WifiHal::poll() {
  if (!on_) return WifiLink::Off;
  const bool up = WiFi.status() == WL_CONNECTED;
  switch (link_) {
    case WifiLink::Connecting:
      if (up) {
        link_ = WifiLink::Connected;
        log_i("wifi: conectado ip=%s rssi=%d", WiFi.localIP().toString().c_str(), int(WiFi.RSSI()));
      } else if (s_disconnected && s_reason != 0 && millis() - connectMs_ > 500) {
        // Sem reconexão automática: o 1º "desconectado" depois do begin() é o fim da tentativa.
        fail_ = mapReason(s_reason);
        log_w("wifi: falhou motivo=%u", unsigned(s_reason));
        WiFi.disconnect(false);
        link_ = WifiLink::Failed;
      } else if (millis() - connectMs_ > kConnectTimeoutMs) {
        fail_ = netmode::ConnectFail::Timeout;
        WiFi.disconnect(false);
        link_ = WifiLink::Failed;
      }
      break;
    case WifiLink::Connected:
      if (!up) {
        log_w("wifi: conexao caiu motivo=%u", unsigned(s_reason));
        link_ = WifiLink::Failed;
        fail_ = netmode::ConnectFail::Other;
      }
      break;
    default:
      break;
  }
  return link_;
}

bool WifiHal::connected() const { return on_ && WiFi.status() == WL_CONNECTED; }

void WifiHal::ipString(char* out, size_t cap) const {
  if (!connected()) {
    strlcpy(out, "", cap);
    return;
  }
  strlcpy(out, WiFi.localIP().toString().c_str(), cap);
}

int8_t WifiHal::rssi() const { return connected() ? int8_t(WiFi.RSSI()) : 0; }

bool WifiHal::loadSaved(netmode::Credentials& out) {
  out.clear();
  Preferences p;
  if (!p.begin(kNvsNs, true)) return false;  // namespace ainda não existe: nenhuma rede salva
  uint8_t blob[netmode::kBlobMax];
  const size_t n = p.getBytesLength(kNvsKey);
  bool ok = false;
  if (n > 0 && n <= sizeof blob && p.getBytes(kNvsKey, blob, n) == n) ok = out.decode(blob, n);
  p.end();
  volatile uint8_t* v = blob;  // um memset antes do fim do escopo pode ser eliminado pelo compilador
  for (size_t i = 0; i < sizeof blob; ++i) v[i] = 0;
  return ok;
}

bool WifiHal::storeSaved(const netmode::Credentials& in) {
  uint8_t blob[netmode::kBlobMax];
  const size_t n = in.encode(blob, sizeof blob);
  Preferences p;
  bool ok = false;
  if (n > 0 && p.begin(kNvsNs, false)) {
    ok = in.count() == 0 ? (p.remove(kNvsKey) || true) : p.putBytes(kNvsKey, blob, n) == n;
    p.end();
  }
  volatile uint8_t* v = blob;
  for (size_t i = 0; i < sizeof blob; ++i) v[i] = 0;
  return ok;
}

bool WifiHal::startMdns() {
  if (mdns_) return true;
  if (!MDNS.begin(recv::kMdnsHost)) {
    log_w("mdns: nao iniciou");
    return false;
  }
  MDNS.addService("http", "tcp", 80);
  mdns_ = true;
  return true;
}

void WifiHal::startClock(const char* server) {
  // O fuso é sempre o de Brasília (core::kTimezone, o mesmo do applyTimezone do boot): o NTP só acerta o
  // relógio em UTC. configTzTime regrava o TZ com o mesmo valor; nunca fica em UTC.
  sntp_set_time_sync_notification_cb(&onTimeSync);  // o configTzTime não troca este callback
  configTzTime(core::kTimezone, server && *server ? server : "pool.ntp.org");
}

bool WifiHal::clockSynced() { return s_ntpSynced; }

}  // namespace cyd::hal
