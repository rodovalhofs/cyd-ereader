// Composição + máquina de telas + laço de eventos (arquitetura §1, §9, §10, §14).
#pragma once
#include <stdint.h>

#include "app/SerialOta.h"
#include "diag/Console.h"
#include "hal/CydDisplay.h"
#include "hal/CydTouch.h"
#include "hal/Feedback.h"
#include "hal/HeapProbe.h"
#include "hal/NvsStore.h"
#include "hal/PowerHal.h"
#include "hal/SdFileSystem.h"
#include "handoff/Intent.h"
#include "power/AutoBrightness.h"
#include "power/BatteryGauge.h"
#include "power/PowerPolicy.h"
#include "reader/TapGate.h"
#include "store/BookId.h"
#include "store/Settings.h"
#include "ui/BookEndScreen.h"
#include "ui/DiagnosticScreen.h"
#include "ui/LibraryScreen.h"
#include "ui/ComicScreen.h"
#include "ui/ReaderScreen.h"
#include "ui/ReadingFont.h"
#include "ui/SettingsScreen.h"
#include "ui/SimpleScreens.h"
#include "ui/UiContext.h"

namespace cyd::app {

class App {
 public:
  App();
  void setup();
  void tick();

 private:
  enum class Screen : uint8_t { None, NoCard, Library, Reader, Diagnostic, Message, AutoTurn, Settings, BookEnd, Comic };
  // O que a serial atende: Full (OTA + console inteiro), NoReader (OTA + help/heap/irq: espera da
  // calibração) e OtaOnly (display falhou: PING/OTA/REBOOT).
  enum class SerialScope : uint8_t { Full, NoReader, OtaOnly };

  // allowRemount: goLibrary com IoError remonta o cartão UMA vez; na 2ª falha mostra erro com
  // "Tentar de novo" (sem recursão goLibrary -> afterMount -> goLibrary sem fim).
  void afterMount(bool allowRemount = true);
  bool mountCard();
  void showNoCard();
  void goLibrary(bool allowRemount = true);
  // Normal: em erro mostra a mensagem. Bench/Restore (bancada serial): só devolve o Status.
  void closeBook();  // fecha o livro ou o quadrinho aberto (grava o progresso e apaga a guarda de boot)
  bool bookShown() const { return screen_ == Screen::Reader || screen_ == Screen::Comic; }
  Status openBook(const char* path, bool useOffset, reader::Position pos, uint32_t tapMs, bool refuseProblem = false,
                  ui::ReaderScreen::OpenMode mode = ui::ReaderScreen::OpenMode::Normal);
  [[noreturn]] void haltDisplayError();
  void navigate(ui::Nav nav, uint32_t tapMs);
  void handleTap(int16_t x, int16_t y, uint32_t tapMs);
  void pollTouch(uint32_t nowMs);
  void applyPower(power::PowerState st);
  void autoTurnTick(uint32_t nowMs);
  void stopAutoTurn(bool finished);
  // Calibração adiada: mostra as instruções e atende a serial (OTA alcançável) até alguém tocar na tela;
  // só a rotina da LovyanGFX bloqueia, e só com alguém tocando.
  void runCalibration();
  void waitTouchReleased(uint32_t maxMs);
  // lowBattery: carga crítica (bateria.instalada=1) — sem aviso sonoro/vibração e sem despertar pelo toque
  // (só BOOT/RST); o boot seguinte confere a carga antes da tela e do cartão.
  [[noreturn]] void goToSleep(bool lowBattery = false);
  // "Desligar" (fase 2b): grava tudo, avisa na tela e dorme sem despertar pelo toque (só BOOT/RST).
  [[noreturn]] void powerOff();
  void loadReadingFont();
  // Ajustes feitos pelas telas (UiContext::changes): brilho, energia, gravar o settings.txt.
  void processChanges();
  void saveSettingsNow();
  uint8_t activeBrightness() const;  // brilho.nivel, ou o do sensor de luz no automático
  power::AutoBrightnessConfig autoConfig() const;
  void ldrTick(uint32_t nowMs);      // sensor de luz (4 Hz): brilho automático, bateria (1 s) e tela de ajustes
  void rampTick(uint32_t nowMs);     // rampa do brilho automático
  // Serial: UM leitor de linhas (o único laço que lê a serial); cada linha vai primeiro ao OTA
  // (PING/OTA/REBOOT) e depois ao console de diagnóstico (bench/benchb/heap/irq/sleep/help) — AppConsole.cpp.
  void serialTick(SerialScope scope = SerialScope::Full);
  void noteSerialActivity(SerialScope scope);
  void runCommand(const diag::Command& c);
  void runBench(const diag::Command& c);
  // Teste remoto (docs/teste-hardware.md §15): tap injeta um toque que passa pelo mesmo caminho do toque
  // real (TapGate -> política de energia -> tela); shot redesenha a tela em faixas e a transmite; put grava
  // um arquivo no cartão com o protocolo em blocos e ACK do OTA.
  void injectTap(int16_t x, int16_t y, uint32_t holdMs = 0);
  void runShot();
  void drawForCapture(uint8_t band);
  void runPut(const diag::Command& c);
  void runBookmark(const diag::Command& c);  // bm add|list|go N|del N (fase 5)
  void runLibrary(const diag::Command& c);   // lib sort ...|lib list (fase 5)
  void runBookEnd();                         // fim: última página do livro aberto (issue #25)
  void printLdr();
  void setFontMemory(bool ram);
  const char* screenName() const;
  void restoreAfterBench(Screen prevScreen, const char* prevPath, reader::Position prevPos);
  void printHeap();
  void printIrq();
  void confirmImageOnce();
  static void beforeRestart(void* self);
  void markProblemBook();
  void applySettings();
  void bootDone();
  // Rede (fase 3, 0.7.0): é o outro firmware da placa (app1; hal/AppSlots.h). Grava onde o usuário estava e a
  // tela pedida na NVS e reinicia na Rede; em erro (Rede ausente/inválida) mostra a mensagem e fica aqui.
  void enterNetApp(handoff::NetTarget t);
  handoff::RestartIntent originIntent() const;  // o livro aberto (na posição) ou a pasta da biblioteca
  static const char* switchFromSerial(void* self, uint8_t role);  // "APP rede" (SerialOta)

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
  ui::ReadingFont readingFont_;
  ui::UiContext ctx_;
  ui::NoCardScreen noCard_;
  ui::MessageScreen message_;
  ui::LibraryScreen library_;
  ui::ReaderScreen reader_;
  ui::ComicScreen comic_;  // quadrinhos .cydq (issue #54): aberto no lugar do reader_, nunca junto
  ui::BookEndScreen bookEnd_;  // "Fim do livro" (issue #25)
  ui::DiagnosticScreen diag_;
  ui::SettingsScreen settingsScreen_;
  power::AutoBrightness autoBright_;
  uint32_t lastLdrMs_ = 0;
  uint32_t lastRampMs_ = 0;  // rampa do brilho automático
  uint8_t ldrTicks_ = 0;     // a bateria é lida a cada 4 leituras do sensor (1 s)

