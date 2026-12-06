// test_layout — §16.5 item 5 + ADR-0005 (quebra gulosa, página = janela de linhas, voltar exato).
#include <unity.h>
#include <cstdio>
#include <string>
#include <vector>
#include "../fixtures/unit/layout/FakeFlow.h"
#include "font/VlwMetrics.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"

using cyd::Status;
using cyd::flow::Offset;
using namespace cyd::layout;
using testfake::FakeFlow;
using testfake::PropMetrics;

void setUp() {}
void tearDown() {}

// Monoespaçada 10 px, linha 20 px. Largura útil = width - margens.
static cyd::font::FixedMetrics kMono(10, 20, 15);
static NoHyphenation kNoHyph;

static Params params(uint16_t contentW, uint16_t contentH = 200) {
  Params p{};
  p.marginL = 5;
  p.marginR = 7;
  p.marginT = 3;
  p.marginB = 4;
  p.width = static_cast<uint16_t>(contentW + p.marginL + p.marginR);
  p.height = static_cast<uint16_t>(contentH + p.marginT + p.marginB);
  p.lineSpacingPct = 100;
  p.indentPx = 0;
  p.paragraphGapPx = 0;
  p.justify = false;
  return p;
}

// Texto de cada linha (como o renderer desenharia: sem espaços das pontas, sem BlockEnd).
static std::string lineText(const std::string& src, const Line& l) {
  std::string t = src.substr(l.start, l.end - l.start);
  while (!t.empty() && (t.back() == ' ' || t.back() == '\n')) t.pop_back();
  size_t i = 0;
  while (i < t.size() && t[i] == ' ') ++i;
  return t.substr(i);
}

// Todas as linhas canônicas do texto, encadeando nextLine desde o início (ADR-0005 §3).
static std::vector<Line> allLines(FakeFlow& f, const cyd::font::FontMetrics& fm, const Params& p,
                                  const Hyphenator& h = kNoHyph) {
  std::vector<Line> v;
  Offset cur = 0;
  bool fob = true;
  for (;;) {
    Line l{};
    Status st = nextLine(f, fm, p, h, cur, fob, l);
    if (st == Status::End) break;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(st));
    TEST_ASSERT_TRUE_MESSAGE(l.end > cur, "nextLine precisa progredir");
    v.push_back(l);
    cur = l.end;
    fob = l.lastOfBlock;
  }
  return v;
}

static std::vector<std::string> texts(const std::string& src, const std::vector<Line>& ls) {
  std::vector<std::string> out;
  for (const Line& l : ls) out.push_back(lineText(src, l));
  return out;
}

static void assertLines(const std::vector<std::string>& expected, const std::vector<std::string>& got) {
  TEST_ASSERT_EQUAL_UINT32(expected.size(), got.size());
  for (size_t i = 0; i < expected.size(); ++i) TEST_ASSERT_EQUAL_STRING(expected[i].c_str(), got[i].c_str());
}


// Confere que todas as linhas da página cabem na altura útil e que y segue a regra de espaçamento.
struct VGeomCheck {
  const Params& p;
  const cyd::font::FontMetrics& fm;
  void assertFits(const Page& pg) const {
    const uint32_t bottom = p.height - p.marginB;
    const uint32_t adv = fm.lineHeight() * p.lineSpacingPct / 100u;
    TEST_ASSERT_TRUE(pg.count >= 1 && pg.count <= kMaxLines);
    TEST_ASSERT_EQUAL_UINT16(p.marginT, pg.lines[0].y);
    for (uint8_t i = 0; i < pg.count; ++i) {
      if (i > 0) {
        TEST_ASSERT_EQUAL_UINT32(pg.lines[i - 1].end, pg.lines[i].start);
        TEST_ASSERT_EQUAL_UINT16(pg.lines[i - 1].y + adv + (pg.lines[i].firstOfBlock ? p.paragraphGapPx : 0), pg.lines[i].y);
        TEST_ASSERT_TRUE_MESSAGE(pg.lines[i].y + fm.lineHeight() <= bottom, "linha passa da altura útil");
      }
    }
    TEST_ASSERT_EQUAL_UINT32(pg.lines[0].start, pg.start);
    TEST_ASSERT_EQUAL_UINT32(pg.lines[pg.count - 1].end, pg.end);
  }
};

