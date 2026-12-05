// Composição + máquina de telas + laço de eventos (arquitetura §1, §9, §10, §14).
#pragma once
#include <stdint.h>

#include "hal/CydDisplay.h"
#include "hal/CydTouch.h"
#include "hal/HeapProbe.h"
#include "hal/NvsStore.h"
#include "hal/PowerHal.h"
#include "hal/SdFileSystem.h"
#include "power/BatteryGauge.h"
#include "power/PowerPolicy.h"
#include "store/BookId.h"
#include "store/Settings.h"
#include "ui/DiagnosticScreen.h"
#include "ui/LibraryScreen.h"
#include "ui/ReaderScreen.h"
#include "ui/ReadingFont.h"
#include "ui/SimpleScreens.h"
#include "ui/UiContext.h"

namespace cyd::app {

class App {
 public:
  App();
  void setup();
  void tick();

 private:
  enum class Screen : uint8_t { None, NoCard, Library, Reader, Diagnostic, Message, AutoTurn };

  // allowRemount: goLibrary com IoError remonta o cartão UMA vez; na 2ª falha mostra erro com
  // "Tentar de novo" (sem recursão goLibrary -> afterMount -> goLibrary sem fim).
  void afterMount(bool allowRemount = true);
  bool mountCard();
  void showNoCard();
  void goLibrary(bool allowRemount = true);
  void openBook(const char* path, bool useOffset, uint32_t offset, uint32_t tapMs, bool refuseProblem = false);
  [[noreturn]] void haltDisplayError();
  void navigate(ui::Nav nav, uint32_t tapMs);
  void handleTap(int16_t x, int16_t y, uint32_t tapMs);
  void pollTouch(uint32_t nowMs);
  void applyPower(power::PowerState st);
  void autoTurnTick(uint32_t nowMs);
  void stopAutoTurn(bool finished);
  void runCalibration();
  [[noreturn]] void goToSleep();
  void loadReadingFont();
  void markProblemBook();
  void applySettings();
  void bootDone();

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
  ui::DiagnosticScreen diag_;

  Screen screen_ = Screen::None;
  power::PowerState powerState_ = power::PowerState::Active;
  uint32_t bootStartMs_ = 0;
  bool bootDone_ = false;
  bool firstMountDone_ = false;

  // Retomada após o sono (RTC) e guarda de boot (RNF-08).
  hal::RtcResume resume_{};
  bool hasResume_ = false;
  bool hasProblem_ = false;
  store::BookId problemId_ = 0;

  // Toque: um "tap" é emitido ao soltar (tempo de virada conta a partir daí).
  bool down_ = false;
  bool swallow_ = false;  // toque que só acordou a tela (RF-48) ou parou a virada automática
  uint8_t releaseCount_ = 0;
  int16_t lastX_ = 0, lastY_ = 0;

  // Virada automática (M-09).
  uint32_t lastAutoMs_ = 0;
};

}  // namespace cyd::app
