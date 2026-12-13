#include "hal/Feedback.h"

#include <Arduino.h>
#include <driver/dac_continuous.h>
#include <esp_timer.h>

#include "board_cyd2usb.h"

namespace cyd::hal {
namespace {
constexpr const char* kStartWav = "/.cyd/sons/inicio.wav";
constexpr uint32_t kToneRate = 16000;
constexpr size_t kRamp = 64;  // ~4 ms de 0 até o meio da escala e de volta: sem estalo no alto-falante
}  // namespace

void Feedback::begin(store::FileSystem* fs) {
  fs_ = fs;
  if (!queue_) {
    queue_ = xQueueCreate(1, sizeof(Request));
    // Núcleo 0: o laço do Arduino (tela, toque) fica no 1.
    xTaskCreatePinnedToCore(&Feedback::taskMain, "som", 3072, this, 2, nullptr, 0);
    const esp_timer_create_args_t a{&Feedback::buzzStep, this, ESP_TIMER_TASK, "vibra", false};
    esp_timer_create(&a, reinterpret_cast<esp_timer_handle_t*>(&timer_));
    ledcAttach(board::kVibeMotor, 20000, 8);  // 20 kHz: acima do audível
    ledcWrite(board::kVibeMotor, 0);
  }
}

void Feedback::cue(feedback::Cue c) {
  if (!queue_) return;
  const feedback::Plan p = feedback::plan(c, s_);
  if (p.buzz) startBuzz(p);
  if (!p.notes) return;
  const bool wav = c == feedback::Cue::PowerOn && fs_ && fs_->exists(kStartWav);
  const Request r{p.notes, p.noteCount, p.gain, wav, asked_ + 1};
  stop_ = false;
  asked_ = r.seq;  // já ocupado antes de a tarefa acordar: waitIdle não passa direto
  xQueueOverwrite(static_cast<QueueHandle_t>(queue_), &r);
}

bool Feedback::busy() const { return asked_ != done_ || buzzing_; }

void Feedback::stop() {
  stop_ = true;  // o pedido na fila também não toca (play sai antes de abrir o arquivo)
  const uint32_t t0 = millis();
  while (asked_ != done_ && millis() - t0 < 500) delay(2);
}

void Feedback::waitIdle(uint32_t maxMs) {
  const uint32_t t0 = millis();
  while (busy() && millis() - t0 < maxMs) delay(5);
}

void Feedback::taskMain(void* self) {
  auto* f = static_cast<Feedback*>(self);
  Request r;
  for (;;) {
    if (xQueueReceive(static_cast<QueueHandle_t>(f->queue_), &r, portMAX_DELAY) != pdTRUE) continue;
    f->play(r);
    f->done_ = r.seq;
  }
}

void Feedback::play(const Request& r) {
  if (stop_) return;
  // O DAC contínuo só existe enquanto toca (o I2S parado não gasta). APLL: o relógio padrão não desce de ~20 kHz.
  feedback::Wav w;
  uint32_t rate = kToneRate;
  std::unique_ptr<store::File> file;
  if (r.wav) {
    file = fs_->open(kStartWav, store::OpenMode::Read);
    const int32_t n = file ? file->read(buf_, sizeof buf_) : -1;
    if (n > 0 && feedback::parseWav(buf_, size_t(n), w) && file->seek(w.dataOffset)) rate = w.rate;
    else file.reset();  // arquivo ruim: toca as notas de ligar
  }
  dac_continuous_handle_t h = nullptr;
  const dac_continuous_config_t cfg{DAC_CHANNEL_MASK_CH1, 4, sizeof buf_, rate, 0, DAC_DIGI_CLK_SRC_APLL,
                                    DAC_CHANNEL_MODE_SIMUL};
  if (dac_continuous_new_channels(&cfg, &h) != ESP_OK) return;
  dac_continuous_enable(h);
  const auto out = [&](size_t n) { dac_continuous_write(h, buf_, n, nullptr, -1); };
  const auto newer = [&] { return stop_ || uxQueueMessagesWaiting(static_cast<QueueHandle_t>(queue_)) != 0; };
  for (size_t i = 0; i < kRamp; ++i) buf_[i] = uint8_t(i * 128 / kRamp);
  out(kRamp);
  if (file) {
    for (uint32_t left = w.dataBytes; left && !newer() && s_.soundOn;) {  // som desligado no meio: para
      const int32_t n = file->read(buf_, left < sizeof buf_ ? left : sizeof buf_);
      if (n <= 0) break;
      feedback::applyGain(buf_, size_t(n), r.gain);
      out(size_t(n));
      left -= uint32_t(n);
    }
  } else {
    uint32_t phase = 0;
    for (uint8_t k = 0; k < r.count && !newer(); ++k) {
      for (uint32_t left = r.notes[k].ms * rate / 1000; left;) {
        const size_t n = left < sizeof buf_ ? left : sizeof buf_;
        feedback::square(buf_, n, r.notes[k].hz, r.gain, rate, phase);
        out(n);
        left -= n;
      }
    }
  }
  for (size_t i = 0; i < kRamp; ++i) buf_[i] = uint8_t(128 - i * 128 / kRamp);
  out(kRamp);
  // Espera o DMA esvaziar (4 buffers) antes de desligar, senão o fim do som é cortado.
  vTaskDelay(pdMS_TO_TICKS(4 * sizeof buf_ * 1000 / rate + 2));
  dac_continuous_disable(h);
  dac_continuous_del_channels(h);
}

void Feedback::startBuzz(const feedback::Plan& p) {
  auto* t = static_cast<esp_timer_handle_t>(timer_);
  esp_timer_stop(t);
  buzz_ = p.buzz;
  buzzCount_ = p.buzzCount;
  buzzIdx_ = 0;
  duty_ = p.duty;
  buzzing_ = true;
  ledcWrite(board::kVibeMotor, duty_);
  esp_timer_start_once(t, uint64_t(buzz_[0]) * 1000);
}

void Feedback::buzzStep(void* self) {
  auto* f = static_cast<Feedback*>(self);
  if (++f->buzzIdx_ >= f->buzzCount_) {
    ledcWrite(board::kVibeMotor, 0);
    f->buzzing_ = false;
    return;
  }
  ledcWrite(board::kVibeMotor, (f->buzzIdx_ & 1) ? 0 : f->duty_);  // índices ímpares: pausa
  esp_timer_start_once(static_cast<esp_timer_handle_t>(f->timer_), uint64_t(f->buzz_[f->buzzIdx_]) * 1000);
}

}  // namespace cyd::hal
