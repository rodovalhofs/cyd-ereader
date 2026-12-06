#pragma once
// Pilha de navegação nos catálogos (fase 3): o "Voltar" do feed volta à página anterior, na mesma página
// local da lista. Profundidade fixa: cheia, a mais antiga sai (voltar além dela leva à lista de catálogos).
// ~3 KB; o firmware aloca no modo rede (nunca na leitura).
#include <cstddef>
#include <cstdint>
#include "net/Http.h"

namespace cyd::netmode {

class UrlStack {
 public:
  static constexpr uint8_t kDepth = 8;

  void clear() { count_ = 0; }
  // false se a URL não couber (nada muda).
  bool push(const char* url, uint8_t page = 0);
  bool pop();  // descarta o topo; false se vazia
  const char* top() const { return count_ ? urls_[slot(count_ - 1)] : ""; }
  uint8_t topPage() const { return count_ ? pages_[slot(count_ - 1)] : 0; }
  void setTopPage(uint8_t p) {
    if (count_) pages_[slot(count_ - 1)] = p;
  }
  uint8_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  uint32_t dropped() const { return dropped_; }

 private:
  uint8_t slot(uint8_t i) const { return uint8_t((head_ + i) % kDepth); }
  char urls_[kDepth][net::kMaxUrl];
  uint8_t pages_[kDepth] = {0};
  uint8_t head_ = 0;   // posição da mais antiga
  uint8_t count_ = 0;
  uint32_t dropped_ = 0;
};

}  // namespace cyd::netmode
