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
class Feedback;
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

// Mudanças feitas por uma tela (menu de leitura, configurações) que o App aplica depois do toque
// (UiContext::changes, bits combinados). As telas só mexem em `settings`; quem aplica no hardware é o App.
namespace chg {
constexpr uint8_t kBrightness = 1 << 0;  // brilho ou brilho automático
constexpr uint8_t kPower = 1 << 1;       // tempos de escurecer/apagar/dormir

constexpr uint8_t kSave = 1 << 3;        // gravar o settings.txt agora (saiu do menu/da seção)
}  // namespace chg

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
  uint8_t changes = 0;          // chg::*; o App zera depois de aplicar
  bool settingsDirty = false;   // há ajuste ainda não gravado no settings.txt
  uint16_t ldrRaw = 0;          // última leitura do sensor de luz (atualizada pelo App)
  uint16_t ldrAmbient = 0;      // luz "oficial" do automático (leitura bruta filtrada): é a que o ajuste ensina
  uint8_t autoPct = 0;          // brilho que o automático quer nesta luz
  hal::Feedback* feedback = nullptr;  // sons e vibração (só no Leitor)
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
  Settings,       // configurações (fase 2b)
  PowerOff,       // "Desligar": sono profundo que só acorda pelo BOOT/RST
  SettingsDone,   // saiu das configurações: volta à leitura (livro aberto) ou à biblioteca
  Catalogs,       // modo rede: catálogos OPDS (fase 3)
  Receive,        // modo rede: receber livros por Wi-Fi (fase 3)
  BookEnd,        // avançar na última página: tela "Fim do livro" (issue #25)
  Restart,        // "Recomeçar" na tela de fim do livro: 1ª página do livro aberto
};

}  // namespace cyd::ui
