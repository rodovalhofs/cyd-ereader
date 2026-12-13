#include "feedback/Cues.h"

#include <cstring>

namespace cyd::feedback {
namespace {

// Notas curtas em quadrada: Dó6 = 1047 Hz, Mi6 = 1319, Sol6 = 1568, Dó7 = 2093.
constexpr Note kOn[] = {{1047, 90}, {1319, 90}, {1568, 160}};
constexpr Note kSleep[] = {{1568, 90}, {1047, 160}};
constexpr Note kEnd[] = {{1047, 100}, {1319, 100}, {1568, 100}, {2093, 240}};
constexpr Note kError[] = {{440, 150}, {0, 60}, {440, 150}};
constexpr Note kPage[] = {{2000, 8}};
constexpr Note kTap[] = {{3000, 5}};

// Motor-moeda em 3,3 V leva quase 80 ms para chegar à rotação cheia: na placa, 10-15 ms não se sentem e
// 40 ms mal se percebem; 90 ms (o Testar) é firme.
constexpr uint16_t kBuzzOn[] = {90};
constexpr uint16_t kBuzzSleep[] = {60, 90, 60};
constexpr uint16_t kBuzzEnd[] = {70, 80, 70, 80, 70};
constexpr uint16_t kBuzzError[] = {250};
constexpr uint16_t kBuzzPage[] = {80};
constexpr uint16_t kBuzzTap[] = {75};

// Motor pequeno não parte com PWM baixo: a "fraca" já é 2/3.
constexpr uint8_t kDuty[] = {170, 215, 255};

template <size_t N>
void set(Plan& p, const Note (&n)[N]) {
  p.notes = n;
  p.noteCount = N;
}
template <size_t N>
void set(Plan& p, const uint16_t (&b)[N]) {
  p.buzz = b;
  p.buzzCount = N;
}

uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

}  // namespace

uint16_t gainOf(uint8_t v) {
  if (v > 100) v = 100;
  return uint16_t((uint32_t(v) * v * 256 + 5000) / 10000);
}

Plan plan(Cue c, const store::Settings& s) {
  Plan p;
  bool sound = s.soundOn, vibe = s.vibeOn;
  if (c == Cue::Page || c == Cue::Tap) {
    const auto m = c == Cue::Page ? s.pageCue : s.tapCue;
    sound = sound && (m == store::ReadingCue::Sound || m == store::ReadingCue::Both);
    vibe = vibe && (m == store::ReadingCue::Vibe || m == store::ReadingCue::Both);
  } else if (c == Cue::Test) {
    sound = vibe = true;
  }
  switch (c) {
    case Cue::PowerOn:
    case Cue::Test: set(p, kOn), set(p, kBuzzOn); break;
    case Cue::Sleep: set(p, kSleep), set(p, kBuzzSleep); break;
    case Cue::BookEnd: set(p, kEnd), set(p, kBuzzEnd); break;
    case Cue::Error: set(p, kError), set(p, kBuzzError); break;
    case Cue::Page: set(p, kPage), set(p, kBuzzPage); break;
    case Cue::Tap: set(p, kTap), set(p, kBuzzTap); break;
  }
  p.gain = uint8_t(gainOf(s.soundVolume) > 255 ? 255 : gainOf(s.soundVolume));
  if (!sound || p.gain == 0) p.notes = nullptr, p.noteCount = 0;
  if (!vibe) p.buzz = nullptr, p.buzzCount = 0;
  const uint8_t st = s.vibeStrength;
  p.duty = kDuty[st >= 1 && st <= 3 ? st - 1 : 1];
  return p;
}

bool parseWav(const uint8_t* h, size_t n, Wav& out) {
  if (n < 12 || std::memcmp(h, "RIFF", 4) || std::memcmp(h + 8, "WAVE", 4)) return false;
  bool fmtOk = false;
  // 64 bits: no ESP32 o size_t tem 32 e um bloco com tamanho perto de 4 GiB faria i dar a volta (laço sem fim).
  for (uint64_t i = 12; i + 8 <= n;) {
    const uint32_t len = rd32(h + i + 4);
    if (!std::memcmp(h + i, "fmt ", 4)) {
      if (i + 8 + 16 > n) return false;
      const uint8_t* f = h + i + 8;
      out.rate = rd32(f + 4);
      fmtOk = rd16(f) == 1 && rd16(f + 2) == 1 && rd16(f + 14) == 8 && out.rate >= 8000 && out.rate <= 32000;
    } else if (!std::memcmp(h + i, "data", 4)) {
      out.dataOffset = uint32_t(i + 8);
      out.dataBytes = len;
      return fmtOk && len > 0;
    }
    i += 8 + uint64_t(len) + (len & 1);  // blocos têm tamanho par
  }
  return false;
}

void applyGain(uint8_t* b, size_t n, uint16_t g) {
  for (size_t i = 0; i < n; ++i) b[i] = uint8_t(128 + ((int(b[i]) - 128) * int(g) >> 8));
}

void square(uint8_t* b, size_t n, uint16_t hz, uint16_t g, uint32_t rate, uint32_t& phase) {
  const int a = int(g) * 127 >> 8;
  for (size_t i = 0; i < n; ++i) {
    if (!hz) {
      b[i] = 128;
      continue;
    }
    phase += hz;
    if (phase >= rate) phase -= rate;
    b[i] = uint8_t(phase < rate / 2 ? 128 + a : 128 - a);
  }
}

}  // namespace cyd::feedback
