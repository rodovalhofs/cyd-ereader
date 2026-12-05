// setup()/loop(): cria o App e chama App::tick() (arquitetura §16.2).
#include <Arduino.h>

#include "app/App.h"

namespace {
cyd::app::App g_app;
}

void setup() { g_app.setup(); }

void loop() { g_app.tick(); }
