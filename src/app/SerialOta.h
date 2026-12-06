// Atualização de firmware pela serial (sem botões BOOT/RST). Origem: worktree cyd-ota (validado na placa:
// PING + OTA de 560 KB ida e volta). Aqui sem leitor de linhas próprio: o App tem UM leitor de linhas
// na serial e entrega cada linha primeiro a handleLine(); o que não for do protocolo vai para o console
// de diagnóstico (bench/benchb/heap/help).
//
// Protocolo (linhas terminadas em '\n', 115200 bps):
//   PC -> "PING"                    placa -> "PONG cyd-ereader <versao+build> app=<leitor|rede> slot=<app0|app1>
//                                            outro=<leitor|rede|nenhum|outro_firmware>[:<build>]"
//   PC -> "OTA <bytes> <md5hex> [leitor|rede]"   placa -> "OTA READY" | "OTA FAIL <motivo>"
//   PC -> blocos de até kChunk bytes; após cada bloco a placa responde "OTA ACK <total>"
//   fim -> "OTA OK" e reinicia na nova imagem | "OTA FAIL <motivo>"
//   PC -> "REBOOT"                  placa reinicia (no app que estiver como boot)
//   PC -> "APP <leitor|rede>"       troca de app (0.7.0): "APP OK <papel>" e reinicia no outro | "APP FAIL <motivo>"
// A imagem vai SEMPRE para o outro slot (min_spiffs.csv: app0 = Leitor, app1 = Rede; um app nunca grava a si
// mesmo). Com o papel no comando, a placa recusa gravar o papel que está rodando ("OTA FAIL slot_em_execucao")
// e confere o marcador da imagem gravada (hal/AppSlots.h) antes de aceitar. Sem o papel (ferramenta antiga),
// grava o outro slot como antes. A atual só é trocada se o MD5 bater. PC: tools/ota/serial_ota.py.
#pragma once

#include <cstddef>
#include <cstdint>

namespace cyd::app {

class SerialOta {
 public:
  static constexpr size_t kChunk = 2048;     // o PC espera o ACK antes de mandar o próximo bloco
  static constexpr size_t kRxBuffer = 4096;  // >= kChunk; aplicar antes de Serial.begin()

  // Chamar antes de Serial.begin() (o App chama begin no setup; main.cpp chama isto antes).
  static void prepareSerial();
  // true se a linha é do protocolo (PING, OTA ..., REBOOT) e foi tratada. Bloqueia só durante uma
  // atualização em andamento (lê os blocos binários direto da serial). endedWithCr: a linha terminou em
  // CR (diag::LineReader::endedWithCr) — o LF de um CRLF é descartado antes do binário.
  bool handleLine(const char* line, bool endedWithCr = false);
  // Rollback do bootloader (CONFIG_APP_ROLLBACK_ENABLE=y no Arduino-ESP32 3.3.12): a imagem nova chega em
  // PENDING_VERIFY e o core a validaria logo no boot; aqui a validação é adiada (verifyRollbackLater) e
  // feita por isto, chamado no 1º tick completo do App. Se a imagem nova travar/reiniciar antes, o
  // bootloader volta à anterior no próximo reset. Idempotente; true se validou agora.
  static bool confirmRunningImage();
  // Chamado logo antes de reiniciar (OTA OK ou REBOOT): o App grava o progresso pendente.
  void setBeforeRestart(void (*fn)(void*), void* ctx) {
    beforeRestart_ = fn;
    ctx_ = ctx;
  }
  // "APP <papel>": o app monta a intenção (hal/RestartIntent.h) e chama hal::apps::switchTo; só volta em erro,
  // com o motivo. Sem handler, a troca vai sem intenção (o outro app abre na tela inicial).
  void setSwitchHandler(const char* (*fn)(void*, uint8_t role), void* ctx) {
    switch_ = fn;
    switchCtx_ = ctx;
  }

 private:
  void runOta(uint32_t size, const char* md5, bool endedWithCr, uint8_t role);
  void runSwitch(const char* arg);
  [[noreturn]] void restart(uint32_t waitMs);
  void (*beforeRestart_)(void*) = nullptr;
  void* ctx_ = nullptr;
  const char* (*switch_)(void*, uint8_t) = nullptr;
  void* switchCtx_ = nullptr;
};

}  // namespace cyd::app
