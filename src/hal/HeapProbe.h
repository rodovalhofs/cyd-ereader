// Sondas de heap (arquitetura §16.6): "HEAP <id> free=<B> min=<B> big=<B> t=<ms>" no serial + tabela.
#pragma once
#include <stdint.h>

namespace cyd::hal {

struct HeapSnapshot {
  uint32_t freeB, minFreeB, largestB, atMs;
};

class HeapProbe {
 public:
  static constexpr uint8_t kMaxProbes = 14;

  static HeapSnapshot now();
  // Registra (ou atualiza, se o id já existe) e imprime a linha serial.
  void mark(const char* id);
  const HeapSnapshot* get(const char* id) const;
  uint8_t count() const { return count_; }
  const char* idAt(uint8_t i) const { return entries_[i].id; }
  const HeapSnapshot& at(uint8_t i) const { return entries_[i].snap; }

 private:
  struct Entry {
    char id[12];
    HeapSnapshot snap;
  };
  Entry entries_[kMaxProbes] = {};
  uint8_t count_ = 0;
};

}  // namespace cyd::hal
