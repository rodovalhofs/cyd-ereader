// Sons e vibração (issue #36): o que cada evento toca e vibra, sem hardware (testável no PC). Quem toca é
// hal::Feedback: DAC do GPIO26 (alto-falante, SPEAK) e PWM no GPIO27 (motor de vibração, CN1).
#pragma once
#include <cstddef>
#include <cstdint>

#include "store/Settings.h"

namespace cyd::feedback {

// Raros (ligar, dormir, fim do livro, erro): seguem som.ligado e vibra.ligada. Page: som.pagina; Tap: som.toque.
// Test: o botão "Testar" (som e vibração do jeito ajustado, mesmo desligados).
enum class Cue : uint8_t { PowerOn, Sleep, BookEnd, Error, Page, Tap, Test };

struct Note {
  uint16_t hz;  // 0 = pausa
  uint16_t ms;
};

struct Plan {
  const Note* notes = nullptr;  // nullptr = sem som
  uint8_t noteCount = 0;
  const uint16_t* buzz = nullptr;  // ms ligado, desligado, ligado...; nullptr = sem vibração
  uint8_t buzzCount = 0;
  uint8_t gain = 0;  // 0..256 (volume já na curva de percepção)
  uint8_t duty = 0;  // PWM do motor, 0..255
};

Plan plan(Cue c, const store::Settings& s);

// Volume 0..100 -> ganho 0..256 em curva quadrática (o ouvido é logarítmico: 50% linear soaria quase igual a 100%).
uint16_t gainOf(uint8_t volumePct);

// WAV aceito: PCM de 8 bits, mono (o DAC é de 8 bits: toca sem conversão), 8 a 32 kHz.
struct Wav {
  uint32_t rate = 0;
  uint32_t dataOffset = 0;
  uint32_t dataBytes = 0;
};
bool parseWav(const uint8_t* head, size_t n, Wav& out);

// Volume em volta do meio da escala (128 = silêncio do DAC).
void applyGain(uint8_t* buf, size_t n, uint16_t gain);

// Onda quadrada contínua entre chamadas (`phase` guarda o acumulador). hz 0 = silêncio.
void square(uint8_t* buf, size_t n, uint16_t hz, uint16_t gain, uint32_t rate, uint32_t& phase);

}  // namespace cyd::feedback
