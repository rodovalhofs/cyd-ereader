// Os dois firmwares da placa (0.7.0, ADR-0009): o Leitor (app0/ota_0, env cyd2usb) e a Rede (app1/ota_1, env
// cyd2usb_net). Só a Rede tem Wi-Fi, TLS e servidor; o Leitor fica com o heap e a flash da 0.6.0. Trocar de app
// = esp_ota_set_boot_partition(outro slot) + esp_restart, com a intenção na RTC (hal/RestartIntent.h).
//
// Cada imagem leva um marcador (papel + versão) na seção .rodata_custom_desc, que o linker do ESP-IDF põe logo
// depois do esp_app_desc_t: offset 0x120 da partição (cabeçalho 24 B + segmento 8 B + app_desc 256 B). Um app
// acha o outro pelo marcador, não pelo nome do slot: recusa trocar para um slot vazio, com outro firmware (a
// 0.6.0 não tem marcador) ou com imagem inválida, em vez de reiniciar em laço.
#pragma once
#include <esp_partition.h>
#include <stddef.h>
#include <stdint.h>

namespace cyd::hal::apps {

enum class Role : uint8_t { None = 0, Reader = 1, Net = 2 };

// Papel desta imagem (CYD_APP_NET no build da Rede).
Role running();
const char* name(Role r);                      // "leitor" | "rede" | "nenhum"
bool parseRole(const char* s, Role& out);      // "leitor" | "rede"
const char* runningBuild();                    // CYD_FW_BUILD do marcador desta imagem
const char* runningSlot();                     // "app0" | "app1"

struct SlotInfo {
  const esp_partition_t* part = nullptr;  // o slot que não está rodando
  bool hasImage = false;                  // há um app com cabeçalho válido (com ou sem marcador)
  Role role = Role::None;                 // None: vazio, outro firmware (sem marcador) ou cabeçalho inválido
  bool bootable = false;                  // estado do OTA não é ABORTED/INVALID (o hash só é conferido na troca)
  char build[40] = {0};
};
SlotInfo other();

// Troca para o outro app, que precisa ter o papel `want`. esp_ota_set_boot_partition confere a imagem inteira
// (SHA-256) antes de gravar o otadata; depois chama beforeRestart (se houver) e reinicia. Só volta em erro,
// com o motivo para a tela/serial: "ausente" | "outro_firmware" | "invalido".
const char* switchTo(Role want, void (*beforeRestart)(void*) = nullptr, void* ctx = nullptr);

// Rede, logo no boot: deixa o outro app (o Leitor) como partição de boot, para qualquer reset, queda de energia,
// travamento ou sono voltar ao Leitor. Não reinicia. false (e a Rede continua sendo o boot) se não houver um
// Leitor no outro slot ou se a imagem dele não passar na conferência.
bool makeOtherBoot(Role want);

}  // namespace cyd::hal::apps
