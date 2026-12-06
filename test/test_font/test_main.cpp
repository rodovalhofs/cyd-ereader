#include <unity.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

#include "font/GlyphBlit.h"
#include "font/VlwMetrics.h"
#include "store/FileSystem.h"

using cyd::Status;
using cyd::font::GlyphEntry;
using cyd::font::VlwMetrics;

namespace {
// File falso em memória (não depende de MemFileSystem).
class BytesFile : public cyd::store::File {
 public:
  explicit BytesFile(std::vector<uint8_t> d, bool failRead = false) : d_(std::move(d)), fail_(failRead) {}
  int32_t read(uint8_t* dst, size_t n) override {
    if (fail_) return -1;
    size_t left = d_.size() - pos_;
    size_t k = n < left ? n : left;
    std::memcpy(dst, d_.data() + pos_, k);
    pos_ += k;
    return static_cast<int32_t>(k);
  }
  int32_t write(const uint8_t*, size_t) override { return -1; }
  bool seek(uint32_t p) override {
    if (p > d_.size()) return false;
    pos_ = p;
    return true;
  }
  uint32_t position() const override { return static_cast<uint32_t>(pos_); }
  uint32_t size() const override { return static_cast<uint32_t>(d_.size()); }
  bool flush() override { return true; }

 private:
  std::vector<uint8_t> d_;
  size_t pos_ = 0;
  bool fail_;
};

std::vector<uint8_t> readFixture(const char* path) {
  std::ifstream in(path, std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void put32(std::vector<uint8_t>& v, int32_t x) {
  for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<uint8_t>(static_cast<uint32_t>(x) >> s));
}

// VLW mínimo: glifos {cp, height, width, advance, dY, dX}.
struct G { int32_t cp, h, w, adv, dY, dX; };
std::vector<uint8_t> makeVlw(const std::vector<G>& gs, int32_t ascent = 10, int32_t descent = 3) {
  std::vector<uint8_t> v;
  put32(v, static_cast<int32_t>(gs.size()));
  put32(v, 11);
  put32(v, 12);
  put32(v, 0);
  put32(v, ascent);
  put32(v, descent);
  for (const G& g : gs) {
    put32(v, g.cp); put32(v, g.h); put32(v, g.w); put32(v, g.adv); put32(v, g.dY); put32(v, g.dX); put32(v, 0);
  }
  // Bitmaps (w x h bytes por glifo, como a LovyanGFX os endereça): o conteúdo não importa, o tamanho sim.
  for (const G& g : gs) v.resize(v.size() + size_t(uint8_t(g.w)) * size_t(uint16_t(g.h)), 0);
  return v;
}

alignas(4) uint8_t gTable[400 * sizeof(GlyphEntry)];
const char* kFixture = "test/fixtures/unit/font/teste-16.vlw";
}  // namespace

void setUp() {}
void tearDown() {}

// ---- GlyphBlit (desenho rápido da página de leitura) ----

void test_vlw_glyph_header_reads_big_endian_fields() {
  const auto v = makeVlw({{'A', 12, 9, 10, 11, -1}, {'B', 7, 5, 6, 7, 2}});
  cyd::font::VlwGlyph g{};
  TEST_ASSERT_TRUE(cyd::font::vlwGlyphHeader(v.data(), uint32_t(v.size()), 1, g));
  TEST_ASSERT_EQUAL_UINT32('B', g.cp);
  TEST_ASSERT_EQUAL_INT32(7, g.height);
  TEST_ASSERT_EQUAL_INT32(5, g.width);
  TEST_ASSERT_EQUAL_INT32(6, g.advance);
  TEST_ASSERT_EQUAL_INT32(7, g.dY);
  TEST_ASSERT_EQUAL_INT32(2, g.dX);
  TEST_ASSERT_TRUE(cyd::font::vlwGlyphHeader(v.data(), uint32_t(v.size()), 0, g));
  TEST_ASSERT_EQUAL_INT32(-1, g.dX);
  TEST_ASSERT_FALSE(cyd::font::vlwGlyphHeader(v.data(), 24 + 28 + 10, 1, g));  // tabela cortada
}

void test_blend_lut_matches_lovyangfx_formula() {
  uint16_t lut[256];
  // Preto sobre branco (claro) e o inverso (escuro), sem troca de bytes.
  cyd::font::buildBlendLut565(0x0000, 0xFFFF, lut, false);
  TEST_ASSERT_EQUAL_HEX16(0x0000, lut[255]);
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, lut[0]);  // p = 1: (0 + 255 * 256) >> 8 = 255
  // alfa 128: p = 129, canal = 255 * 128 >> 8 = 127 -> r5 15, g6 31, b5 15
  TEST_ASSERT_EQUAL_HEX16(uint16_t((15 << 11) | (31 << 5) | 15), lut[128]);
  cyd::font::buildBlendLut565(0xFFFF, 0x0000, lut, false);
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, lut[255]);
  for (int a = 1; a < 255; ++a) TEST_ASSERT_TRUE((lut[a] >> 11) >= (lut[a - 1] >> 11));  // monotônico
  // Troca de bytes (sprite de 16 bits da LovyanGFX).
  uint16_t sw[256];
  cyd::font::buildBlendLut565(0x1234, 0xABCD, sw, true);
  cyd::font::buildBlendLut565(0x1234, 0xABCD, lut, false);
  for (int a = 0; a < 256; ++a) TEST_ASSERT_EQUAL_HEX16(uint16_t((lut[a] >> 8) | (lut[a] << 8)), sw[a]);
}

