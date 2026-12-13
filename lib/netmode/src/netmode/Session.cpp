#include "netmode/Session.h"

#include <cstring>

namespace cyd::netmode {
namespace {
void wipe(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}
void copy(char* dst, size_t cap, const char* src) {
  size_t n = src ? std::strlen(src) : 0;
  if (n >= cap) n = cap - 1;
  if (n) std::memcpy(dst, src, n);
  dst[n] = '\0';
}
}  // namespace

uint8_t signalBars(int8_t rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -65) return 3;
  if (rssi >= -75) return 2;
  if (rssi >= -85) return 1;
  return 0;
}

uint8_t tidyScan(ScanItem* items, uint8_t n) {
  // Ordenação por inserção (n <= kMaxScan), estável.
  for (uint8_t i = 1; i < n; ++i) {
    ScanItem t = items[i];
    int j = i - 1;
    while (j >= 0 && items[j].rssi < t.rssi) {
      items[j + 1] = items[j];
      --j;
    }
    items[j + 1] = t;
  }
  uint8_t w = 0;
  for (uint8_t i = 0; i < n; ++i) {
    if (!items[i].ssid[0]) continue;
    bool dup = false;
    for (uint8_t k = 0; k < w && !dup; ++k) dup = std::strcmp(items[k].ssid, items[i].ssid) == 0;
    if (!dup) items[w++] = items[i];
  }
  return w;
}

void Session::enter(Target t) {
  forgetSecret();
  target_ = t;
  fail_ = ConnectFail::None;
  failedSsid_[0] = '\0';
  manual_ = false;
  rescans_ = 0;
  phase_ = Phase::Scanning;
}

void Session::startConnect(const char* ssid, const char* pass, bool fromUser) {
  copy(ssid_, sizeof ssid_, ssid);
  wipe(pass_, sizeof pass_);
  copy(pass_, sizeof pass_, pass);
  fromUser_ = fromUser;
  phase_ = Phase::Connecting;
}

bool Session::nextCandidate() {
  if (candNext_ >= candCount_) return false;
  const SavedNetwork& c = cand_[candNext_++];
  startConnect(c.ssid, c.pass, false);
  return true;
}

void Session::scanDone(const ScanItem* items, uint8_t n, const Credentials& saved) {
  if (phase_ != Phase::Scanning) return;
  wipe(cand_, sizeof cand_);
  candCount_ = candNext_ = 0;
  if (manual_) {
    manual_ = false;
    phase_ = Phase::Choosing;
    return;
  }
  for (uint8_t i = 0; i < n && candCount_ < kMaxSaved; ++i) {
    const int k = saved.find(items[i].ssid);
    if (k >= 0) cand_[candCount_++] = saved.at(uint8_t(k));
  }
  if (nextCandidate()) return;
  // Salva fora da busca: a 1ª depois de ligar o rádio às vezes não a vê. O App começa outra busca (assíncrona).
  if (saved.count() > 0 && rescans_ < kAutoRescans) {
    ++rescans_;
    return;
  }
  phase_ = Phase::Choosing;
}

void Session::choose(const ScanItem& item, const Credentials& saved) {
  if (phase_ != Phase::Choosing) return;
  wipe(cand_, sizeof cand_);
  candCount_ = candNext_ = 0;
  const int k = saved.find(item.ssid);
  // A senha salva acabou de ser recusada nesta rede (mudou no roteador): pede a nova em vez de repetir a velha.
  const bool rejected = fail_ == ConnectFail::WrongPassword && std::strcmp(failedSsid_, item.ssid) == 0;
  if (k >= 0 && !rejected) {
    startConnect(item.ssid, saved.at(uint8_t(k)).pass, false);
  } else if (!item.secure) {
    startConnect(item.ssid, "", true);
  } else {
    copy(ssid_, sizeof ssid_, item.ssid);
    phase_ = Phase::Password;
  }
}

void Session::join(const char* ssid, const char* pass) {
  wipe(cand_, sizeof cand_);
  candCount_ = candNext_ = 0;
  fail_ = ConnectFail::None;
  startConnect(ssid, pass, true);
}

void Session::password(const char* pass) {
  if (phase_ != Phase::Password) return;
  startConnect(ssid_, pass, true);
}

void Session::cancel() {
  switch (phase_) {
    case Phase::Password:
    case Phase::Connecting:
    case Phase::Scanning:
      forgetSecret();
      phase_ = Phase::Choosing;
      return;
    case Phase::Choosing:
      leave();
      return;
    default:
      return;
  }
}

void Session::connected() {
  if (phase_ != Phase::Connecting) return;
  fail_ = ConnectFail::None;
  phase_ = Phase::Online;
}

void Session::failed(ConnectFail why) {
  if (phase_ != Phase::Connecting) return;
  fail_ = why;
  copy(failedSsid_, sizeof failedSsid_, ssid_);
  forgetSecret();
  if (!fromUser_ && nextCandidate()) return;
  phase_ = Phase::Choosing;
}

void Session::lost() {
  if (phase_ != Phase::Online) return;
  manual_ = false;
  rescans_ = 0;
  phase_ = Phase::Scanning;  // busca de novo: a mesma rede (salva) volta pelo scanDone
}

void Session::rescan() {
  if (phase_ != Phase::Choosing) return;
  manual_ = true;
  phase_ = Phase::Scanning;
}

void Session::changeNetwork() {
  if (phase_ != Phase::Online) return;
  manual_ = true;
  phase_ = Phase::Scanning;
  candCount_ = candNext_ = 0;
  fail_ = ConnectFail::None;
}

void Session::leave() {
  forgetSecret();
  wipe(cand_, sizeof cand_);
  candCount_ = candNext_ = 0;
  phase_ = Phase::Leaving;
}

void Session::forgetSecret() { wipe(pass_, sizeof pass_); }

}  // namespace cyd::netmode