// ---------- nextLine ----------

static void test_greedy_breaks_between_words() {
  // 10 colunas de 10 px.
  const std::string s = "o rato roeu a roupa do rei";
  FakeFlow f(s);
  auto ls = allLines(f, kMono, params(100));
  assertLines({"o rato", "roeu a", "roupa do", "rei"}, texts(s, ls));
  // Linha termina depois dos espaços: o fim de uma é o início da outra.
  TEST_ASSERT_EQUAL_UINT32(7, ls[0].end);
  TEST_ASSERT_EQUAL_UINT32(60, ls[0].width);
  TEST_ASSERT_EQUAL_UINT8(1, ls[0].spaces);
  TEST_ASSERT_FALSE(ls[0].lastOfBlock);
  TEST_ASSERT_TRUE(ls[3].lastOfBlock);
  TEST_ASSERT_EQUAL_UINT32(s.size(), ls[3].end);
}

static void test_word_that_exactly_fills_line_fits() {
  const std::string s = "abcdefghij klm";
  FakeFlow f(s);
  auto ls = allLines(f, kMono, params(100));
  assertLines({"abcdefghij", "klm"}, texts(s, ls));
  TEST_ASSERT_EQUAL_UINT16(100, ls[0].width);
}

static void test_word_longer_than_line_is_hard_cut() {
  const std::string s = "ab abcdefghijklmnopqrstuvwxy z";
  FakeFlow f(s);
  auto ls = allLines(f, kMono, params(100));
  // RF-06: só corta a palavra se ela for maior que a linha — e ela começa numa linha nova.
  assertLines({"ab", "abcdefghij", "klmnopqrst", "uvwxy z"}, texts(s, ls));
  for (const Line& l : ls) TEST_ASSERT_TRUE(l.width <= 100);
  TEST_ASSERT_FALSE(ls[1].hyphenated);
}

static void test_block_end_closes_line_and_next_line_opens_block() {
  const std::string s = "um dois\ntres\n\nquatro";
  {
    FakeFlow f(s, FakeFlow::Mode::Raw);  // fluxo que emite o parágrafo vazio
    auto ls = allLines(f, kMono, params(100));
    assertLines({"um dois", "tres", "", "quatro"}, texts(s, ls));
    TEST_ASSERT_TRUE(ls[0].firstOfBlock && ls[0].lastOfBlock);
    TEST_ASSERT_TRUE(ls[1].firstOfBlock && ls[1].lastOfBlock);
    TEST_ASSERT_TRUE(ls[2].firstOfBlock && ls[2].lastOfBlock);  // parágrafo vazio = linha vazia
    TEST_ASSERT_EQUAL_UINT16(0, ls[2].width);
    TEST_ASSERT_EQUAL_UINT32(8, ls[0].end);  // consome o BlockEnd
  }
  {
    FakeFlow f(s);  // como o TxtFlow: bloco vazio não gera item
    auto ls = allLines(f, kMono, params(100));
    assertLines({"um dois", "tres", "quatro"}, texts(s, ls));
    TEST_ASSERT_EQUAL_UINT32(14, ls[1].end);  // fim normalizado = início de "quatro"
    TEST_ASSERT_EQUAL_UINT32(14, ls[2].start);
    TEST_ASSERT_TRUE(ls[2].firstOfBlock);
  }
}