void test_blit_alpha8_clips_and_skips_zero_alpha() {
  uint16_t lut[256];
  for (int i = 0; i < 256; ++i) lut[i] = uint16_t(1000 + i);
  const uint8_t a[2 * 3] = {0, 10, 255,  //
                            20, 0, 30};
  uint16_t dst[4 * 3];
  for (auto& p : dst) p = 7;
  cyd::font::blitAlpha8(dst, 4, 3, 1, 1, a, 3, 2, lut);
  const uint16_t expect[4 * 3] = {7, 7, 7, 7,  //
                                  7, 7, 1010, 1255,  //
                                  7, 1020, 7, 1030};
  TEST_ASSERT_EQUAL_HEX16_ARRAY(expect, dst, 12);
  // Recorte: canto fora pela esquerda/topo e pela direita/baixo.
  for (auto& p : dst) p = 7;
  cyd::font::blitAlpha8(dst, 4, 3, -2, -1, a, 3, 2, lut);  // só a coluna 2 da linha 1 cai em (0, 0)
  TEST_ASSERT_EQUAL_HEX16(1030, dst[0]);
  for (int i = 1; i < 12; ++i) TEST_ASSERT_EQUAL_HEX16(7, dst[i]);
  for (auto& p : dst) p = 7;
  cyd::font::blitAlpha8(dst, 4, 3, 3, 2, a, 3, 2, lut);  // só (0, 0) do glifo, que tem alfa 0
  for (int i = 0; i < 12; ++i) TEST_ASSERT_EQUAL_HEX16(7, dst[i]);
  cyd::font::blitAlpha8(dst, 4, 3, 10, 10, a, 3, 2, lut);  // inteiro fora: nada
  for (int i = 0; i < 12; ++i) TEST_ASSERT_EQUAL_HEX16(7, dst[i]);
}

// Fase 2c: negrito sintético (engorda 1 px: max(alfa[c], alfa[c-1])) e itálico sintético (linhas acima da base
// andam para a direita). Sem estilo, igual ao blitAlpha8.
void test_blit_styled_bold_italic() {
  uint16_t lut[256];
  for (int i = 0; i < 256; ++i) lut[i] = uint16_t(1000 + i);
  const uint8_t a[2 * 3] = {0, 10, 255,  //
                            20, 0, 30};
  uint16_t plain[6 * 4], styled[6 * 4];
  for (auto& p : plain) p = 7;
  for (auto& p : styled) p = 7;
  cyd::font::blitAlpha8(plain, 6, 4, 1, 1, a, 3, 2, lut);
  cyd::font::blitAlpha8Styled(styled, 6, 4, 1, 1, a, 3, 2, lut, false, false, 2);
  TEST_ASSERT_EQUAL_HEX16_ARRAY(plain, styled, 24);
  // Negrito: linha 0 = {0, 10, 255, 255}, linha 1 = {20, 20, 30, 30}.
  for (auto& p : styled) p = 7;
  cyd::font::blitAlpha8Styled(styled, 6, 4, 1, 1, a, 3, 2, lut, true, false, 2);
  const uint16_t bold[6 * 4] = {7, 7,    7,    7,    7,    7,  //
                                7, 7,    1010, 1255, 1255, 7,  //
                                7, 1020, 1020, 1030, 1030, 7,  //
                                7, 7,    7,    7,    7,    7};
  TEST_ASSERT_EQUAL_HEX16_ARRAY(bold, styled, 24);
  // Itálico com a base na linha 2 do bitmap (abaixo dele): deslocamentos floor((2-0)/4) = 0 e floor(1/4) = 0;
  // com base 8: linha 0 anda 2, linha 1 anda 1.
  for (auto& p : styled) p = 7;
  cyd::font::blitAlpha8Styled(styled, 6, 4, 1, 1, a, 3, 2, lut, false, true, 8);
  const uint16_t ital[6 * 4] = {7, 7, 7,    7,    7,    7,     //
                                7, 7, 7,    7,    1010, 1255,  //
                                7, 7, 1020, 7,    1030, 7,     //
                                7, 7, 7,    7,    7,    7};
  TEST_ASSERT_EQUAL_HEX16_ARRAY(ital, styled, 24);
  // Recorte nas bordas sem escrever fora do buffer.
  for (auto& p : styled) p = 7;
  cyd::font::blitAlpha8Styled(styled, 6, 4, 4, 3, a, 3, 2, lut, true, true, 8);
  for (int i = 0; i < 18; ++i) TEST_ASSERT_EQUAL_HEX16(7, styled[i]);
}

