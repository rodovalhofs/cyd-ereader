// setup()/loop() do firmware Rede (env cyd2usb_net; o Leitor usa src/main.cpp). Ver src/app/NetApp.h.
#include <Arduino.h>

#include "app/NetApp.h"
#include "app/SerialOta.h"

namespace {
cyd::app::NetApp g_net;
}

void setup() {
  cyd::app::SerialOta::prepareSerial();  // buffer de recepção maior, antes do Serial.begin()
  g_net.setup();
}

void loop() { g_net.tick(); }