static void test_line_offsets_are_normalized() {
  // Linhas em branco e espaços no começo do bloco: o início da linha é o mesmo vindo do encadeamento,
  // de blockStartAtOrBefore (via lineStartContaining) ou de pageForward em qualquer deslocamento do vão.
  const std::string s = "abc\n\n\n   def ghi";
  FakeFlow f(s);
  Params p = params(100);
  p.indentPx = 20;
  auto ls = allLines(f, kMono, p);
  assertLines({"abc", "def ghi"}, texts(s, ls));
  TEST_ASSERT_EQUAL_UINT32(9, ls[0].end);
  TEST_ASSERT_EQUAL_UINT32(9, ls[1].start);
  for (Offset pos = 3; pos <= 9; ++pos) {
    Offset got = 0;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, kMono, p, kNoHyph, pos, got)));
    TEST_ASSERT_EQUAL_UINT32(pos == 3 ? 0 : 9, got);  // o '\n' de "abc" pertence a ela
    if (pos >= 4) {
      Page pg{};
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, pos, pg)));
      TEST_ASSERT_EQUAL_UINT32(9, pg.start);
      TEST_ASSERT_TRUE(pg.lines[0].firstOfBlock);  // recuo, mesmo começando no meio dos espaços
    }
  }
  bool sb = false;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(startsBlock(f, 9, sb)));
  TEST_ASSERT_TRUE(sb);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(startsBlock(f, 13, sb)));
  TEST_ASSERT_FALSE(sb);
  Page back{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, 9, back)));
  TEST_ASSERT_EQUAL_UINT32(0, back.start);
  TEST_ASSERT_EQUAL_UINT32(9, back.end);
  TEST_ASSERT_EQUAL_UINT8(1, back.count);
  // Posição salva no espaço em branco do fim do arquivo -> última linha (não "nada").
  const std::string t = "abc def\n  \n ";
  FakeFlow g(t);
  Offset got = 99;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                    static_cast<int>(lineStartContaining(g, kMono, p, kNoHyph, static_cast<Offset>(t.size() - 1), got)));
  TEST_ASSERT_EQUAL_UINT32(0, got);
}

static void test_indent_only_on_first_line_of_block() {
  // 100 px úteis, recuo 30: a 1ª linha do bloco tem 70 px.
  const std::string s = "abc defg hij\nklmnop qr";
  FakeFlow f(s);
  Params p = params(100);
  p.indentPx = 30;
  auto ls = allLines(f, kMono, p);
  assertLines({"abc", "defg hij", "klmnop", "qr"}, texts(s, ls));
  TEST_ASSERT_TRUE(ls[0].firstOfBlock);
  TEST_ASSERT_FALSE(ls[1].firstOfBlock);
  TEST_ASSERT_TRUE(ls[2].firstOfBlock);
  for (const Line& l : ls) TEST_ASSERT_TRUE((l.firstOfBlock ? 30 : 0) + l.width <= 100);
}

static void test_spaces_count_inner_gaps_only() {
  const std::string s = "a  b c   dddddddddd";
  {
    FakeFlow f(s, FakeFlow::Mode::Raw);  // cada espaço é um item
    auto ls = allLines(f, kMono, params(100));
    assertLines({"a  b c", "dddddddddd"}, texts(s, ls));
    TEST_ASSERT_EQUAL_UINT8(3, ls[0].spaces);   // dois entre a/b, um entre b/c; os 3 finais não contam
    TEST_ASSERT_EQUAL_UINT16(60, ls[0].width);  // "a  b c" sem os espaços finais
    TEST_ASSERT_EQUAL_UINT32(9, ls[0].end);     // o "d" ainda caberia no 10º px, mas a palavra não
  }
  {
    FakeFlow f(s);  // como o TxtFlow: espaços repetidos viram um
    auto ls = allLines(f, kMono, params(100));
    TEST_ASSERT_EQUAL_UINT32(2, ls.size());
    TEST_ASSERT_EQUAL_UINT8(2, ls[0].spaces);
    TEST_ASSERT_EQUAL_UINT16(50, ls[0].width);
    TEST_ASSERT_EQUAL_UINT32(9, ls[0].end);
  }
}

static void test_proportional_widths_with_accents_and_wide_glyphs() {
  // PropMetrics: minúsculas 6, espaço 4, acentuados 7, glifo largo 16. Largura 40.
  // "ação" = 6+7+7+6 = 26; "ação é" = 26+4+7 = 37; + " x" (4+6) = 47 > 40.
  const std::string s = "a\xC3\xA7\xC3\xA3o \xC3\xA9 x \xE3\x81\x82\xE3\x81\x82\xE3\x81\x82";
  FakeFlow f(s);
  PropMetrics pm;
  auto ls = allLines(f, pm, params(40));
  assertLines({"a\xC3\xA7\xC3\xA3o \xC3\xA9", "x", "\xE3\x81\x82\xE3\x81\x82", "\xE3\x81\x82"}, texts(s, ls));
  TEST_ASSERT_EQUAL_UINT16(37, ls[0].width);
  TEST_ASSERT_EQUAL_UINT16(32, ls[2].width);
}

