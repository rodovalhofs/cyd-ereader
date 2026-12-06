#include "hal/RestartIntent.h"

#include <esp_attr.h>
#include <esp_system.h>
#include <string.h>

namespace cyd::hal {
namespace {

constexpr uint32_t kMagic = 0x43594432;  // "CYD2" (0.7.0: netTarget)

struct Block {
  uint32_t magic;
  RestartIntent intent;
  uint32_t sum;
};

// Bytes crus (não um Block): RestartIntent tem inicializadores de membro, e um objeto com construtor numa
// seção NOINIT arriscaria ser "inicializado" no boot, apagando justamente o que precisa sobreviver.
RTC_NOINIT_ATTR uint32_t s_raw[(sizeof(Block) + 3) / 4];

uint32_t checksum(const RestartIntent& in) {
  // FNV-1a sobre os bytes da intenção (detecta lixo da RTC depois de um corte curto de energia).
  const uint8_t* p = reinterpret_cast<const uint8_t*>(&in);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < sizeof in; ++i) h = (h ^ p[i]) * 16777619u;
  return h;
}

}  // namespace

void saveRestartIntent(const RestartIntent& in) {
  Block b;
  memset(&b, 0, sizeof b);
  b.intent = in;
  b.intent.path[sizeof b.intent.path - 1] = '\0';
  b.sum = checksum(b.intent);
  b.magic = kMagic;
  memcpy(s_raw, &b, sizeof b);
}

bool takeRestartIntent(RestartIntent& out) {
  Block b;
  memcpy(&b, s_raw, sizeof b);
  const bool valid = b.magic == kMagic && b.sum == checksum(b.intent) && esp_reset_reason() == ESP_RST_SW &&
                     b.intent.kind != IntentKind::None;
  if (valid) {
    out = b.intent;
    out.path[sizeof out.path - 1] = '\0';
  }
  memset(s_raw, 0, sizeof s_raw);
  return valid;
}

}  // namespace cyd::hal