void test_fixture_glyph_count_and_advances() {
  BytesFile f(readFixture(kFixture));
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
  TEST_ASSERT_EQUAL_UINT32(325, m.glyphCount());  // 326 do RNF-11 menos U+017F, ausente na Literata
  TEST_ASSERT_EQUAL_UINT16(9, m.advance('a'));
  TEST_ASSERT_EQUAL_UINT16(8, m.advance(0xE7));  // ç
  TEST_ASSERT_TRUE(m.has('a'));
  TEST_ASSERT_TRUE(m.has(0xE7));
  TEST_ASSERT_TRUE(m.has(0x2014));
  TEST_ASSERT_TRUE(m.lineHeight() > 16 && m.lineHeight() < 40);
  TEST_ASSERT_TRUE(m.ascent() > 0 && m.ascent() < m.lineHeight());
}

void test_fixture_missing_glyph_uses_substitute() {
  BytesFile f(readFixture(kFixture));
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
  TEST_ASSERT_FALSE(m.has(0x4E2D));
  TEST_ASSERT_FALSE(m.has(0x17F));
  TEST_ASSERT_FALSE(m.has(0x1F600));
  // U+FFFD não está no conjunto do RNF-11; o substituto é '?'.
  TEST_ASSERT_EQUAL_UINT16(m.advance('?'), m.advance(0x4E2D));
  TEST_ASSERT_EQUAL_UINT16(m.advance('?'), m.advance(0x1F600));
}

void test_substitute_prefers_fffd_then_question_then_space() {
  VlwMetrics m;
  {
    BytesFile f(makeVlw({{0x20, 0, 0, 4, 0, 0}, {'?', 5, 5, 6, 5, 0}, {0xFFFD, 5, 5, 7, 5, 0}}));
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
    TEST_ASSERT_EQUAL_UINT16(7, m.advance('x'));
  }
  {
    BytesFile f(makeVlw({{0x20, 0, 0, 4, 0, 0}, {'?', 5, 5, 6, 5, 0}}));
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
    TEST_ASSERT_EQUAL_UINT16(6, m.advance('x'));
  }
  {
    BytesFile f(makeVlw({{0x20, 0, 0, 4, 0, 0}, {'a', 5, 5, 9, 5, 0}}));
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
    TEST_ASSERT_EQUAL_UINT16(4, m.advance('x'));
    TEST_ASSERT_EQUAL_UINT16(9, m.advance('a'));
  }
}

void test_binary_search_finds_first_middle_last() {
  std::vector<G> gs;
  for (int i = 0; i < 101; ++i) gs.push_back({0x100 + i * 3, 4, 4, 10 + i, 4, 0});
  BytesFile f(makeVlw(gs));
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
  TEST_ASSERT_EQUAL_UINT16(10, m.advance(0x100));
  TEST_ASSERT_EQUAL_UINT16(60, m.advance(0x100 + 50 * 3));
  TEST_ASSERT_EQUAL_UINT16(110, m.advance(0x100 + 100 * 3));
  TEST_ASSERT_FALSE(m.has(0x101));
  TEST_ASSERT_FALSE(m.has(0xFF));
  TEST_ASSERT_FALSE(m.has(0x100 + 301));
}

void test_truncated_header_is_corrupt() {
  VlwMetrics m;
  for (size_t n : {size_t(0), size_t(10), size_t(23)}) {
    std::vector<uint8_t> full = makeVlw({{'a', 5, 5, 9, 5, 0}});
    full.resize(n);
    BytesFile f(full);
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(m.load(f, gTable, sizeof gTable)));
  }
}