static void test_soft_hyphen_has_zero_width() {
  // "ab­cd" com hífen suave: largura 4 chars = 40 (o U+00AD não conta).
  const std::string s = "ab\xC2\xAD" "cdefghij";
  FakeFlow f(s);
  auto ls = allLines(f, kMono, params(100));
  TEST_ASSERT_EQUAL_UINT32(1, ls.size());
  TEST_ASSERT_EQUAL_UINT16(100, ls[0].width);
}

// Hifenizador de teste: permite quebrar depois de cada 3º caractere.
class EveryThird : public Hyphenator {
 public:
  uint8_t breaks(const char32_t*, uint8_t len, uint8_t* out, uint8_t max) const override {
    uint8_t n = 0;
    for (uint8_t i = 3; i < len && n < max; i += 3) out[n++] = i;
    return n;
  }
};

static void test_hyphenator_break_points_are_used() {
  // Largura 100 (10 col.). "ab cdefghijkl": "ab " + "cdefgh" + "-" = 2+1+6+1 = 10 col. → cabe.
  const std::string s = "ab cdefghijkl";
  FakeFlow f(s);
  EveryThird h;
  auto ls = allLines(f, kMono, params(100), h);
  assertLines({"ab cdefgh", "ijkl"}, texts(s, ls));
  TEST_ASSERT_TRUE(ls[0].hyphenated);
  TEST_ASSERT_EQUAL_UINT16(100, ls[0].width);  // inclui o '-' acrescentado
  TEST_ASSERT_EQUAL_UINT8(1, ls[0].spaces);
  TEST_ASSERT_FALSE(ls[1].hyphenated);
}

static void test_next_line_at_end_returns_end() {
  FakeFlow f("abc");
  Line l{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::End),
                    static_cast<int>(nextLine(f, kMono, params(100), kNoHyph, 3, false, l)));
  FakeFlow empty("");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::End),
                    static_cast<int>(nextLine(empty, kMono, params(100), kNoHyph, 0, true, l)));
}

static void test_io_error_is_reported() {
  FakeFlow f("abc def ghi");
  f.failFrom(5);
  Line l{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError),
                    static_cast<int>(nextLine(f, kMono, params(200), kNoHyph, 0, true, l)));
}


// ---------- páginas ----------

static std::string numberedWords(int n) {
  std::string s;
  for (int i = 0; i < n; ++i) {
    if (i) s += ' ';
    s += "w" + std::to_string(i);
  }
  return s;
}

static void test_page_respects_height_and_bottom_margin() {
  // Linha 20 px; área útil 100 px - 30 de margem de baixo = 70 px -> 3 linhas (y = 0, 20, 40; a 4ª iria até 80).
  const std::string s = "aaaa bbbb cccc dddd eeee ffff";
  FakeFlow f(s);
  Params p = params(40, 100);
  p.marginB = static_cast<uint16_t>(p.marginB + 30);
  Page pg{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, 0, pg)));
  TEST_ASSERT_EQUAL_UINT8(3, pg.count);
  TEST_ASSERT_EQUAL_UINT16(3, pg.lines[0].y);  // marginT
  TEST_ASSERT_EQUAL_UINT16(23, pg.lines[1].y);
  TEST_ASSERT_EQUAL_UINT16(43, pg.lines[2].y);
  TEST_ASSERT_EQUAL_UINT32(pg.lines[2].end, pg.end);
  TEST_ASSERT_TRUE(pg.atStart);
  TEST_ASSERT_FALSE(pg.atEnd);
  for (uint8_t i = 0; i < pg.count; ++i) TEST_ASSERT_TRUE(pg.lines[i].y + 20 <= p.height - p.marginB);
}

