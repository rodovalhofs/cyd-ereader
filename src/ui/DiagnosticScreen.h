// Tela de diagnóstico (RF-11, arquitetura §16.7): páginas de sistema, tela, toque/SD, heap, tempos e
// energia, com teste de cores, teste de precisão (M-12), recalibração e virada automática (M-09).
#pragma once
#include <stdint.h>

#include "ui/UiContext.h"

namespace cyd::ui {

class DiagnosticScreen {
 public:
  static constexpr uint8_t kPages = 6;
  static constexpr uint8_t kPrecisionTargets = 20;
  static constexpr uint32_t kAutoTurnPages = 2000;  // padrão (§16.7 item 8)
  static constexpr uint32_t kAutoTurnPeriodMs = 300;

  explicit DiagnosticScreen(UiContext& ctx) : ctx_(ctx) {}

  // fromSettings: aberto por Configurações > Sistema ("Voltar" devolve Nav::Settings, e o App volta para lá).
  void enter(bool bookOpen, uint8_t page = 0, bool fromSettings = false);
  void draw();
  Nav onTap(int16_t x, int16_t y);
  void showHeapPage() { enter(bookOpen_, 3, fromSettings_); }
  bool fromSettings() const { return fromSettings_; }

 private:
  enum class Mode : uint8_t { Pages, ColorTest, Precision, PrecisionResult };
  void drawPage();
  void drawColor();
  void drawTarget();
  void targetRect(uint8_t i, int16_t& x, int16_t& y) const;

  UiContext& ctx_;
  Mode mode_ = Mode::Pages;
  uint8_t page_ = 0;
  uint8_t colorIdx_ = 0;
  uint8_t targetIdx_ = 0;
  uint8_t hits_ = 0;
  bool bookOpen_ = false;
  bool fromSettings_ = false;
};

}  // namespace cyd::ui
