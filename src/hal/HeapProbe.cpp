#include "hal/HeapProbe.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

namespace cyd::hal {

HeapSnapshot HeapProbe::now() {
  return HeapSnapshot{ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                      uint32_t(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)), uint32_t(millis())};
}

void HeapProbe::mark(const char* id) {
  const HeapSnapshot s = now();
  Entry* e = nullptr;
  for (uint8_t i = 0; i < count_; ++i) {
    if (strncmp(entries_[i].id, id, sizeof(entries_[i].id)) == 0) {
      e = &entries_[i];
      break;
    }
  }
  if (!e && count_ < kMaxProbes) {
    e = &entries_[count_++];
    strncpy(e->id, id, sizeof(e->id) - 1);
    e->id[sizeof(e->id) - 1] = '\0';
  }
  if (e) e->snap = s;
  Serial.printf("HEAP %s free=%lu min=%lu big=%lu t=%lu\n", id, (unsigned long)s.freeB, (unsigned long)s.minFreeB,
                (unsigned long)s.largestB, (unsigned long)s.atMs);
}

const HeapSnapshot* HeapProbe::get(const char* id) const {
  for (uint8_t i = 0; i < count_; ++i)
    if (strncmp(entries_[i].id, id, sizeof(entries_[i].id)) == 0) return &entries_[i].snap;
  return nullptr;
}

}  // namespace cyd::hal