static void test_page_line_spacing_and_paragraph_gap() {
  // Entrelinha 150% (30 px), espaço de parágrafo 10 px, altura útil 100.
  // y: 0, 30 (+10 se abre bloco)... "aa\nbb cc": linha 0 "aa", linha 1 "bb" abre bloco -> y=40,
  // linha 2 "cc" -> y=70; 70+20 = 90 <= 100 cabe; uma 4ª linha iria a 100+20 -> não cabe.
  const std::string s = "aa\nbbbb cccc dddd";
  FakeFlow f(s);
  Params p = params(40, 100);
  p.lineSpacingPct = 150;
  p.paragraphGapPx = 10;
  Page pg{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, 0, pg)));
  TEST_ASSERT_EQUAL_UINT8(3, pg.count);
  TEST_ASSERT_EQUAL_UINT16(3 + 0, pg.lines[0].y);
  TEST_ASSERT_EQUAL_UINT16(3 + 40, pg.lines[1].y);
  TEST_ASSERT_EQUAL_UINT16(3 + 70, pg.lines[2].y);
  // Na página seguinte, a 1ª linha não leva o espaço de parágrafo.
  Page pg2{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, pg.end, pg2)));
  TEST_ASSERT_EQUAL_UINT16(3, pg2.lines[0].y);
  TEST_ASSERT_TRUE(pg2.atEnd);
}

static void test_page_is_capped_at_max_lines() {
  const std::string s = numberedWords(200);
  FakeFlow f(s);
  Params p = params(30, 2000);  // altura sobra: limita kMaxLines
  Page pg{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, 0, pg)));
  TEST_ASSERT_EQUAL_UINT8(kMaxLines, pg.count);
  TEST_ASSERT_FALSE(pg.atEnd);
}

static void test_page_forward_detects_block_start_for_indent() {
  const std::string s = "aaaa bbbb\ncccc dddd";
  FakeFlow f(s);
  Params p = params(40, 100);
  p.indentPx = 20;
  Page pg{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, 10, pg)));
  TEST_ASSERT_TRUE(pg.lines[0].firstOfBlock);  // 10 é início de bloco
  TEST_ASSERT_FALSE(pg.atStart);
  TEST_ASSERT_TRUE(pg.atEnd);
  Page tail{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::End), static_cast<int>(pageForward(f, kMono, p, kNoHyph, s.size(), tail)));
  TEST_ASSERT_EQUAL_UINT8(0, tail.count);
}

static void test_page_from_stops_before_stop_offset() {
  const std::string s = numberedWords(30);
  FakeFlow f(s);
  Params p = params(30, 200);
  auto ls = allLines(f, kMono, p);
  Page pg{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                    static_cast<int>(pageFrom(f, kMono, p, kNoHyph, ls[1].start, false, ls[4].start, pg)));
  TEST_ASSERT_EQUAL_UINT8(3, pg.count);
  TEST_ASSERT_EQUAL_UINT32(ls[4].start, pg.end);
  TEST_ASSERT_FALSE(pg.atEnd);
}

static void test_page_backward_ends_exactly_at_end() {
  // 3 linhas por página, linhas uniformes: voltar da página k dá exatamente a página k-1.
  const std::string s = numberedWords(40);
  FakeFlow f(s);
  Params p = params(30, 60);
  std::vector<Offset> starts;
  Offset cur = 0;
  for (;;) {
    Page pg{};
    if (pageForward(f, kMono, p, kNoHyph, cur, pg) != Status::Ok) break;
    starts.push_back(pg.start);
    cur = pg.end;
  }
  TEST_ASSERT_TRUE(starts.size() > 5);
  for (size_t k = 1; k < starts.size(); ++k) {
    Page back{};
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, starts[k], back)));
    TEST_ASSERT_EQUAL_UINT32(starts[k], back.end);
    TEST_ASSERT_EQUAL_UINT32(starts[k - 1], back.start);
    TEST_ASSERT_EQUAL_UINT8(3, back.count);
  }
  Page none{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::End), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, 0, none)));
}

