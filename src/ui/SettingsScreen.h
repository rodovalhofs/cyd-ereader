// Configurações (fase 2b): Brilho, Leitura, Aparência, Sons e vibração, Energia e Sistema. A tela só altera ctx.settings e
// marca ctx.changes (chg::*); quem aplica no hardware (backlight, política de energia) e grava o
// settings.txt é o App. O tema é aplicado aqui mesmo (ThemeRuntime) para a tela já redesenhar no tema novo.
#pragma once
#include <stdint.h>

#include "ui/UiContext.h"

namespace cyd::ui {

// Brilho escolhido no controle deslizante. Com o automático, ensina a curva (nesta luz, este brilho).
void setBrightness(UiContext& ctx, uint8_t pct);

class SettingsScreen {
 public:
  enum class Section : uint8_t { Root, Brightness, Reading, Appearance, Power, System, Sound };

  explicit SettingsScreen(UiContext& ctx) : ctx_(ctx) {}

  // Entra na raiz. fromReader: "Voltar" da raiz devolve à leitura (Nav::SettingsDone vale para os dois).
  void enter(bool fromReader);
  void draw();
  Nav onTap(int16_t x, int16_t y);
  // Atualiza a leitura do sensor de luz na seção Brilho (o App chama a cada leitura nova do LDR).
  void tick();
  bool fromReader() const { return fromReader_; }
  Section section() const { return section_; }

 private:
  void go(Section s);
  void leaveSection();  // volta à raiz pedindo para gravar, se algo mudou
  void drawRoot();
  void drawBrightness();
  void drawLevel();
  void drawReading();
  void drawReadingRow(int16_t y);
  void drawAppearance();
  void drawPower();
  void drawPowerRow(int16_t y);
  void drawSystem();
  void drawSound();
  void drawSoundRow(int16_t y);
  void drawSensorLine();
  void drawPreview();
  Nav tapRoot(int16_t x, int16_t y);
  Nav tapBrightness(int16_t x, int16_t y);
  Nav tapReading(int16_t x, int16_t y);
  Nav tapAppearance(int16_t x, int16_t y);
  Nav tapPower(int16_t x, int16_t y);
  Nav tapSystem(int16_t x, int16_t y);
  Nav tapSound(int16_t x, int16_t y);
  void dirty() { ctx_.settingsDirty = true; }

  UiContext& ctx_;
  Section section_ = Section::Root;
  bool fromReader_ = false;
  uint8_t previewIdx_ = 0;    // tema escolhido na Aparência (prévia; só vale com "Aplicar")
  uint16_t shownLdr_ = 0xFFFF;
  uint8_t shownPct_ = 0;     // brilho automático mostrado no controle
};

}  // namespace cyd::ui
