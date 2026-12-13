#include "hal/NvsStore.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>

namespace cyd::hal {
namespace {
Preferences g_prefs;
constexpr const char* kNs = "cyd";
constexpr const char* kKeyCal = "tcal";
constexpr const char* kKeyGuard = "guard";
constexpr const char* kKeyPanel = "panel";
// Na NVS, não na RTC: um endereço da RTC é escolhido pelo linker de cada app e já divergiu entre eles (#45).
constexpr const char* kKeyIntent = "intent";
}  // namespace

bool NvsStore::begin() {
  ok_ = g_prefs.begin(kNs, false);
  if (!ok_) log_e("NVS: falha ao abrir o namespace");
  return ok_;
}

bool NvsStore::loadTouchCal(uint16_t out[kTouchCalWords]) {
  if (!ok_ || !g_prefs.isKey(kKeyCal)) return false;
  if (g_prefs.getBytesLength(kKeyCal) != kTouchCalWords * sizeof(uint16_t)) return false;
  return g_prefs.getBytes(kKeyCal, out, kTouchCalWords * sizeof(uint16_t)) == kTouchCalWords * sizeof(uint16_t);
}

bool NvsStore::saveTouchCal(const uint16_t cal[kTouchCalWords]) {
  if (!ok_) return false;
  return g_prefs.putBytes(kKeyCal, cal, kTouchCalWords * sizeof(uint16_t)) == kTouchCalWords * sizeof(uint16_t);
}

void NvsStore::clearTouchCal() {
  if (ok_ && g_prefs.isKey(kKeyCal)) g_prefs.remove(kKeyCal);
}

bool NvsStore::bootGuard(uint64_t& bookId) {
  if (!ok_ || !g_prefs.isKey(kKeyGuard)) return false;
  bookId = g_prefs.getULong64(kKeyGuard, 0);
  return true;
}

void NvsStore::setBootGuard(uint64_t bookId) {
  if (ok_) g_prefs.putULong64(kKeyGuard, bookId);
}

void NvsStore::clearBootGuard() {
  if (ok_ && g_prefs.isKey(kKeyGuard)) g_prefs.remove(kKeyGuard);
}

uint8_t NvsStore::panelForce() { return ok_ ? g_prefs.getUChar(kKeyPanel, 0) : 0; }

void NvsStore::setPanelForce(uint8_t v) {
  if (ok_) g_prefs.putUChar(kKeyPanel, v);
}

bool NvsStore::saveIntent(const handoff::RestartIntent& in) {
  uint8_t buf[handoff::kWireSize];
  handoff::encode(in, buf);
  const uint32_t t0 = micros();
  const bool ok = ok_ && g_prefs.putBytes(kKeyIntent, buf, sizeof buf) == sizeof buf;
  char what[224];
  handoff::describe(in, what, sizeof what);
  Serial.printf("INTENCAO gravada=%d us=%lu tela=%s %s\n", int(ok), (unsigned long)(micros() - t0),
                handoff::name(in.netTarget), what);
  return ok;
}

handoff::Verdict NvsStore::takeIntent(handoff::RestartIntent& out) {
  uint8_t buf[handoff::kWireSize] = {};
  const size_t n = ok_ && g_prefs.isKey(kKeyIntent) ? g_prefs.getBytesLength(kKeyIntent) : 0;
  if (n == sizeof buf && g_prefs.getBytes(kKeyIntent, buf, sizeof buf) != sizeof buf) memset(buf, 0, sizeof buf);
  if (n) g_prefs.remove(kKeyIntent);
  return handoff::decode(buf, n, esp_reset_reason() == ESP_RST_SW, out);
}

}  // namespace cyd::hal