static void test_page_backward_crosses_blocks_and_may_leave_room_at_start() {
  // "a\nb\n" + parágrafo de 6 linhas; página de 4 linhas. Voltar da 5ª linha do parágrafo grande
  // atravessa dois blocos. Voltar de "b" dá a página [0, "b") com uma linha só (sobra espaço — ADR §4).
  const std::string s = "a\nb\nc1 c2 c3 c4 c5 c6";
  FakeFlow f(s);
  Params p = params(20, 80);
  auto ls = allLines(f, kMono, p);
  TEST_ASSERT_EQUAL_UINT32(8, ls.size());
  Page back{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, ls[5].start, back)));
  TEST_ASSERT_EQUAL_UINT32(ls[1].start, back.start);
  TEST_ASSERT_EQUAL_UINT32(ls[5].start, back.end);
  TEST_ASSERT_TRUE(back.lines[0].firstOfBlock);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, ls[1].start, back)));
  TEST_ASSERT_EQUAL_UINT32(0, back.start);
  TEST_ASSERT_EQUAL_UINT8(1, back.count);
  TEST_ASSERT_TRUE(back.atStart);
}

static void test_page_backward_uses_same_gap_rule_as_forward() {
  // Com espaço de parágrafo, a janela para trás pode começar antes do início da página anterior
  // calculada para a frente, mas ainda termina exatamente em `end` e cabe na altura.
  const std::string s = "p1 p1 p1\nq2 q2 q2 q2\nr3\ns4 s4 s4 s4 s4";
  FakeFlow f(s);
  Params p = params(20, 100);
  p.paragraphGapPx = 15;
  auto ls = allLines(f, kMono, p);
  const VGeomCheck chk{p, kMono};
  for (size_t e = 1; e < ls.size(); ++e) {
    Page back{};
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, ls[e].start, back)));
    TEST_ASSERT_EQUAL_UINT32(ls[e].start, back.end);
    chk.assertFits(back);
  }
}

static void test_line_start_containing() {
  const std::string s = "o rato roeu a roupa do rei\nde roma";
  FakeFlow f(s);
  Params p = params(100);
  Offset ls = 99;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, kMono, p, kNoHyph, 10, ls)));
  TEST_ASSERT_EQUAL_UINT32(7, ls);  // "roeu a" começa em 7
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, kMono, p, kNoHyph, 7, ls)));
  TEST_ASSERT_EQUAL_UINT32(7, ls);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, kMono, p, kNoHyph, 26, ls)));
  TEST_ASSERT_EQUAL_UINT32(23, ls);  // o '\n' pertence à linha "rei"
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, kMono, p, kNoHyph, s.size(), ls)));
  TEST_ASSERT_EQUAL_UINT32(27, ls);  // depois do fim -> última linha
  FakeFlow empty("");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::End), static_cast<int>(lineStartContaining(empty, kMono, p, kNoHyph, 0, ls)));
}

// ---------- propriedades (semente fixa) ----------

static uint32_t g_backEarlier = 0;  // quantas vezes a janela para trás começou antes da página da ida

