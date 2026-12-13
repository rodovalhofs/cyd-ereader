// Firmware "Rede" (fase 3, 0.7.0, ADR-0009): o segundo app da placa (app1/ota_1, env cyd2usb_net). Só Wi-Fi,
// catálogos OPDS, download, receber livros por Wi-Fi, NTP e o SerialOta; nada do leitor de livros (o heap fica
// todo para o TLS). O Leitor entra aqui por esp_ota_set_boot_partition + esp_restart, com a intenção na NVS
// (handoff/Intent.h: a tela a abrir e para onde voltar); a saída faz o caminho inverso.
//
// Segurança: logo no boot, a Rede devolve a partição de boot ao Leitor (hal::apps::makeOtherBoot). Qualquer
// reset, queda de energia, travamento, sono ou desligamento volta ao Leitor; só a ação do usuário entra aqui.
#pragma once
#include <stdint.h>

#include "app/NetMode.h"
#include "app/SerialOta.h"
#include "diag/Console.h"
#include "hal/CydDisplay.h"
#include "hal/CydTouch.h"
#include "hal/HeapProbe.h"
#include "hal/NvsStore.h"
#include "hal/PowerHal.h"
#include "hal/SdFileSystem.h"
#include "handoff/Intent.h"
#include "power/BatteryGauge.h"
#include "power/PowerPolicy.h"
#include "reader/TapGate.h"
#include "store/Settings.h"
#include "ui/ReadingFont.h"
#include "ui/UiContext.h"

namespace cyd::app {

class NetApp {
 public:
  NetApp();
  void setup();
  void tick();

 private:
  // A Rede não tem leitura nem biblioteca: só o NetMode ou, em erro, uma mensagem (fatal_) que volta ao Leitor
  // pelo toque.
  [[noreturn]] void haltDisplayError();
  void showFatal(const char* text);
  void drawFatal();
  void leave(bool openDownloaded);
  void netTick(uint32_t nowMs);
  void pollTouch(uint32_t nowMs);
  void handleTap(int16_t x, int16_t y);
  void applyPower(power::PowerState st);
  [[noreturn]] void goToSleep();
  void serialTick(bool otaOnly = false);
  void noteSerialActivity();
  void runCommand(diag::Command& c);
  void injectTap(int16_t x, int16_t y);
  void runShot();
  void printHeap();
  const char* screenName() const;
  static void beforeRestart(void* self);
  static const char* switchFromSerial(void* self, uint8_t role);

  hal::CydDisplay display_;
  hal::CydTouch touch_;
  hal::SdFileSystem sd_;
  hal::NvsStore nvs_;
  hal::PowerHal power_;
  hal::HeapProbe heap_;
  store::Settings settings_;
  ui::Metrics metrics_;
  power::PowerPolicy policy_;
  power::BatteryGauge battery_;
  ui::ReadingFont readingFont_;  // o UiContext pede uma; a Rede nunca carrega fonte de leitura
  ui::UiContext ctx_;

  NetMode* net_ = nullptr;
  handoff::RestartIntent origin_{};  // para onde voltar (a intenção que o Leitor deixou, ou a raiz da biblioteca)
  const char* fatal_ = nullptr;  // mensagem de erro na tela (sem NetMode ou sem Leitor para voltar)
  bool leaving_ = false;         // a mensagem é da volta ao Leitor (o toque tenta de novo)
  uint32_t fatalMs_ = 0;
  power::PowerState powerState_ = power::PowerState::Active;
  bool displayOk_ = false;

  diag::LineReader serialIn_;
  SerialOta ota_;
  reader::TapGate tapGate_;
  bool swallow_ = false;
  int16_t lastX_ = 0, lastY_ = 0;
  struct InjectedTap {
    bool down = false;
    bool pending = false;
    int16_t x = 0, y = 0;
    uint32_t downUntilMs = 0;
  } inj_;
};

}  // namespace cyd::app
