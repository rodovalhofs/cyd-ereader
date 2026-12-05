// setup()/loop(): cria o App e chama App::tick() (arquitetura §16.2).
#include <Arduino.h>

#include "app/App.h"
#include "app/SerialOta.h"

namespace {
cyd::app::App g_app;
}

void setup() {
  cyd::app::SerialOta::prepareSerial();  // buffer de recepção maior, antes do Serial.begin() do App
  g_app.setup();
}

void loop() { g_app.tick(); }  // a serial (OTA + console de diagnóstico) é lida em App::tick
