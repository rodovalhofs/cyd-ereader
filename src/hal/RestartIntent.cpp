#include "hal/RestartIntent.h"

#include <esp_attr.h>
#include <esp_system.h>
#include <string.h>

namespace cyd::hal {
namespace {

constexpr uint32_t kMagic = 0x43594431;  // "CYD1"

struct Block {
  uint32_t magic;
  RestartIntent intent;
  uint32_t sum;
};

RTC_NOINIT_ATTR Block s_block;

uint32_t checksum(const RestartIntent& in) {
  // FNV-1a sobre os bytes da intenção (detecta lixo da RTC depois de um corte curto de energia).
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&in);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < sizeof in; ++i) h = (h ^ p[i]) * 16777619u;
  return h;
}

}  // namespace

void saveRestartIntent(const RestartIntent& in) {
  memset(&s_block, 0, sizeof s_block);
  s_block.intent = in;
  s_block.intent.path[sizeof s_block.intent.path - 1] = '\0';
  s_block.sum = checksum(s_block.intent);
  s_block.magic = kMagic;
}

bool takeRestartIntent(RestartIntent& out) {
  const bool valid = s_block.magic == kMagic && s_block.sum == checksum(s_block.intent) &&
                     esp_reset_reason() == ESP_RST_SW && s_block.intent.kind != IntentKind::None;
  if (valid) {
    out = s_block.intent;
    out.path[sizeof out.path - 1] = '\0';
  }
  memset(&s_block, 0, sizeof s_block);
  return valid;
}

}  // namespace cyd::hal