void test_truncated_glyph_table_is_corrupt() {
  std::vector<uint8_t> v = makeVlw({{'a', 5, 5, 9, 5, 0}, {'b', 5, 5, 9, 5, 0}});
  v.resize(24 + 28 + 10);
  BytesFile f(v);
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(m.load(f, gTable, sizeof gTable)));
}

void test_truncated_bitmaps_are_corrupt() {
  // A LovyanGFX lê os bitmaps em 24 + 28*glifos + soma(w*h) sem conferir o tamanho: um arquivo truncado
  // na RAM vira leitura fora do buffer. O VlwMetrics recusa antes.
  std::vector<uint8_t> v = readFixture(kFixture);
  const size_t full = v.size();
  VlwMetrics m;
  for (size_t cut : {size_t(1), size_t(100), full - (24 + 28 * 325)}) {
    std::vector<uint8_t> t(v.begin(), v.end() - static_cast<std::ptrdiff_t>(cut));
    BytesFile f(t);
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(m.load(f, gTable, sizeof gTable)));
    TEST_ASSERT_EQUAL_UINT32(0, m.glyphCount());
  }
}

void test_bitmap_size_uses_loader_field_widths() {
  // Largura truncada a 8 bits e altura a 16 bits, como VLWfont::loadFont: w = 0x105 -> 5.
  std::vector<uint8_t> v = makeVlw({{'a', 3, 0x105, 9, 3, 0}});
  TEST_ASSERT_EQUAL_size_t(24 + 28 + 15, v.size());
  BytesFile ok(v);
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(ok, gTable, sizeof gTable)));
  v.pop_back();
  BytesFile shortF(v);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(m.load(shortF, gTable, sizeof gTable)));
}

void test_zero_glyphs_and_unsorted_table_are_corrupt() {
  VlwMetrics m;
  BytesFile empty(makeVlw({}));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(m.load(empty, gTable, sizeof gTable)));
  BytesFile unsorted(makeVlw({{'b', 5, 5, 9, 5, 0}, {'a', 5, 5, 9, 5, 0}}));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(m.load(unsorted, gTable, sizeof gTable)));
  TEST_ASSERT_EQUAL_UINT32(0, m.glyphCount());
}

void test_small_table_is_no_memory() {
  BytesFile f(readFixture(kFixture));
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::NoMemory), static_cast<int>(m.load(f, gTable, 100 * sizeof(GlyphEntry))));
}

void test_read_error_is_io_error() {
  BytesFile f(makeVlw({{'a', 5, 5, 9, 5, 0}}), /*failRead=*/true);
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError), static_cast<int>(m.load(f, gTable, sizeof gTable)));
}

void test_line_metrics_follow_loader_rule() {
  // Glifos > 0xFF ou 0x21..0x9F ampliam ascent/descent (como VLWfont::loadFont); 'a' (0x61) conta,
  // 'é' (0xE9) não. ascent do cabeçalho = 10, descent = 3.
  BytesFile f(makeVlw({{'a', 14, 5, 9, 12, 0}, {0xE9, 30, 5, 9, 25, 0}}));
  VlwMetrics m;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(m.load(f, gTable, sizeof gTable)));
  TEST_ASSERT_EQUAL_UINT16(12, m.ascent());     // max(10, 12)
  TEST_ASSERT_EQUAL_UINT16(3, m.lineHeight() - m.ascent());  // max(3, 14-12)
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_vlw_glyph_header_reads_big_endian_fields);
  RUN_TEST(test_blend_lut_matches_lovyangfx_formula);
  RUN_TEST(test_blit_alpha8_clips_and_skips_zero_alpha);
  RUN_TEST(test_blit_styled_bold_italic);
  RUN_TEST(test_fixture_glyph_count_and_advances);
  RUN_TEST(test_fixture_missing_glyph_uses_substitute);
  RUN_TEST(test_substitute_prefers_fffd_then_question_then_space);
  RUN_TEST(test_binary_search_finds_first_middle_last);
  RUN_TEST(test_truncated_header_is_corrupt);
  RUN_TEST(test_truncated_glyph_table_is_corrupt);
  RUN_TEST(test_truncated_bitmaps_are_corrupt);
  RUN_TEST(test_bitmap_size_uses_loader_field_widths);
  RUN_TEST(test_zero_glyphs_and_unsorted_table_are_corrupt);
  RUN_TEST(test_small_table_is_no_memory);
  RUN_TEST(test_read_error_is_io_error);
  RUN_TEST(test_line_metrics_follow_loader_rule);
  return UNITY_END();
}
