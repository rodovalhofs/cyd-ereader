#include "hal/AppSlots.h"

#include <Arduino.h>
#include <esp_app_desc.h>
#include <esp_ota_ops.h>
#include <string.h>

#include "fw_version.h"

namespace cyd::hal::apps {
namespace detail {

struct Marker {
  uint32_t magic;
  uint8_t role;
  uint8_t reserved[3];
  char build[40];
};
static_assert(sizeof(Marker) == 48, "marcador do app: 48 B");

}  // namespace detail
namespace {

constexpr uint32_t kMarkerMagic = 0x41445943;  // "CYDA"
constexpr size_t kMarkerOffset = 0x120;        // 24 (esp_image_header_t) + 8 (segmento) + 256 (esp_app_desc_t)

#if defined(CYD_APP_NET)
constexpr Role kRole = Role::Net;
#else
constexpr Role kRole = Role::Reader;
#endif

}  // namespace
}  // namespace cyd::hal::apps

// Fora de namespace e com `used`: o linker não descarta (gc-sections) e o símbolo fica com nome estável.
extern "C" const cyd::hal::apps::detail::Marker cyd_app_marker __attribute__((section(".rodata_custom_desc"), used)) = {
    cyd::hal::apps::kMarkerMagic, uint8_t(cyd::hal::apps::kRole), {0, 0, 0}, CYD_FW_BUILD};

namespace cyd::hal::apps {

Role running() { return kRole; }

const char* name(Role r) {
  switch (r) {
    case Role::Reader: return "leitor";
    case Role::Net: return "rede";
    case Role::None: break;
  }
  return "nenhum";
}

bool parseRole(const char* s, Role& out) {
  if (strcmp(s, "leitor") == 0) {
    out = Role::Reader;
    return true;
  }
  if (strcmp(s, "rede") == 0) {
    out = Role::Net;
    return true;
  }
  return false;
}

const char* runningBuild() { return cyd_app_marker.build; }

const char* runningSlot() {
  const esp_partition_t* p = esp_ota_get_running_partition();
  return p ? p->label : "?";
}

SlotInfo other() {
  SlotInfo s;
  s.part = esp_ota_get_next_update_partition(nullptr);  // com 2 slots: sempre o que não está rodando
  if (!s.part) return s;
  esp_app_desc_t desc;
  if (esp_ota_get_partition_description(s.part, &desc) != ESP_OK) return s;  // vazio ou cabeçalho inválido
  s.hasImage = true;
  detail::Marker m;
  if (esp_partition_read(s.part, kMarkerOffset, &m, sizeof m) != ESP_OK || m.magic != kMarkerMagic) return s;
  if (m.role != uint8_t(Role::Reader) && m.role != uint8_t(Role::Net)) return s;
  s.role = Role(m.role);
  memcpy(s.build, m.build, sizeof s.build);
  s.build[sizeof s.build - 1] = '\0';
  esp_ota_img_states_t st;
  s.bootable = esp_ota_get_state_partition(s.part, &st) != ESP_OK ||
               (st != ESP_OTA_IMG_INVALID && st != ESP_OTA_IMG_ABORTED);
  return s;
}

const char* switchTo(Role want, void (*beforeRestart)(void*), void* ctx) {
  const SlotInfo s = other();
  if (!s.part) return "ausente";
  if (s.role == Role::None) return s.hasImage ? "outro_firmware" : "ausente";
  if (s.role != want) return "outro_firmware";
  // Mesmo um slot ABORTED (boot interrompido, por exemplo por queda de energia) pode voltar: o otadata novo
  // recomeça o ciclo do rollback, e se a imagem travar de novo o bootloader volta a este app.
  const esp_err_t err = esp_ota_set_boot_partition(s.part);  // confere a imagem (SHA-256) antes
  if (err != ESP_OK) {
    log_w("apps: troca para %s recusada (%s)", name(want), esp_err_to_name(err));
    return "invalido";
  }
  if (beforeRestart) beforeRestart(ctx);
  Serial.printf("APP trocando para %s (%s)\n", name(want), s.part->label);
  Serial.flush();
  delay(50);
  esp_restart();
  for (;;) {
  }
}

bool makeOtherBoot(Role want) {
  const SlotInfo s = other();
  if (!s.part || s.role != want) return false;
  return esp_ota_set_boot_partition(s.part) == ESP_OK;
}

}  // namespace cyd::hal::apps
