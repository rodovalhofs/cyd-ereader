// Brilho automático pelo LDR do CYD (GPIO34). Puro (sem Arduino).
//
// O LDR (GT36516) segue lei de potência: a resistência cai com a luz numa reta em escala log-log. Por isso
// tudo aqui trabalha no NÍVEL de luz L = 256·log2(4096/(bruto+16)) (sobe com a luz; 256 = 1 oitava) e não
// na leitura bruta: uma mesma mudança de luz pesa igual no claro e no escuro (docs-internos/pesquisa/
// sensor-luz-cyd.md).
//
// Calibração: duas âncoras (leitura bruta -> %), a clara (brilho.ldr_claro -> brilho.nivel) e a escura
// (brilho.ldr_escuro -> brilho.auto_min); entre elas o brilho segue uma reta em L. Ajustar o brilho com o
// automático ligado ensina a âncora mais próxima da luz do momento (teach), como no brilho adaptativo dos
// celulares.
//
// Contra o pisca-pisca (como no AOSP, com folgas maiores pelo ruído do LDR): duas médias (rápida ~2 s e
// lenta ~10 s) a 4 amostras/s; a luz "oficial" só muda quando as duas passam do limite (+1/4 de oitava para
// clarear, -1/2 para escurecer) por 4 s (clarear) ou 8 s (escurecer); e o backlight desliza até o alvo
// (rampa), sem degraus.
#pragma once
#include <cstdint>

namespace cyd::power {

struct AutoBrightnessConfig {
  uint16_t rawBright;  // âncora clara: leitura bruta (brilho.ldr_claro)
  uint16_t rawDark;    // âncora escura: leitura bruta (brilho.ldr_escuro)
  uint8_t minPct;      // brilho na âncora escura (brilho.auto_min)
  uint8_t maxPct;      // brilho na âncora clara (brilho.nivel)
};

// Nível de luz da leitura bruta (0..4095): 256·log2(4096/(bruto+16)). 0 no escuro total, ~2048 saturado.
int16_t ldrLevel(uint16_t raw);
// Leitura bruta de um nível (inverso de ldrLevel, limitado a 0..4095).
uint16_t ldrRawOf(int16_t level);
// Mapeamento instantâneo (sem filtro): reta em L entre as âncoras, limitada a [minPct, maxPct].
uint8_t ldrToBrightness(uint16_t raw, const AutoBrightnessConfig& c);
// O usuário escolheu `pct` nesta luz (`raw`): move a âncora mais próxima em L para (raw, pct), mantém a
// curva crescente e as âncoras a pelo menos 1 oitava uma da outra.
void teach(AutoBrightnessConfig& c, uint16_t raw, uint8_t pct);

class AutoBrightness {
 public:
  static constexpr uint32_t kSampleMs = 250;  // 4 Hz
  static constexpr int kUpLevel = 64, kDownLevel = 128;        // histerese: 1/4 e 1/2 oitava
  static constexpr uint8_t kUpSamples = 16, kDownSamples = 32;  // debounce: 4 s e 8 s
  static constexpr uint16_t kUpPctPerS = 40, kDownPctPerS = 15;  // rampa

  explicit AutoBrightness(const AutoBrightnessConfig& c) : cfg_(c) {}
  // Âncoras novas (ajuste do usuário): alvo recalculado e aplicado na hora, sem rampa.
  void setConfig(const AutoBrightnessConfig& c);
  // Nova leitura (a cada kSampleMs). A 1ª fixa a luz e o brilho na hora.
  void sample(uint16_t raw);
  // Avança a rampa dt ms. true se o % inteiro mudou (out = novo %).
  bool step(uint32_t dtMs, uint8_t& out);
  void reset() { has_ = false; }
  bool valid() const { return has_; }
  uint8_t current() const { return uint8_t((cur8_ + 128) >> 8); }
  uint8_t target() const { return target_; }
  uint16_t ambientRaw() const { return ldrRawOf(ambient_); }  // luz "oficial" (para ensinar a curva)
  uint16_t fastRaw() const { return ldrRawOf(int16_t(fast16_ >> 4)); }

 private:
  AutoBrightnessConfig cfg_;
  int32_t fast16_ = 0, slow16_ = 0;  // médias de L ×16
  int16_t ambient_ = 0;
  uint8_t upRun_ = 0, downRun_ = 0;
  uint8_t target_ = 0;
  uint32_t cur8_ = 0;  // % ×256 (rampa)
  bool has_ = false;
};

}  // namespace cyd::power