static void test_property_width_invariant_and_canonical_pages() {
  testfake::Rng r(20261205u);
  PropMetrics pm;
  for (int iter = 0; iter < 60; ++iter) {
    const std::string s = testfake::randomText(r, 30 + r.below(250));
    FakeFlow f(s, iter % 2 ? FakeFlow::Mode::Raw : FakeFlow::Mode::TxtLike);
    Params p = params(static_cast<uint16_t>(40 + r.below(200)), static_cast<uint16_t>(40 + r.below(300)));
    p.indentPx = static_cast<uint16_t>(r.below(3) * 12);
    p.paragraphGapPx = static_cast<uint16_t>(r.below(3) * 7);
    p.lineSpacingPct = static_cast<uint8_t>(100 + r.below(4) * 15);
    p.marginB = static_cast<uint16_t>(p.marginB + r.below(2) * 18);
    const uint32_t cw = p.width - p.marginL - p.marginR;
    auto ls = allLines(f, pm, p);
    // RF-06: nenhuma linha passa da largura; linhas encadeadas cobrem o texto todo.
    Offset expect = 0;
    for (const Line& l : ls) {
      TEST_ASSERT_TRUE_MESSAGE(static_cast<uint32_t>((l.firstOfBlock ? p.indentPx : 0) + l.width) <= cw, "linha mais larga que a área");
      TEST_ASSERT_EQUAL_UINT32(expect, l.start);
      expect = l.end;
    }
    TEST_ASSERT_EQUAL_UINT32(s.size(), expect);
    std::vector<Offset> canon;
    for (const Line& l : ls) canon.push_back(l.start);
    auto isCanon = [&](Offset o) {
      for (Offset c : canon) if (c == o) return true;
      return false;
    };
    const VGeomCheck chk{p, pm};
    // Para a frente: páginas encadeadas, só linhas canônicas, cabem na altura.
    std::vector<Offset> starts;
    Offset cur = 0;
    for (;;) {
      Page pg{};
      Status st = pageForward(f, pm, p, kNoHyph, cur, pg);
      if (st == Status::End) break;
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(st));
      for (uint8_t i = 0; i < pg.count; ++i) TEST_ASSERT_TRUE(isCanon(pg.lines[i].start));
      chk.assertFits(pg);
      starts.push_back(pg.start);
      cur = pg.end;
      if (pg.atEnd) break;
    }
    TEST_ASSERT_EQUAL_UINT32(s.size(), cur);
    // Para trás a partir de cada início de página: termina exatamente lá, cabe, é a janela mais longa
    // possível (a linha canônica anterior já não caberia) e, ao avançar de novo, volta ao mesmo início.
    for (size_t k = 1; k < starts.size(); ++k) {
      Page back{};
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, pm, p, kNoHyph, starts[k], back)));
      TEST_ASSERT_EQUAL_UINT32(starts[k], back.end);
      TEST_ASSERT_TRUE(back.start <= starts[k - 1]);
      if (back.start < starts[k - 1]) ++g_backEarlier;
      for (uint8_t i = 0; i < back.count; ++i) TEST_ASSERT_TRUE(isCanon(back.lines[i].start));
      chk.assertFits(back);
      size_t idx = 0;
      while (canon[idx] != back.start) ++idx;
      if (idx > 0 && back.count < kMaxLines) {
        Page longer{};
        pageFrom(f, pm, p, kNoHyph, canon[idx - 1], ls[idx - 1].firstOfBlock, starts[k], longer);
        TEST_ASSERT_TRUE_MESSAGE(longer.end < starts[k], "havia uma janela mais longa que cabia");
      }
      Page fwd{};
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                        static_cast<int>(pageFrom(f, pm, p, kNoHyph, back.end, back.lines[back.count - 1].lastOfBlock, kNoStop, fwd)));
      TEST_ASSERT_EQUAL_UINT32(starts[k], fwd.start);
      TEST_ASSERT_EQUAL_UINT32(k + 1 < starts.size() ? starts[k + 1] : s.size(), fwd.end);
    }
    // Abrir em qualquer posição dá a linha canônica que a contém.
    for (int q = 0; q < 20 && !s.empty(); ++q) {
      const Offset pos = r.below(static_cast<uint32_t>(s.size()));
      Offset got = 0;
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, pm, p, kNoHyph, pos, got)));
      size_t i = 0;
      while (i + 1 < ls.size() && ls[i].end <= pos) ++i;
      // pos no vão sem item depois do '\n' (espaços/linhas em branco antes do bloco seguinte) -> linha
      // seguinte; vão no fim do texto -> última linha (contrato de lineStartContaining).
      Offset bs = pos;
      while (bs > 0 && s[bs - 1] != '\n') --bs;
      const bool gap = bs > ls[i].start && i + 1 < ls.size();
      TEST_ASSERT_EQUAL_UINT32(gap ? ls[i + 1].start : ls[i].start, got);
    }
  }
  printf("property: backward window started earlier than forward page %u times\n", g_backEarlier);
  TEST_ASSERT_TRUE(g_backEarlier > 0);  // o caso assimétrico (espaço de parágrafo / início do livro) foi exercitado
}

static void test_property_uniform_lines_backward_equals_forward() {
  // Sem espaço de parágrafo e sem recuo, todas as linhas têm a mesma altura: a página para trás a
  // partir de um início de página é exatamente a página anterior para a frente.
  testfake::Rng r(7u);
  PropMetrics pm;
  for (int iter = 0; iter < 40; ++iter) {
    const std::string s = testfake::randomText(r, 50 + r.below(300));
    FakeFlow f(s, iter % 2 ? FakeFlow::Mode::Raw : FakeFlow::Mode::TxtLike);
    Params p = params(static_cast<uint16_t>(50 + r.below(150)), static_cast<uint16_t>(30 + r.below(250)));
    std::vector<Offset> starts;
    Offset cur = 0;
    for (;;) {
      Page pg{};
      if (pageForward(f, pm, p, kNoHyph, cur, pg) != Status::Ok) break;
      starts.push_back(pg.start);
      cur = pg.end;
    }
    for (size_t k = 1; k < starts.size(); ++k) {
      Page back{};
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, pm, p, kNoHyph, starts[k], back)));
      TEST_ASSERT_EQUAL_UINT32(starts[k - 1], back.start);
    }
  }
}

