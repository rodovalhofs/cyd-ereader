#include "netmode/UrlStack.h"

#include <cstring>

namespace cyd::netmode {

bool UrlStack::push(const char* url, uint8_t page) {
  if (!url) return false;
  const size_t n = std::strlen(url);
  if (n >= net::kMaxUrl) return false;
  if (count_ == kDepth) {  // cheia: a mais antiga sai
    head_ = uint8_t((head_ + 1) % kDepth);
    --count_;
    ++dropped_;
  }
  const uint8_t s = slot(count_);
  std::memcpy(urls_[s], url, n + 1);
  pages_[s] = page;
  ++count_;
  return true;
}

bool UrlStack::pop() {
  if (!count_) return false;
  --count_;
  return true;
}

}  // namespace cyd::netmode
