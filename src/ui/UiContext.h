// Serviços compartilhados pelas telas (montados pelo App) e a navegação entre telas.
#pragma once
#include <stdint.h>

#include "diag/TimingStats.h"
#include "power/BatteryGauge.h"
#include "power/PowerPolicy.h"
#include "store/Settings.h"

namespace cyd::hal {
class CydDisplay;
class CydTouch;
class SdFileSystem;
class NvsStore;
class PowerHal;
class HeapProbe;
}  // namespace cyd::hal

namespace cyd::ui {

class ReadingFont;

struct Metrics {
  uint32_t bootMs = 0;          // início do setup() até H3 (ou até a 1ª página, ao retomar)
  diag::TimingStats open;       // toque no livro -> 1ª página
  diag::TimingStats turn;       // toque solto -> última faixa enviada
  diag::TimingStats layoutMs;   // t_layout
  diag::TimingStats drawMs;     // t_desenho
  diag::TimingStats sendMs;     // t_envio
  uint32_t autoTurnsDone = 0;
  uint32_t autoTurnsTarget = 0;
  bool autoTurnFinished = false;
};

struct UiContext {
  hal::CydDisplay& display;
  hal::CydTouch& touch;
  hal::SdFileSystem& sd;
  hal::NvsStore& nvs;
  hal::PowerHal& power;
  hal::HeapProbe& heap;
  store::Settings& settings;
  Metrics& metrics;
  power::PowerPolicy& policy;
  power::BatteryGauge& battery;
  ReadingFont& readingFont;
};

// Pedido de navegação devolvido pelas telas; o App decide a transição (arquitetura §14).
enum class Nav : uint8_t {
  None,
  RetryCard,      // "Tentar de novo" (RF-03)
  Library,        // voltar/ir à biblioteca
  OpenBook,       // abrir o livro selecionado na biblioteca
  Reader,         // voltar à página aberta
  Diagnostic,
  Calibrate,      // recalibrar (RF-02)
  Sleep,          // "Dormir" (RF-48)
  AutoTurn,       // virada automática (M-09)
  CardError,      // falha de E/S no cartão: remontar
};

}  // namespace cyd::ui
