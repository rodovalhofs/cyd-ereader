// Telas simples: "Insira o cartão", mensagem com botão, splash e instruções de calibração.
#pragma once
#include <stdint.h>

#include "ui/UiContext.h"

namespace cyd::ui {

void drawSplash(UiContext& ctx);
void drawCalibrationIntro(UiContext& ctx);

class NoCardScreen {
 public:
  explicit NoCardScreen(UiContext& ctx) : ctx_(ctx) {}
  void draw();
  Nav onTap(int16_t x, int16_t y);

 private:
  UiContext& ctx_;
};

// Mensagem curta em PT-BR com um caminho de volta (RF-12).
class MessageScreen {
 public:
  explicit MessageScreen(UiContext& ctx) : ctx_(ctx) {}
  void show(const char* title, const char* text, Nav onOk);
  Nav onTap(int16_t x, int16_t y);

 private:
  UiContext& ctx_;
  Nav onOk_ = Nav::Library;
};

}  // namespace cyd::ui
