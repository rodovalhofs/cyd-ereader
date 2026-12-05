// Toque -> "tap" (issue #3). O tap sai na soltura CONFIRMADA: PENIRQ alto por kReleaseConfirmMs seguidos
// (antirrepique), com o tempo de virada contado do 1º instante solto. TurnInterval descarta uma 2ª virada
// a menos de kMinMs da anterior (repique que sobreviveu à confirmação = virada dupla). Puro, sem Arduino.
#pragma once
#include <cstdint>

namespace cyd::reader {

class TapGate {
 public:
  static constexpr uint32_t kReleaseConfirmMs = 10;
  enum class Event : uint8_t { None, Press, Tap };

  explicit TapGate(uint32_t confirmMs = kReleaseConfirmMs) : confirmMs_(confirmMs) {}
  // Uma amostra do laço. pressed = PENIRQ baixo; validPoint = a leitura de coordenadas deu certo.
  // Press: 1ª amostra de um toque novo (exige ponto válido). Tap: soltura confirmada (releaseMs()).
  // PENIRQ baixo durante a confirmação (repique) cancela a soltura em andamento.
  Event sample(bool pressed, bool validPoint, uint32_t nowMs);
  uint32_t releaseMs() const { return releaseAtMs_; }
  bool down() const { return down_; }
  void cancel();  // descarta o toque em andamento (bancada, calibração)

 private:
  uint32_t confirmMs_;
  uint32_t releaseAtMs_ = 0;
  bool down_ = false;
  bool releasing_ = false;
};

class TurnInterval {
 public:
  static constexpr uint32_t kMinMs = 120;
  // true (e registra) se é a 1ª virada ou se passaram >= kMinMs desde a última aceita (millis() com volta).
  bool admit(uint32_t tapMs);
  void reset() { has_ = false; }

 private:
  uint32_t lastMs_ = 0;
  bool has_ = false;
};

}  // namespace cyd::reader
