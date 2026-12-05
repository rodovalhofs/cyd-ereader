#include "app/SerialOta.h"

#include <Arduino.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <stdlib.h>
#include <string.h>

#include "fw_version.h"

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
    Serial.printf("PONG cyd-ereader %s\n", CYD_FW_BUILD);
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
    if (size == 0 || !end || strlen(end) != 32) {
      Serial.println("OTA FAIL argumentos (OTA <bytes> <md5hex>)");
      return true;
    }
    runOta(uint32_t(size), end, endedWithCr);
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

void SerialOta::runOta(uint32_t size, const char* md5, bool endedWithCr) {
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
  Serial.println("OTA OK");
  restart(200);
}

}  // namespace cyd::app
