// test_pagetext — cache de texto da página (issue #3): decodifica a página UMA vez e desenha as faixas a
// partir dele. Referência independente: o desenho linha a linha direto do fluxo (caminho antigo) e
// posições calculadas à mão com a FixedMetrics.
#include <unity.h>

#include <string>
#include <tuple>
#include <vector>

#include "../fixtures/unit/layout/FakeFlow.h"
#include "font/VlwMetrics.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"
#include "layout/PageText.h"

using cyd::Status;
using namespace cyd::layout;
using testfake::FakeFlow;

void setUp() {}
void tearDown() {}

namespace {
NoHyphenation gNoHyph;

struct Rec : GlyphSink {
  std::vector<std::tuple<uint16_t, int16_t, int16_t>> g;
  void glyph(uint16_t cp, int16_t x, int16_t y, uint8_t) override { g.emplace_back(cp, x, y); }
};

Params params(bool justify) {
  Params p{};
  p.width = 100;
  p.height = 60;
  p.marginL = 5;
  p.marginR = 5;
  p.marginT = 0;
  p.marginB = 0;
  p.footerHeight = 0;
  p.lineSpacingPct = 100;
  p.indentPx = 0;
  p.paragraphGapPx = 0;
  p.justify = justify;
  return p;
}

// Todas as faixas de 0 a height, de bandH em bandH.
void drawAll(const Page& page, const PageText* t, FakeFlow& f, const cyd::font::FontMetrics& fm, const Params& p,
             uint16_t bandH, Rec& out) {
  for (int16_t y0 = 0; y0 < int16_t(p.height); y0 += bandH)
    TEST_ASSERT_EQUAL(int(Status::Ok), int(drawBand(page, t, f, fm, p, y0, bandH, out)));
}
}  // namespace

static void test_justified_positions_worked_example() {
  // Largura útil 90; glifos de 10 px. "aa bb cc dd ee" -> 1ª linha "aa bb cc" (80 px, 2 espaços),
  // sobra 10 px dividida 5+5 entre os 2 espaços. x: a=5,15  b=35+5=40,50  c=70+5=75,85.
  cyd::font::FixedMetrics fm(10, 10, 8);
  FakeFlow f("aa bb cc dd ee\n");
  Params p = params(true);
  Page page;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(pageForward(f, fm, p, gNoHyph, 0, page)));
  static PageText t;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(buildPageText(f, fm, p, page, t)));
  TEST_ASSERT_TRUE(t.matches(page));
  Rec r;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(drawBand(page, &t, f, fm, p, 0, 10, r)));
  const int16_t xs[] = {5, 15, 40, 50, 75, 85};
  const char cs[] = "aabbcc";
  TEST_ASSERT_EQUAL_size_t(6, r.g.size());
  for (size_t i = 0; i < 6; ++i) {
    TEST_ASSERT_EQUAL_UINT16(uint16_t(cs[i]), std::get<0>(r.g[i]));
    TEST_ASSERT_EQUAL_INT16(xs[i], std::get<1>(r.g[i]));
    TEST_ASSERT_EQUAL_INT16(0, std::get<2>(r.g[i]));
  }
}

static void test_cache_matches_streaming_and_reads_once() {
  cyd::font::FixedMetrics fm(7, 12, 9);
  FakeFlow f(
      "Era uma vez   um texto com varias palavras e espacos.\n\nOutro paragrafo, mais curto.\n"
      "Uma palavraenormesemespacosquenaocabenalinha e fim.\n");
  for (bool justify : {false, true}) {
    Params p = params(justify);
    p.indentPx = 12;
    Page page;
    TEST_ASSERT_EQUAL(int(Status::Ok), int(pageForward(f, fm, p, gNoHyph, 0, page)));
    TEST_ASSERT_TRUE(page.count >= 4);
    Rec legacy;
    f.seeks = 0;
    drawAll(page, nullptr, f, fm, p, 7, legacy);  // faixas de 7 px: muitas linhas cruzam duas faixas
    const int legacySeeks = f.seeks;
    TEST_ASSERT_TRUE(legacySeeks > page.count);  // relê linha por faixa (o problema do issue #3)

    static PageText t;
    f.seeks = 0;
    TEST_ASSERT_EQUAL(int(Status::Ok), int(buildPageText(f, fm, p, page, t)));
    TEST_ASSERT_EQUAL_INT(1, f.seeks);  // uma passada só pelo fluxo
    Rec cached;
    f.seeks = 0;
    f.reads = 0;
    drawAll(page, &t, f, fm, p, 7, cached);
    TEST_ASSERT_EQUAL_INT(0, f.seeks);  // as faixas não tocam no fluxo
    TEST_ASSERT_EQUAL_INT(0, f.reads);
    TEST_ASSERT_TRUE(legacy.g == cached.g);
  }
}

