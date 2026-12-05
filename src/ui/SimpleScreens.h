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
  // title/text precisam viver até o próximo show (literais de ui/Strings.h).
  void show(const char* title, const char* text, Nav onOk);
  void draw();  // redesenha a última mensagem (volta da bancada serial)
  Nav onTap(int16_t x, int16_t y);

 private:
  UiContext& ctx_;
  const char* title_ = nullptr;
  const char* text_ = nullptr;
  Nav onOk_ = Nav::Library;
};

}  // namespace cyd::ui
