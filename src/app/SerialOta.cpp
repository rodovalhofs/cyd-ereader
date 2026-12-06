#include "app/SerialOta.h"

#include <Arduino.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <stdlib.h>
#include <string.h>

#include "fw_version.h"
#include "hal/AppSlots.h"

// Hook fraco do core (esp32-hal-misc.c, initArduino): true = o app valida a imagem OTA mais tarde
// (SerialOta::confirmRunningImage), em vez de o core validá-la antes do setup().
extern "C" bool verifyRollbackLater() { return true; }

namespace cyd::app {

void SerialOta::prepareSerial() { Serial.setRxBufferSize(kRxBuffer); }

bool SerialOta::confirmRunningImage() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK) return false;
  if (state != ESP_OTA_IMG_PENDING_VERIFY) return false;
  const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
  Serial.printf("OTA imagem nova validada (%s) err=%d\n", running->label, int(err));
  return err == ESP_OK;
}

bool SerialOta::handleLine(const char* line, bool endedWithCr) {
  if (strcmp(line, "PING") == 0) {
    const hal::apps::SlotInfo o = hal::apps::other();
    const char* other = o.role != hal::apps::Role::None ? hal::apps::name(o.role)
                        : o.hasImage                     ? "outro_firmware"
                                                         : "nenhum";
    Serial.printf("PONG cyd-ereader %s app=%s slot=%s outro=%s%s%s\n", CYD_FW_BUILD,
                  hal::apps::name(hal::apps::running()), hal::apps::runningSlot(), other, o.build[0] ? ":" : "",
                  o.build);
    return true;
  }
  if (strncmp(line, "APP ", 4) == 0 || strncmp(line, "app ", 4) == 0) {
    runSwitch(line + 4);
    return true;
  }
  if (strcmp(line, "REBOOT") == 0) {
    Serial.println("REBOOT OK");
    restart(100);
  }
  if (strncmp(line, "OTA ", 4) == 0) {
    char* end = nullptr;
    const unsigned long size = strtoul(line + 4, &end, 10);
    while (end && *end == ' ') ++end;
    size_t n = 0;
    while (end && end[n] && end[n] != ' ') ++n;
    if (size == 0 || !end || n != 32) {
      Serial.println("OTA FAIL argumentos (OTA <bytes> <md5hex> [leitor|rede])");
      return true;
    }
    char md5[33] = {0};
    memcpy(md5, end, 32);
    const char* rest = end + 32;
    while (*rest == ' ') ++rest;
    hal::apps::Role role = hal::apps::Role::None;
    if (*rest && !hal::apps::parseRole(rest, role)) {
      Serial.println("OTA FAIL papel (leitor|rede)");
      return true;
    }
    if (role != hal::apps::Role::None && role == hal::apps::running()) {
      // Um app não grava o próprio slot (é o que está rodando): troque de app antes ("APP <outro>").
      Serial.printf("OTA FAIL slot_em_execucao (rodando %s; mande APP %s antes)\n", hal::apps::name(role),
                    hal::apps::name(role == hal::apps::Role::Reader ? hal::apps::Role::Net : hal::apps::Role::Reader));
      return true;
    }
    runOta(uint32_t(size), md5, endedWithCr, uint8_t(role));
    return true;
  }
  return false;
}

void SerialOta::restart(uint32_t waitMs) {
  if (beforeRestart_) beforeRestart_(ctx_);
  Serial.flush();
  delay(waitMs);
  ESP.restart();
  for (;;) {
  }
}

void SerialOta::runSwitch(const char* arg) {
  hal::apps::Role want;
  if (!hal::apps::parseRole(arg, want)) {
    Serial.println("APP FAIL papel (APP leitor | APP rede)");
    return;
  }
  if (want == hal::apps::running()) {
    Serial.printf("APP OK %s ja_rodando\n", hal::apps::name(want));
    return;
  }
  Serial.printf("APP OK %s\n", hal::apps::name(want));
  const char* why = switch_ ? switch_(switchCtx_, uint8_t(want)) : hal::apps::switchTo(want, beforeRestart_, ctx_);
  Serial.printf("APP FAIL %s\n", why ? why : "?");  // só chega aqui se a troca não aconteceu
}

void SerialOta::runOta(uint32_t size, const char* md5, bool endedWithCr, uint8_t role) {
  // Cabeçalho terminado em CR: o LF do CRLF chega logo depois e NÃO é o 1º byte da imagem. Espera um
  // pouco por ele e descarta só se for LF (com CR puro, o próximo byte já é dado e fica).
  if (endedWithCr) {
    const uint32_t t0 = millis();
    while (Serial.available() <= 0 && millis() - t0 < 50) delay(1);
    if (Serial.available() > 0 && Serial.peek() == '\n') Serial.read();
  }
  if (!Update.begin(size, U_FLASH)) {
    Serial.printf("OTA FAIL begin %s\n", Update.errorString());
    return;
  }
  if (!Update.setMD5(md5)) {
    Update.abort();
    Serial.println("OTA FAIL md5 invalido");
    return;
  }
  Serial.println("OTA READY");
  static uint8_t buf[kChunk];
  uint32_t total = 0;
  while (total < size) {
    const size_t want = (size - total) < kChunk ? (size - total) : kChunk;
    size_t got = 0;
    uint32_t last = millis();
    while (got < want) {
      const int n = Serial.read(buf + got, want - got);
      if (n > 0) {
        got += size_t(n);
        last = millis();
      } else if (millis() - last > 10000) {
        Update.abort();
        Serial.printf("OTA FAIL timeout em %lu\n", (unsigned long)(total + got));
        return;
      } else {
        delay(1);
      }
    }
    if (Update.write(buf, got) != got) {
      Serial.printf("OTA FAIL write %s\n", Update.errorString());
      Update.abort();
      return;
    }
    total += uint32_t(got);
    Serial.printf("OTA ACK %lu\n", (unsigned long)total);
  }
  if (!Update.end(true)) {
    Serial.printf("OTA FAIL end %s\n", Update.errorString());
    return;
  }
  if (role != uint8_t(hal::apps::Role::None)) {
    // A imagem gravada precisa ser o papel pedido (o .bin certo no slot certo); senão o boot volta a este app.
    const hal::apps::SlotInfo o = hal::apps::other();
    if (uint8_t(o.role) != role) {
      const esp_partition_t* running = esp_ota_get_running_partition();
      if (running) esp_ota_set_boot_partition(running);
      Serial.printf("OTA FAIL papel_da_imagem (pedido %s, gravado %s)\n", hal::apps::name(hal::apps::Role(role)),
                    hal::apps::name(o.role));
      return;
    }
  }
  Serial.println("OTA OK");
  restart(200);
}

}  // namespace cyd::app