static void test_hyphenated_and_replacement_glyphs() {
  // Fonte de teste com poucos glifos: o que falta vira '?' (sem U+FFFD), com o avanço do substituto.
  struct Few : cyd::font::FontMetrics {
    uint16_t advance(char32_t) const override { return 10; }
    bool has(char32_t cp) const override { return cp < 0x80; }
    uint16_t lineHeight() const override { return 10; }
    uint16_t ascent() const override { return 8; }
  } fm;
  struct Every : Hyphenator {  // quebra em qualquer ponto
    uint8_t breaks(const char32_t*, uint8_t len, uint8_t* out, uint8_t cap) const override {
      uint8_t n = 0;
      for (uint8_t k = 1; k < len && n < cap; ++k) out[n++] = k;
      return n;
    }
  } hy;
  FakeFlow f("ab \xC3\xA7" "defghijklmnop\n");
  Params p = params(false);
  Page page;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(pageForward(f, fm, p, hy, 0, page)));
  TEST_ASSERT_TRUE(page.lines[0].hyphenated);
  static PageText t;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(buildPageText(f, fm, p, page, t)));
  Rec legacy, cached;
  drawAll(page, nullptr, f, fm, p, 10, legacy);
  drawAll(page, &t, f, fm, p, 10, cached);
  TEST_ASSERT_TRUE(legacy.g == cached.g);
  // 1ª linha: a b ? d e f g - (o 'ç' vira '?'; hífen no fim).
  TEST_ASSERT_EQUAL_UINT16(uint16_t('?'), std::get<0>(cached.g[2]));
  TEST_ASSERT_EQUAL_INT16(35, std::get<1>(cached.g[2]));
  bool hyphen = false;
  for (auto& g : cached.g)
    if (std::get<0>(g) == '-' && std::get<2>(g) == 0) hyphen = true;
  TEST_ASSERT_TRUE(hyphen);
}

static void test_overflow_falls_back_to_flow() {
  cyd::font::FixedMetrics fm(7, 12, 9);
  FakeFlow f("um dois tres quatro cinco seis sete oito nove dez onze doze treze catorze quinze\n");
  Params p = params(true);
  Page page;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(pageForward(f, fm, p, gNoHyph, 0, page)));
  static PageText t;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(buildPageText(f, fm, p, page, t, 20)));  // cabe só parte
  TEST_ASSERT_TRUE(t.glyphCount <= 20);
  TEST_ASSERT_FALSE(t.lines[page.count - 1].complete);
  Rec legacy, cached;
  drawAll(page, nullptr, f, fm, p, 12, legacy);
  drawAll(page, &t, f, fm, p, 12, cached);
  TEST_ASSERT_TRUE(legacy.g == cached.g);  // as linhas que não couberam vêm do fluxo
}

static void test_stale_cache_is_ignored() {
  cyd::font::FixedMetrics fm(7, 12, 9);
  FakeFlow f("primeira pagina com algum texto\nsegunda parte do texto para outra pagina\n");
  Params p = params(false);
  p.height = 12;  // uma linha por página
  Page a, b;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(pageForward(f, fm, p, gNoHyph, 0, a)));
  TEST_ASSERT_EQUAL(int(Status::Ok), int(pageForward(f, fm, p, gNoHyph, a.end, b)));
  static PageText t;
  TEST_ASSERT_EQUAL(int(Status::Ok), int(buildPageText(f, fm, p, a, t)));
  TEST_ASSERT_FALSE(t.matches(b));
  Rec legacy, cached;
  drawAll(b, nullptr, f, fm, p, 12, legacy);
  drawAll(b, &t, f, fm, p, 12, cached);  // cache de outra página: desenha do fluxo
  TEST_ASSERT_TRUE(legacy.g == cached.g);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_justified_positions_worked_example);
  RUN_TEST(test_cache_matches_streaming_and_reads_once);
  RUN_TEST(test_hyphenated_and_replacement_glyphs);
  RUN_TEST(test_overflow_falls_back_to_flow);
  RUN_TEST(test_stale_cache_is_ignored);
  return UNITY_END();
}
