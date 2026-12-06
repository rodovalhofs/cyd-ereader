#include "netmode/Credentials.h"

#include <cstring>

namespace cyd::netmode {
namespace {
constexpr uint8_t kMagic = 'W';
constexpr uint8_t kVersion = 1;

// Zera de um jeito que o compilador não remove (as senhas não ficam na RAM liberada).
void wipe(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}
}  // namespace

void Credentials::clear() {
  wipe(items_, sizeof items_);
  count_ = 0;
}

int Credentials::find(const char* ssid) const {
  if (!ssid) return -1;
  for (uint8_t i = 0; i < count_; ++i)
    if (std::strcmp(items_[i].ssid, ssid) == 0) return i;
  return -1;
}

bool Credentials::remember(const char* ssid, const char* pass) {
  if (!ssid || !*ssid) return false;
  if (!pass) pass = "";
  const size_t sl = std::strlen(ssid), pl = std::strlen(pass);
  if (sl > kMaxSsid || pl > kMaxPass) return false;
  int i = find(ssid);
  if (i < 0) i = count_ < kMaxSaved ? count_++ : kMaxSaved - 1;  // cheia: a última (mais antiga) sai
  for (int k = i; k > 0; --k) items_[k] = items_[k - 1];
  wipe(&items_[0], sizeof items_[0]);
  std::memcpy(items_[0].ssid, ssid, sl);
  std::memcpy(items_[0].pass, pass, pl);
  return true;
}

bool Credentials::forget(const char* ssid) {
  const int i = find(ssid);
  if (i < 0) return false;
  for (uint8_t k = uint8_t(i); k + 1 < count_; ++k) items_[k] = items_[k + 1];
  --count_;
  wipe(&items_[count_], sizeof items_[count_]);
  return true;
}

size_t Credentials::encode(uint8_t* out, size_t cap) const {
  size_t w = 0;
  auto put = [&](const void* p, size_t n) {
    if (w + n > cap) return false;
    std::memcpy(out + w, p, n);
    w += n;
    return true;
  };
  const uint8_t head[3] = {kMagic, kVersion, count_};
  if (!put(head, 3)) return 0;
  for (uint8_t i = 0; i < count_; ++i) {
    const uint8_t sl = uint8_t(std::strlen(items_[i].ssid)), pl = uint8_t(std::strlen(items_[i].pass));
    if (!put(&sl, 1) || !put(items_[i].ssid, sl) || !put(&pl, 1) || !put(items_[i].pass, pl)) return 0;
  }
  return w;
}

bool Credentials::decode(const uint8_t* in, size_t n) {
  clear();
  if (!in || n < 3 || in[0] != kMagic || in[1] != kVersion || in[2] > kMaxSaved) return false;
  size_t r = 3;
  for (uint8_t i = 0; i < in[2]; ++i) {
    if (r >= n) return clear(), false;
    const uint8_t sl = in[r++];
    if (sl == 0 || sl > kMaxSsid || r + sl >= n) return clear(), false;
    std::memcpy(items_[i].ssid, in + r, sl);
    r += sl;
    const uint8_t pl = in[r++];
    if (pl > kMaxPass || r + pl > n) return clear(), false;
    std::memcpy(items_[i].pass, in + r, pl);
    r += pl;
    if (std::memchr(items_[i].ssid, 0, sl) || std::memchr(items_[i].pass, 0, pl)) return clear(), false;
  }
  if (r != n) return clear(), false;
  count_ = in[2];
  return true;
}

}  // namespace cyd::netmode
