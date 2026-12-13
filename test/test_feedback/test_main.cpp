#include <unity.h>

#include <cstring>

#include "feedback/Cues.h"
using namespace cyd::feedback;
using cyd::store::ReadingCue;
using cyd::store::Settings;
void setUp() {}
void tearDown() {}

static void test_rare_events_follow_master_switches_and_reading_follows_its_mode() {
  Settings s = cyd::store::defaultSettings();
  Plan p = plan(Cue::BookEnd, s);
  TEST_ASSERT_TRUE(p.notes && p.buzz);
  TEST_ASSERT_TRUE(!plan(Cue::Page, s).notes && !plan(Cue::Page, s).buzz);  // de fábrica a leitura é calada
  s.pageCue = ReadingCue::Vibe;
  p = plan(Cue::Page, s);
  TEST_ASSERT_TRUE(!p.notes && p.buzz);
  TEST_ASSERT_TRUE(p.buzz[0] >= 75);           // mais curto o motor não chega à rotação
  TEST_ASSERT_NULL(plan(Cue::Tap, s).buzz);    // toque tem a própria opção
  s.tapCue = ReadingCue::Both;
  TEST_ASSERT_TRUE(plan(Cue::Tap, s).buzz && plan(Cue::Tap, s).notes);
  s.vibeOn = false;  // a chave geral vale também para a leitura
  TEST_ASSERT_NULL(plan(Cue::Tap, s).buzz);
  s.soundOn = false;
  TEST_ASSERT_NULL(plan(Cue::Error, s).notes);
  p = plan(Cue::Test, s);  // "Testar" toca mesmo desligado
  TEST_ASSERT_TRUE(p.notes && p.buzz);
  s.soundVolume = 0;
  TEST_ASSERT_NULL(plan(Cue::Test, s).notes);
}

static void test_gain_curve_and_strength() {
  TEST_ASSERT_EQUAL_UINT16(0, gainOf(0));
  TEST_ASSERT_EQUAL_UINT16(64, gainOf(50));
  TEST_ASSERT_EQUAL_UINT16(256, gainOf(100));
  TEST_ASSERT_EQUAL_UINT16(256, gainOf(200));
  Settings s = cyd::store::defaultSettings();
  s.vibeStrength = 1;
  const uint8_t weak = plan(Cue::PowerOn, s).duty;
  s.vibeStrength = 3;
  TEST_ASSERT_TRUE(weak > 100 && weak < plan(Cue::PowerOn, s).duty);
}

// Cabeçalho como o do ffmpeg (-c:a pcm_u8 -ac 1 -ar 16000), com um bloco LIST antes dos dados.
static size_t wav(uint8_t* b, uint16_t fmt, uint16_t ch, uint32_t rate, uint16_t bits) {
  size_t n = 0;
  auto put = [&](const void* p, size_t k) { std::memcpy(b + n, p, k), n += k; };
  auto u32 = [&](uint32_t v) { put(&v, 4); };
  auto u16 = [&](uint16_t v) { put(&v, 2); };
  put("RIFF", 4), u32(0), put("WAVE", 4);
  put("fmt ", 4), u32(16), u16(fmt), u16(ch), u32(rate), u32(rate), u16(1), u16(bits);
  put("LIST", 4), u32(5), put("abcde\0", 6);  // tamanho ímpar: 1 byte de enchimento
  put("data", 4), u32(80000);
  return n;
}

static void test_wav_header() {
  uint8_t b[96];
  Wav w;
  size_t n = wav(b, 1, 1, 16000, 8);
  TEST_ASSERT_TRUE(parseWav(b, n, w));
  TEST_ASSERT_EQUAL_UINT32(16000, w.rate);
  TEST_ASSERT_EQUAL_UINT32(n, w.dataOffset);
  TEST_ASSERT_EQUAL_UINT32(80000, w.dataBytes);
  TEST_ASSERT_FALSE(parseWav(b, wav(b, 1, 2, 16000, 8), w));   // estéreo
  TEST_ASSERT_FALSE(parseWav(b, wav(b, 1, 1, 44100, 8), w));   // taxa alta
  TEST_ASSERT_FALSE(parseWav(b, wav(b, 1, 1, 16000, 16), w));  // 16 bits
  TEST_ASSERT_FALSE(parseWav(b, 20, w));                        // cortado
  TEST_ASSERT_FALSE(parseWav(reinterpret_cast<const uint8_t*>("RIFF....AVI LIST"), 16, w));
}

// Bloco com tamanho perto de 4 GiB: no size_t de 32 bits do ESP32, 8 + len (+1) dava a volta e o índice parava
// (0xFFFFFFF8, 0xFFFFFFF7) ou voltava (0xFFFFFFF0): laço sem fim no boot (watchdog). Agora é "cortado".
static void test_wav_huge_chunk_length_ends_the_scan() {
  const uint32_t lens[] = {0xFFFFFFF8u, 0xFFFFFFF7u, 0xFFFFFFF0u, 0xFFFFFFFFu};
  for (uint32_t len : lens) {
    uint8_t b[96];
    size_t n = wav(b, 1, 1, 16000, 8);
    std::memcpy(b + 36, "JUNK", 4);  // o LIST (logo depois do fmt) vira o bloco hostil; o data continua atrás
    std::memcpy(b + 40, &len, 4);
    Wav w;
    TEST_ASSERT_FALSE(parseWav(b, n, w));
  }
}

static void test_gain_and_square_stay_around_midscale() {
  uint8_t b[4] = {0, 128, 255, 192};
  applyGain(b, 4, 128);
  TEST_ASSERT_EQUAL_UINT8(64, b[0]);
  TEST_ASSERT_EQUAL_UINT8(128, b[1]);
  TEST_ASSERT_EQUAL_UINT8(191, b[2]);
  TEST_ASSERT_EQUAL_UINT8(160, b[3]);
  uint8_t sq[32];
  uint32_t ph = 0;
  square(sq, 32, 1000, 256, 16000, ph);  // 16 amostras por período
  int hi = 0;
  for (uint8_t v : sq) hi += v > 128;
  TEST_ASSERT_EQUAL_INT(16, hi);
  TEST_ASSERT_TRUE(sq[0] == 255 || sq[0] == 1);
  square(sq, 8, 0, 256, 16000, ph);
  TEST_ASSERT_EQUAL_UINT8(128, sq[7]);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rare_events_follow_master_switches_and_reading_follows_its_mode);
  RUN_TEST(test_gain_curve_and_strength);
  RUN_TEST(test_wav_header);
  RUN_TEST(test_wav_huge_chunk_length_ends_the_scan);
  RUN_TEST(test_gain_and_square_stay_around_midscale);
  return UNITY_END();
}