  Screen screen_ = Screen::None;
  power::PowerState powerState_ = power::PowerState::Active;
  uint32_t bootStartMs_ = 0;
  bool bootDone_ = false;
  bool firstMountDone_ = false;
  bool coldBoot_ = false;  // ligou agora (não é volta do sono nem da Rede): abertura e aviso de ligar
  hal::Feedback feedback_{settings_};

  // Retomada após o sono (RTC) e guarda de boot (RNF-08).
  hal::RtcResume resume_{};
  bool hasResume_ = false;
  bool hasProblem_ = false;
  store::BookId problemId_ = 0;

  diag::LineReader serialIn_;
  SerialOta ota_;
  uint32_t lastSerialMs_ = 0;  // última linha recebida (o caminho de falha do display adia o sono)
  bool hadSerial_ = false;
  bool imageConfirmed_ = false;  // rollback do OTA: imagem validada no 1º tick (SerialOta)

  // Toque: um "tap" é emitido na soltura confirmada (reader::TapGate; tempo de virada conta do 1º instante
  // solto). O intervalo mínimo entre viradas fica no ReaderScreen (reader::TurnInterval).
  reader::TapGate tapGate_;
  bool swallow_ = false;  // toque que só acordou a tela (RF-48) ou parou a virada automática
  int16_t lastX_ = 0, lastY_ = 0;
  // Tocar e segurar (issue #45): na leitura, kHoldMs com o dedo parado sobre uma ilustração = tela cheia.
  static constexpr uint32_t kHoldMs = 600;
  uint32_t pressMs_ = 0;
  bool holdTried_ = false;
  // Toque injetado pelo comando "tap": dedo "apoiado" até downUntilMs, depois solto (o TapGate confirma).
  struct InjectedTap {
    bool down = false;     // simulando o dedo na tela
    bool pending = false;  // ainda não virou Tap (avisa "TAP fim" quando virar)
    int16_t x = 0, y = 0;
    uint32_t downUntilMs = 0;
  } inj_;

  // Virada automática (M-09).
  uint32_t lastAutoMs_ = 0;

  // Volta da Rede (intenção do boot): a biblioteca na mesma coleção, o livro aberto ou o recém-baixado.
  handoff::RestartIntent intent_{};
  bool hasIntent_ = false;
};

}  // namespace cyd::app
