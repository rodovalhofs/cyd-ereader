// Brilho automático pelo LDR do CYD (GPIO34): leitura bruta do ADC -> % do backlight. Puro (sem Arduino).
// A calibração são duas leituras de referência (luz forte e escuro), em qualquer sentido: no CYD mais luz dá
// leitura MENOR, mas a interpolação não depende disso. Entre as referências o brilho vai, em linha reta, de
// maxPct (claro) a minPct (escuro); fora delas fica no extremo. Um filtro exponencial (1/4 por amostra) e
// uma histerese evitam o "pisca-pisca" do backlight com sombras rápidas.
#pragma once
#include <cstdint>

namespace cyd::power {

struct AutoBrightnessConfig {
  uint16_t rawBright;  // leitura com luz forte (brilho.ldr_claro)
  uint16_t rawDark;    // leitura no escuro (brilho.ldr_escuro)
  uint8_t minPct;      // brilho no escuro (brilho.auto_min)
  uint8_t maxPct;      // brilho com luz forte (brilho.nivel)
};

// Mapeamento instantâneo (sem filtro). rawBright == rawDark -> maxPct.
uint8_t ldrToBrightness(uint16_t raw, const AutoBrightnessConfig& c);

class AutoBrightness {
 public:
  static constexpr uint8_t kHysteresisPct = 4;  // só muda o backlight se o alvo andar pelo menos isto

  explicit AutoBrightness(const AutoBrightnessConfig& c) : cfg_(c) {}
  void setConfig(const AutoBrightnessConfig& c);  // recalcula o alvo na próxima amostra (sem histerese)
  // Nova amostra. true se o brilho deve mudar (out = novo %). A 1ª amostra sempre devolve true.
  bool update(uint16_t raw, uint8_t& out);
  void reset() { has_ = false; }
  uint8_t current() const { return pct_; }
  uint16_t filtered() const { return uint16_t(filt16_ >> 4); }

 private:
  AutoBrightnessConfig cfg_;
  uint32_t filt16_ = 0;  // leitura filtrada x16
  uint8_t pct_ = 0;
  bool has_ = false;
};

}  // namespace cyd::power
