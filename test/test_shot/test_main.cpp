// test_shot — codificação da captura de tela pela serial (RLE de linha RGB565, base64, CRC-32).
#include <unity.h>

#include <cstring>
#include <vector>

#include "diag/ShotCodec.h"

using namespace cyd::diag;

void setUp() {}
void tearDown() {}

static std::vector<uint8_t> roundtrip(const std::vector<uint8_t>& px) {
  const size_t n = px.size() / 2;
  std::vector<uint8_t> enc(rleWorstCase(n));
  const size_t len = rleEncodeRow(px.data(), n, enc.data(), enc.size());
  TEST_ASSERT_TRUE(len > 0);
  TEST_ASSERT_TRUE(len <= rleWorstCase(n));
  std::vector<uint8_t> dec(px.size());
  TEST_ASSERT_EQUAL_UINT32(n, rleDecodeRow(enc.data(), len, dec.data(), n));
  return dec;
}

static void test_rle_flat_row_compresses() {
  std::vector<uint8_t> px(240 * 2);
  for (size_t i = 0; i < 240; ++i) {
    px[2 * i] = 0xFF;
    px[2 * i + 1] = 0xDF;
  }
  std::vector<uint8_t> enc(rleWorstCase(240));
  const size_t len = rleEncodeRow(px.data(), 240, enc.data(), enc.size());
  TEST_ASSERT_EQUAL_UINT32(6, len);  // 129 + 111 repetições: 2 blocos de 3 bytes
  TEST_ASSERT_EQUAL_MEMORY(px.data(), roundtrip(px).data(), px.size());
}

static void test_rle_noise_and_mixed_rows_roundtrip() {
  std::vector<uint8_t> px(240 * 2);
  uint32_t seed = 12345;
  for (auto& b : px) {
    seed = seed * 1103515245u + 12345u;
    b = uint8_t(seed >> 16);
  }
  TEST_ASSERT_EQUAL_MEMORY(px.data(), roundtrip(px).data(), px.size());
  // Mistura: literais, repetições curtas (2) e longas.
  for (size_t i = 0; i < 240; ++i) {
    const uint16_t v = i < 10 ? uint16_t(i) : (i < 12 ? 0xAAAA : (i < 200 ? 0x1234 : uint16_t(i * 7)));
    px[2 * i] = uint8_t(v >> 8);
    px[2 * i + 1] = uint8_t(v);
  }
  TEST_ASSERT_EQUAL_MEMORY(px.data(), roundtrip(px).data(), px.size());
}

static void test_rle_reports_small_buffer_and_bad_input() {
  std::vector<uint8_t> px(16 * 2, 0x55);
  uint8_t enc[2];
  TEST_ASSERT_EQUAL_UINT32(0, rleEncodeRow(px.data(), 16, enc, sizeof enc));
  const uint8_t bad[] = {5, 0x00};  // promete 6 literais, traz meio pixel
  uint8_t out[32];
  TEST_ASSERT_EQUAL_UINT32(0, rleDecodeRow(bad, sizeof bad, out, 16));
}

static void test_base64_vectors() {
  char out[16];
  TEST_ASSERT_EQUAL_UINT32(0, base64Encode(reinterpret_cast<const uint8_t*>(""), 0, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
  base64Encode(reinterpret_cast<const uint8_t*>("f"), 1, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("Zg==", out);
  base64Encode(reinterpret_cast<const uint8_t*>("fo"), 2, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("Zm8=", out);
  base64Encode(reinterpret_cast<const uint8_t*>("foobar"), 6, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("Zm9vYmFy", out);
  TEST_ASSERT_EQUAL_UINT32(0, base64Encode(reinterpret_cast<const uint8_t*>("foobar"), 6, out, 8));  // sem NUL
}

static void test_crc32_matches_zlib() {
  // zlib.crc32(b"123456789") = 0xCBF43926 (vetor de verificação do CRC-32).
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32Update(0, reinterpret_cast<const uint8_t*>("123456789"), 9));
  // Encadeado em pedaços dá o mesmo resultado.
  uint32_t c = crc32Update(0, reinterpret_cast<const uint8_t*>("1234"), 4);
  c = crc32Update(c, reinterpret_cast<const uint8_t*>("56789"), 5);
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, c);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rle_flat_row_compresses);
  RUN_TEST(test_rle_noise_and_mixed_rows_roundtrip);
  RUN_TEST(test_rle_reports_small_buffer_and_bad_input);
  RUN_TEST(test_base64_vectors);
  RUN_TEST(test_crc32_matches_zlib);
  return UNITY_END();
}