static void test_page_turn_work_is_bounded() {
  // Custo por virada medido em itens lidos do fluxo. Para a frente: ~uma página de itens. Para trás sem
  // histórico: do início do bloco até `end` + a página (no TXT o bloco é limitado pelo corte forçado).
  std::string s = numberedWords(3000);  // ~16 KB num bloco só (pior caso do FakeFlow, sem corte forçado)
  s += "\n" + numberedWords(40);
  FakeFlow f(s);
  Params p = params(200, 300);  // 20 colunas x 15 linhas
  Offset start = 0;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(lineStartContaining(f, kMono, p, kNoHyph, 8000, start)));
  Page pg{};
  f.resetCounters();
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(f, kMono, p, kNoHyph, start, pg)));
  const uint32_t fwdReads = f.reads;
  const uint32_t pageBytes = pg.end - pg.start;
  f.resetCounters();
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageBackward(f, kMono, p, kNoHyph, start, pg)));
  const uint32_t backReads = f.reads;
  printf("work: page=%u B, forward reads=%u, backward reads=%u (end at offset %u of the block)\n", pageBytes,
         fwdReads, backReads, start);
  // Cada linha relê a palavra que não coube (~1,3x com palavras curtas em 20 colunas).
  TEST_ASSERT_TRUE(fwdReads < 2 * pageBytes);
  TEST_ASSERT_TRUE(backReads < 3 * (start + 2 * pageBytes) / 2);
}

// Feito em test/test_integration (TxtFlow real + VlwMetrics real com teste-16.vlw): largura (RF-06),
// avançar N/voltar N exato no conto inteiro, UTF-8/BOM/CRLF/CR/CP1252 com os mesmos textos de linha e
// páginas ida/volta no arquivo sem quebras (corte forçado a cada 4.096 bytes, ADR-0005 §5).
// Pendente (fase posterior): golden com offsets fixos de linha do conto, se o layout se estabilizar.

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_greedy_breaks_between_words);
  RUN_TEST(test_word_that_exactly_fills_line_fits);
  RUN_TEST(test_word_longer_than_line_is_hard_cut);
  RUN_TEST(test_block_end_closes_line_and_next_line_opens_block);
  RUN_TEST(test_line_offsets_are_normalized);
  RUN_TEST(test_indent_only_on_first_line_of_block);
  RUN_TEST(test_spaces_count_inner_gaps_only);
  RUN_TEST(test_proportional_widths_with_accents_and_wide_glyphs);
  RUN_TEST(test_soft_hyphen_has_zero_width);
  RUN_TEST(test_hyphenator_break_points_are_used);
  RUN_TEST(test_next_line_at_end_returns_end);
  RUN_TEST(test_io_error_is_reported);
  RUN_TEST(test_page_respects_height_and_bottom_margin);
  RUN_TEST(test_page_line_spacing_and_paragraph_gap);
  RUN_TEST(test_page_is_capped_at_max_lines);
  RUN_TEST(test_page_forward_detects_block_start_for_indent);
  RUN_TEST(test_page_from_stops_before_stop_offset);
  RUN_TEST(test_page_backward_ends_exactly_at_end);
  RUN_TEST(test_page_backward_crosses_blocks_and_may_leave_room_at_start);
  RUN_TEST(test_page_backward_uses_same_gap_rule_as_forward);
  RUN_TEST(test_line_start_containing);
  RUN_TEST(test_property_width_invariant_and_canonical_pages);
  RUN_TEST(test_property_uniform_lines_backward_equals_forward);
  RUN_TEST(test_page_turn_work_is_bounded);
  return UNITY_END();
}
