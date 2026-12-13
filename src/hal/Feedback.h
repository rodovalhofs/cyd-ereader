// Sons e vibração (issue #36). O som toca numa tarefa própria pelo DAC em modo contínuo (DMA): a tela e o
// toque seguem livres. A vibração anda num esp_timer: o motor desliga na hora certa mesmo com o laço ocupado.
#pragma once
#include <stdint.h>

#include <atomic>

#include "feedback/Cues.h"
#include "store/FileSystem.h"
#include "store/Settings.h"

namespace cyd::hal {

class Feedback {
 public:
  explicit Feedback(const store::Settings& s) : s_(s) {}
  // fs: cartão para o /.cyd/sons/inicio.wav (som de ligar do usuário); nullptr = só os sons embutidos.
  void begin(store::FileSystem* fs);
  void cue(feedback::Cue c);
  bool busy() const;
  void waitIdle(uint32_t maxMs);  // antes de dormir: o aviso termina antes de a placa apagar
  // Antes de desmontar/remontar o cartão: corta o som (o WAV de ligar é lido do SD na tarefa) e o pedido que
  // esperava, e espera a tarefa largar o arquivo (teto de 500 ms). O próximo cue() volta a tocar.
  void stop();

 private:
  struct Request {
    const feedback::Note* notes;
    uint8_t count;
    uint16_t gain;
    bool wav;
    uint32_t seq;
  };
  static void taskMain(void* self);
  static void buzzStep(void* self);
  void play(const Request& r);
  bool playWav(uint16_t gain);
  void startBuzz(const feedback::Plan& p);

  const store::Settings& s_;
  store::FileSystem* fs_ = nullptr;
  void* queue_ = nullptr;  // QueueHandle_t (1 pedido; o novo substitui o que esperava)
  void* timer_ = nullptr;  // esp_timer_handle_t
  // Pedidos feitos (laço) e o último tocado até o fim (tarefa): ocupado = diferentes. Contadores em vez de um
  // "tocando" + fila: sem a janela em que a tarefa já tirou o pedido da fila e ainda não marcou que toca.
  volatile uint32_t asked_ = 0, done_ = 0;
  std::atomic<bool> stop_{false};
  volatile bool buzzing_ = false;
  const uint16_t* buzz_ = nullptr;
  uint8_t buzzCount_ = 0, buzzIdx_ = 0, duty_ = 0;
  uint8_t buf_[512];  // amostras a caminho do DMA (o driver copia; serve a tons e ao WAV)
};

}  // namespace cyd::hal
