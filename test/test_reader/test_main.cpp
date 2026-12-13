// test_reader — §16.5 item 6: ReaderSession (RF-07, RF-10), ProgressSaver (RF-08), classifyTap.
#include <unity.h>
#include <string>
#include <vector>
#include "../fixtures/unit/layout/FakeFlow.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"
#include "reader/ProgressSaver.h"
#include "reader/ReaderSession.h"
#include "reader/ResizeAnchor.h"
#include "reader/TapGate.h"
#include "reader/TapZone.h"

using cyd::Status;
using cyd::flow::Offset;
using cyd::reader::Position;
using cyd::reader::ProgressSaver;
using cyd::reader::ReaderSession;
using cyd::reader::TapGate;
using cyd::reader::TapZone;
using cyd::reader::TurnInterval;
using testfake::FakeFlow;
using testfake::PropMetrics;

void setUp() {}
void tearDown() {}

static PropMetrics kFont;
static cyd::layout::NoHyphenation kNoHyph;

static cyd::layout::Params readerParams() {
  cyd::layout::Params p{};
  p.width = 240;
  p.height = 320;
  p.marginL = p.marginR = 10;
  p.marginT = 10;
  p.marginB = 6;
  p.lineSpacingPct = 120;
  p.indentPx = 16;
  p.paragraphGapPx = 6;  // altura das janelas depende da 1ª linha: exercita a assimetria ida/volta
  p.justify = false;
  return p;
}

static std::string bookText(uint32_t seed, uint32_t words) {
  testfake::Rng r(seed);
  return testfake::randomText(r, words);
}

#define ASSERT_STATUS(expected, actual) TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(actual))

// ---------- ReaderSession ----------

static void test_empty_file_is_empty() {
  FakeFlow f("");
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Empty, rs.openAt(0));
  ASSERT_STATUS(Status::Empty, rs.next());
  ASSERT_STATUS(Status::Empty, rs.prev());
}

static void test_permille_zero_on_first_page_and_1000_on_last() {
  FakeFlow f(bookText(1, 1500));
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  TEST_ASSERT_EQUAL_UINT16(0, rs.permille());
  TEST_ASSERT_TRUE(rs.page().atStart);
  ASSERT_STATUS(Status::End, rs.prev());  // 1ª página: prev não muda nada
  TEST_ASSERT_EQUAL_UINT32(0, rs.position().offset);
  int pages = 1;
  uint16_t last = 0;
  while (rs.next() == Status::Ok) {
    ++pages;
    if (!rs.page().atEnd) {
      TEST_ASSERT_TRUE(rs.permille() < 1000);
      TEST_ASSERT_TRUE(rs.permille() >= last);  // cresce com o deslocamento
      last = rs.permille();
    }
  }
  TEST_ASSERT_TRUE(pages > 20);
  TEST_ASSERT_TRUE(rs.page().atEnd);
  TEST_ASSERT_EQUAL_UINT16(1000, rs.permille());
  TEST_ASSERT_EQUAL_UINT32(f.size(), rs.page().end);
  // next na última página: End e a página não muda.
  const Offset lastStart = rs.position().offset;
  ASSERT_STATUS(Status::End, rs.next());
  TEST_ASSERT_EQUAL_UINT32(lastStart, rs.position().offset);
  TEST_ASSERT_EQUAL_UINT16(1000, rs.permille());
}

// Avança n, volta n; os inícios na volta são os mesmos da ida (RF-07).
static void forwardThenBack(ReaderSession& rs, int n) {
  std::vector<Offset> starts{rs.position().offset};
  for (int i = 0; i < n; ++i) {
    ASSERT_STATUS(Status::Ok, rs.next());
    starts.push_back(rs.position().offset);
  }
  for (int i = n - 1; i >= 0; --i) {
    ASSERT_STATUS(Status::Ok, rs.prev());
    TEST_ASSERT_EQUAL_UINT32(starts[static_cast<size_t>(i)], rs.position().offset);
    TEST_ASSERT_EQUAL_UINT32(starts[static_cast<size_t>(i) + 1], rs.page().end);
  }
}

static void test_forward_10_back_10_same_start() {
  FakeFlow f(bookText(2, 2000));
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  forwardThenBack(rs, 10);
  TEST_ASSERT_EQUAL_UINT32(0, rs.position().offset);
}

static void test_forward_10_back_10_after_open_mid_file_without_history() {
  const std::string text = bookText(3, 3000);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(static_cast<Offset>(text.size() / 2)));
  const Offset opened = rs.position().offset;
  forwardThenBack(rs, 10);
  TEST_ASSERT_EQUAL_UINT32(opened, rs.position().offset);
}

static void test_back_10_forward_10_after_open_mid_file_without_history() {
  // Sem histórico: prev usa pageBackward; a volta é contínua (a página anterior termina onde a atual
  // começa) e avançar de novo repete exatamente as mesmas páginas.
  const std::string text = bookText(4, 3000);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(static_cast<Offset>(text.size() / 2)));
  std::vector<Offset> starts{rs.position().offset};
  for (int i = 0; i < 10; ++i) {
    const Offset cur = rs.position().offset;
    ASSERT_STATUS(Status::Ok, rs.prev());
    TEST_ASSERT_EQUAL_UINT32(cur, rs.page().end);
    starts.push_back(rs.position().offset);
  }
  for (int i = 9; i >= 0; --i) {
    ASSERT_STATUS(Status::Ok, rs.next());
    TEST_ASSERT_EQUAL_UINT32(starts[static_cast<size_t>(i)], rs.position().offset);
  }
}

static void test_back_to_start_of_book_then_forward_returns_to_same_page() {
  // Aberto na 3ª linha: a página anterior é curta ([0, início)) e avançar volta à mesma página.
  const std::string text = bookText(5, 800);
  FakeFlow f(text);
  const auto p = readerParams();
  Offset third = 0;
  {
    cyd::layout::Line l{};
    Offset cur = 0;
    bool fob = true;
    for (int i = 0; i < 3; ++i) {
      ASSERT_STATUS(Status::Ok, cyd::layout::nextLine(f, kFont, p, kNoHyph, cur, fob, l));
      cur = l.end;
      fob = l.lastOfBlock;
    }
    third = l.start;
  }
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(third));
  TEST_ASSERT_EQUAL_UINT32(third, rs.position().offset);
  TEST_ASSERT_TRUE(rs.permille() > 0);
  ASSERT_STATUS(Status::Ok, rs.prev());
  TEST_ASSERT_EQUAL_UINT32(0, rs.position().offset);
  TEST_ASSERT_EQUAL_UINT8(2, rs.page().count);
  TEST_ASSERT_EQUAL_UINT16(0, rs.permille());
  ASSERT_STATUS(Status::End, rs.prev());
  ASSERT_STATUS(Status::Ok, rs.next());
  TEST_ASSERT_EQUAL_UINT32(third, rs.position().offset);
}

static void test_long_walk_beyond_history_keeps_continuity() {
  // Mais viradas que o anel (512): depois que o histórico acaba, a volta continua exata na emenda.
  const std::string text = bookText(6, 60000);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(static_cast<Offset>(text.size() / 8)));
  const int n = ReaderSession::kHistory + 9;
  std::vector<Offset> starts{rs.position().offset};
  for (int i = 0; i < n; ++i) {
    ASSERT_STATUS(Status::Ok, rs.next());
    starts.push_back(rs.position().offset);
  }
  for (int i = n - 1; i >= 0; --i) {
    const Offset cur = rs.position().offset;
    ASSERT_STATUS(Status::Ok, rs.prev());
    TEST_ASSERT_EQUAL_UINT32(cur, rs.page().end);
    if (n - i <= ReaderSession::kHistory) TEST_ASSERT_EQUAL_UINT32(starts[static_cast<size_t>(i)], rs.position().offset);
  }
}

static void test_offset_ring_push_pop_bottom_and_overflow() {
  cyd::reader::OffsetRing<4> r;
  TEST_ASSERT_EQUAL_UINT16(0, r.size());
  for (Offset v = 1; v <= 6; ++v) r.push(v);  // cheio: 1 e 2 descartados
  TEST_ASSERT_TRUE(r.full());
  TEST_ASSERT_EQUAL_UINT32(6, r.top());
  TEST_ASSERT_EQUAL_UINT32(3, r.bottom());
  TEST_ASSERT_FALSE(r.pushBottom(99));  // cheio: não cabe embaixo
  r.pop();
  r.pop();
  TEST_ASSERT_EQUAL_UINT32(4, r.top());
  TEST_ASSERT_TRUE(r.pushBottom(2));
  TEST_ASSERT_TRUE(r.pushBottom(1));
  TEST_ASSERT_EQUAL_UINT16(4, r.size());
  const Offset expect[] = {4, 3, 2, 1};
  for (Offset e : expect) {
    TEST_ASSERT_EQUAL_UINT32(e, r.top());
    r.pop();
  }
  TEST_ASSERT_EQUAL_UINT16(0, r.size());
  r.pop();  // vazio: não quebra
  TEST_ASSERT_EQUAL_UINT16(0, r.size());
}

static void test_extend_back_matches_page_backward_after_open() {
  // Aberto no meio (sem histórico): as páginas pré-calculadas por extendBack são exatamente as que o
  // prev() por pageBackward daria, e o prev() passa a usá-las.
  const std::string text = bookText(11, 3000);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession ref(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, ref.openAt(static_cast<Offset>(text.size() / 2)));
  std::vector<Offset> expected;
  for (int i = 0; i < 8; ++i) {
    ASSERT_STATUS(Status::Ok, ref.prev());
    expected.push_back(ref.position().offset);
  }
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(static_cast<Offset>(text.size() / 2)));
  const Offset opened = rs.position().offset;
  for (int i = 0; i < 8; ++i) ASSERT_STATUS(Status::Ok, rs.extendBack());
  TEST_ASSERT_EQUAL_UINT16(8, rs.historySize());
  TEST_ASSERT_EQUAL_UINT32(opened, rs.position().offset);  // a página na tela não muda
  for (int i = 0; i < 8; ++i) {
    const Offset cur = rs.position().offset;
    ASSERT_STATUS(Status::Ok, rs.prev());
    TEST_ASSERT_EQUAL_UINT32(cur, rs.page().end);
    TEST_ASSERT_EQUAL_UINT32(expected[static_cast<size_t>(i)], rs.position().offset);
  }
  TEST_ASSERT_EQUAL_UINT16(0, rs.historySize());
  // Avançar de novo refaz as mesmas páginas até a de abertura.
  for (int i = 6; i >= 0; --i) {
    ASSERT_STATUS(Status::Ok, rs.next());
    TEST_ASSERT_EQUAL_UINT32(expected[static_cast<size_t>(i)], rs.position().offset);
  }
  ASSERT_STATUS(Status::Ok, rs.next());
  TEST_ASSERT_EQUAL_UINT32(opened, rs.position().offset);
}

static void test_extend_back_stops_at_book_start_and_mixes_with_history() {
  const std::string text = bookText(12, 900);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  ASSERT_STATUS(Status::End, rs.extendBack());  // 1ª página: nada antes
  for (int i = 0; i < 3; ++i) ASSERT_STATUS(Status::Ok, rs.next());
  ASSERT_STATUS(Status::Ok, rs.openAt(rs.position().offset));  // reabre: histórico zerado
  int added = 0;
  while (rs.extendBack() == Status::Ok) ++added;
  TEST_ASSERT_TRUE(added >= 1 && added <= 4);
  TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(added), rs.historySize());
  ASSERT_STATUS(Status::End, rs.extendBack());
  for (int i = 0; i < added; ++i) ASSERT_STATUS(Status::Ok, rs.prev());
  TEST_ASSERT_EQUAL_UINT32(0, rs.position().offset);
  TEST_ASSERT_TRUE(rs.page().atStart);
  ASSERT_STATUS(Status::End, rs.prev());
}

static void test_open_at_mid_line_adjusts_back_to_line_start() {
  const std::string text = bookText(7, 600);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  for (Offset pos : {Offset(1), Offset(57), Offset(text.size() / 2), Offset(text.size() - 1)}) {
    ASSERT_STATUS(Status::Ok, rs.openAt(pos));
    const auto& pg = rs.page();
    // A 1ª linha da página contém pos: começa nele ou antes (ou, se pos cair em espaço/linha em branco
    // sem item, logo depois, só com espaço em branco no meio).
    TEST_ASSERT_TRUE(pos < pg.lines[0].end);
    if (pg.start > pos) {
      for (Offset q = pos; q < pg.start; ++q) TEST_ASSERT_TRUE(text[q] == ' ' || text[q] == '\n');
    }
    Offset ls = 0;
    ASSERT_STATUS(Status::Ok, cyd::layout::lineStartContaining(f, kFont, p, kNoHyph, pos, ls));
    TEST_ASSERT_EQUAL_UINT32(ls, rs.position().offset);
    TEST_ASSERT_EQUAL_UINT16(0, rs.position().chapter);
  }
}

static void test_open_resets_history() {
  const std::string text = bookText(8, 2000);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  for (int i = 0; i < 5; ++i) ASSERT_STATUS(Status::Ok, rs.next());
  ASSERT_STATUS(Status::Ok, rs.openAt(static_cast<Offset>(text.size() / 2)));
  const Offset cur = rs.position().offset;
  ASSERT_STATUS(Status::Ok, rs.prev());  // não pode usar o histórico do começo do livro
  TEST_ASSERT_EQUAL_UINT32(cur, rs.page().end);
}

static void test_io_error_keeps_current_page() {
  const std::string text = bookText(9, 1500);
  FakeFlow f(text);
  const auto p = readerParams();
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  const Offset start = rs.position().offset;
  const Offset end = rs.page().end;
  f.failFrom(end + 1);
  ASSERT_STATUS(Status::IoError, rs.next());
  TEST_ASSERT_EQUAL_UINT32(start, rs.position().offset);
  TEST_ASSERT_EQUAL_UINT32(end, rs.page().end);
}

static void test_property_random_walk_is_continuous_and_reversible() {
  // Passeio aleatório (semente fixa) por vários livros e geometrias: toda virada é contínua
  // (prev termina onde a atual começava; next começa onde a atual terminava) e uma virada desfeita
  // logo em seguida volta exatamente à mesma página.
  testfake::Rng r(42u);
  for (int book = 0; book < 12; ++book) {
    const std::string text = bookText(100 + static_cast<uint32_t>(book), 300 + r.below(1500));
    FakeFlow f(text, book % 2 ? FakeFlow::Mode::Raw : FakeFlow::Mode::TxtLike);
    auto p = readerParams();
    p.paragraphGapPx = static_cast<uint16_t>(r.below(4) * 5);
    p.lineSpacingPct = static_cast<uint8_t>(100 + r.below(3) * 20);
    p.height = static_cast<uint16_t>(120 + r.below(220));
    ReaderSession rs(f, kFont, p, kNoHyph);
    ASSERT_STATUS(Status::Ok, rs.openAt(r.below(static_cast<uint32_t>(text.size()))));
    for (int step = 0; step < 200; ++step) {
      const bool forward = r.below(2) == 0;
      const Offset s0 = rs.position().offset, e0 = rs.page().end;
      const Status st = forward ? rs.next() : rs.prev();
      if (st == Status::End) {
        TEST_ASSERT_TRUE(forward ? rs.page().atEnd : rs.page().atStart);
        TEST_ASSERT_EQUAL_UINT32(s0, rs.position().offset);
        continue;
      }
      ASSERT_STATUS(Status::Ok, st);
      if (forward) TEST_ASSERT_EQUAL_UINT32(e0, rs.position().offset);
      else TEST_ASSERT_EQUAL_UINT32(s0, rs.page().end);
      if (r.below(4) == 0) {  // desfaz
        ASSERT_STATUS(Status::Ok, forward ? rs.prev() : rs.next());
        TEST_ASSERT_EQUAL_UINT32(s0, rs.position().offset);
        TEST_ASSERT_EQUAL_UINT32(e0, rs.page().end);
      }
      TEST_ASSERT_TRUE(rs.permille() <= 1000);
      if (rs.page().atEnd && !rs.page().atStart) TEST_ASSERT_EQUAL_UINT16(1000, rs.permille());
      if (rs.page().atStart) TEST_ASSERT_EQUAL_UINT16(0, rs.permille());
    }
  }
}

// ---------- percentual do rodapé ----------

// RF-10: 100% só na última página; antes dela, arredonda para baixo e no máximo 99%.
static void test_footer_percent_reaches_100_only_at_end() {
  TEST_ASSERT_EQUAL_UINT8(0, cyd::reader::footerPercent(0, false));
  TEST_ASSERT_EQUAL_UINT8(0, cyd::reader::footerPercent(9, false));
  TEST_ASSERT_EQUAL_UINT8(42, cyd::reader::footerPercent(425, false));
  TEST_ASSERT_EQUAL_UINT8(99, cyd::reader::footerPercent(995, false));  // (995+5)/10 daria 100
  TEST_ASSERT_EQUAL_UINT8(99, cyd::reader::footerPercent(999, false));
  TEST_ASSERT_EQUAL_UINT8(99, cyd::reader::footerPercent(1000, false));
  TEST_ASSERT_EQUAL_UINT8(100, cyd::reader::footerPercent(1000, true));
  TEST_ASSERT_EQUAL_UINT8(100, cyd::reader::footerPercent(0, true));  // livro de uma página só
}

// ---------- ProgressSaver ----------

// RF-08: gravado ATÉ 3 s depois da virada. O prazo padrão é 2,5 s para sobrar ~0,5 s à própria gravação
// (troca segura: .tmp + releitura + 2 renomeações) dentro dos 3 s.
static void test_progress_saver_waits_2500ms_with_simulated_clock() {
  ProgressSaver ps;
  TEST_ASSERT_FALSE(ps.dirty());
  TEST_ASSERT_FALSE(ps.due(100000));
  ps.onPageShown(Position{0, 500}, 12, 1000);
  TEST_ASSERT_TRUE(ps.dirty());
  TEST_ASSERT_FALSE(ps.due(1000));
  TEST_ASSERT_FALSE(ps.due(3499));
  TEST_ASSERT_TRUE(ps.due(3500));
  TEST_ASSERT_EQUAL_UINT32(500, ps.pending().offset);
  TEST_ASSERT_EQUAL_UINT16(12, ps.pendingPermille());
  ps.markSaved();
  TEST_ASSERT_FALSE(ps.dirty());
  TEST_ASSERT_FALSE(ps.due(10000));
  // A mesma posição exibida de novo (ex.: redesenho) não gera nova gravação.
  ps.onPageShown(Position{0, 500}, 12, 11000);
  TEST_ASSERT_FALSE(ps.due(20000));
}

static void test_progress_saver_rearms_when_position_changes() {
  ProgressSaver ps;
  ps.onPageShown(Position{0, 100}, 1, 0);
  ps.onPageShown(Position{0, 200}, 2, 2000);  // virou de novo antes do prazo: rearma
  TEST_ASSERT_FALSE(ps.due(2500));
  TEST_ASSERT_FALSE(ps.due(4499));
  TEST_ASSERT_TRUE(ps.due(4500));
  TEST_ASSERT_EQUAL_UINT32(200, ps.pending().offset);
  ps.onPageShown(Position{0, 200}, 2, 4000);  // mesma posição: não rearma
  TEST_ASSERT_TRUE(ps.due(4500));
  // Volta a uma posição já gravada depois de mudar: precisa gravar de novo.
  ps.markSaved();
  ps.onPageShown(Position{0, 100}, 1, 6000);
  TEST_ASSERT_TRUE(ps.dirty());
  TEST_ASSERT_TRUE(ps.due(9000));
}

static void test_progress_saver_retry_later_keeps_position_pending() {
  ProgressSaver ps;
  ps.onPageShown(Position{0, 300}, 3, 0);
  TEST_ASSERT_TRUE(ps.due(2500));
  ps.retryLater(2500);  // gravação falhou
  TEST_ASSERT_TRUE(ps.dirty());
  TEST_ASSERT_FALSE(ps.due(4999));
  TEST_ASSERT_TRUE(ps.due(5000));
  TEST_ASSERT_EQUAL_UINT32(300, ps.pending().offset);
}

static void test_progress_saver_survives_millis_wraparound() {
  ProgressSaver ps(3000);
  ps.onPageShown(Position{0, 1}, 0, 0xFFFFFF00u);  // 256 ms antes de millis() dar a volta
  TEST_ASSERT_FALSE(ps.due(0xFFFFFFFFu));
  TEST_ASSERT_FALSE(ps.due(0x00000AB7u));  // 256 + 2743 = 2999 ms
  TEST_ASSERT_TRUE(ps.due(0x00000AB8u));   // 3000 ms
}

// ---------- classifyTap ----------

static void test_classify_tap_horizontal_thirds() {
  using cyd::reader::classifyTap;
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Prev), static_cast<int>(classifyTap(0, 0, 240, 320)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Prev), static_cast<int>(classifyTap(79, 300, 240, 320)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Menu), static_cast<int>(classifyTap(80, 10, 240, 320)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Menu), static_cast<int>(classifyTap(159, 160, 240, 320)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Next), static_cast<int>(classifyTap(160, 0, 240, 320)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Next), static_cast<int>(classifyTap(239, 319, 240, 320)));
  // Fora da tela (calibração imperfeita): vai para a zona da borda mais próxima.
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Prev), static_cast<int>(classifyTap(-5, 0, 240, 320)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Next), static_cast<int>(classifyTap(250, 0, 240, 320)));
  // Paisagem (F5): os terços acompanham a largura.
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Menu), static_cast<int>(classifyTap(150, 0, 320, 240)));
  TEST_ASSERT_EQUAL(static_cast<int>(TapZone::Next), static_cast<int>(classifyTap(214, 0, 320, 240)));
}


// --- TapGate / TurnInterval (issue #3: soltura confirmada em 10 ms e 120 ms entre viradas) ---
// Amostra o PENIRQ a cada 2 ms (ritmo com o dedo na tela) de t0 a t1 (exclusivo); devolve o 1º Tap.
static bool feedUntilTap(TapGate& g, bool pressed, uint32_t t0, uint32_t t1, uint32_t& tapAt) {
  for (uint32_t t = t0; t < t1; t += 2) {
    if (g.sample(pressed, true, t) == TapGate::Event::Tap) {
      tapAt = t;
      return true;
    }
  }
  return false;
}

void test_tap_gate_confirms_release_after_10ms() {
  TapGate g;
  TEST_ASSERT_EQUAL(int(TapGate::Event::Press), int(g.sample(true, true, 0)));
  TEST_ASSERT_EQUAL(int(TapGate::Event::None), int(g.sample(true, true, 2)));
  uint32_t tapAt = 0;
  TEST_ASSERT_FALSE(feedUntilTap(g, false, 100, 110, tapAt));  // 100..108 ms: ainda não confirmou
  TEST_ASSERT_TRUE(feedUntilTap(g, false, 110, 120, tapAt));
  TEST_ASSERT_EQUAL_UINT32(110, tapAt);
  TEST_ASSERT_EQUAL_UINT32(100, g.releaseMs());  // o tempo de virada conta do 1º instante solto
  TEST_ASSERT_FALSE(g.down());
}

void test_tap_gate_bounce_shorter_than_10ms_is_one_tap() {
  TapGate g;
  g.sample(true, true, 0);
  uint32_t tapAt = 0;
  TEST_ASSERT_FALSE(feedUntilTap(g, false, 50, 58, tapAt));  // solto 8 ms...
  TEST_ASSERT_EQUAL(int(TapGate::Event::None), int(g.sample(true, false, 58)));  // ...repique (sem ponto válido)
  TEST_ASSERT_TRUE(feedUntilTap(g, false, 60, 80, tapAt));
  TEST_ASSERT_EQUAL_UINT32(70, tapAt);
  TEST_ASSERT_EQUAL_UINT32(60, g.releaseMs());
  TEST_ASSERT_FALSE(feedUntilTap(g, false, 80, 200, tapAt));  // um toque = um tap
}

void test_tap_gate_needs_valid_point_to_start_and_cancel_discards() {
  TapGate g;
  TEST_ASSERT_EQUAL(int(TapGate::Event::None), int(g.sample(true, false, 0)));  // PENIRQ sem leitura válida
  uint32_t tapAt = 0;
  TEST_ASSERT_FALSE(feedUntilTap(g, false, 2, 40, tapAt));
  g.sample(true, true, 50);
  g.cancel();  // bancada/calibração: o toque em andamento não vira tap atrasado
  TEST_ASSERT_FALSE(feedUntilTap(g, false, 52, 100, tapAt));
}

void test_turn_interval_drops_second_turn_within_120ms() {
  TurnInterval iv;
  TEST_ASSERT_TRUE(iv.admit(1000));
  TEST_ASSERT_FALSE(iv.admit(1119));  // repique que virou 2º tap: descartado
  TEST_ASSERT_TRUE(iv.admit(1120));
  TEST_ASSERT_FALSE(iv.admit(1200));  // conta a partir da última virada aceita
  TEST_ASSERT_TRUE(iv.admit(1240));
}

void test_turn_interval_first_turn_and_millis_wraparound() {
  TurnInterval iv;
  TEST_ASSERT_TRUE(iv.admit(5));  // primeira virada logo após o boot passa
  TurnInterval w;
  TEST_ASSERT_TRUE(w.admit(0xFFFFFFF0u));
  TEST_ASSERT_FALSE(w.admit(0x00000010u));  // 32 ms depois, com a volta do millis()
  TEST_ASSERT_TRUE(w.admit(0x00000070u));   // 128 ms depois
}

// ---------- Repaginação ao trocar a fonte (fase 2b) ----------

// Métrica proporcional escalada: simula os tamanhos 13..22 px sobre a PropMetrics (16 px de linha).
class ScaledMetrics : public cyd::font::FontMetrics {
 public:
  explicit ScaledMetrics(uint8_t px) : px_(px) {}
  uint16_t advance(char32_t cp) const override { return uint16_t((kFont.advance(cp) * px_ + 8) / 16); }
  bool has(char32_t) const override { return true; }
  uint16_t lineHeight() const override { return uint16_t((16 * px_ + 8) / 16); }
  uint16_t ascent() const override { return uint16_t((12 * px_ + 8) / 16); }

 private:
  uint8_t px_;
};

// O leitor troca de tamanho recriando a sessão com a métrica nova e abrindo na âncora (ReaderScreen).
static Offset reopenWith(FakeFlow& f, const cyd::font::FontMetrics& m, const cyd::layout::Params& p, Offset anchor,
                         cyd::layout::Page* out = nullptr) {
  ReaderSession rs(f, m, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(anchor));
  if (out) *out = rs.page();
  return rs.position().offset;
}

static void test_resize_keeps_anchor_on_the_new_page() {
  const std::string text = bookText(21, 6000);
  FakeFlow f(text);
  const auto p = readerParams();
  ScaledMetrics m15(15), m22(22), m13(13);
  ReaderSession rs(f, m15, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  for (int i = 0; i < 12; ++i) ASSERT_STATUS(Status::Ok, rs.next());
  const Offset anchor = rs.position().offset;
  for (const auto* m : {static_cast<const cyd::font::FontMetrics*>(&m22), static_cast<const cyd::font::FontMetrics*>(&m13)}) {
    cyd::layout::Page pg{};
    reopenWith(f, *m, p, anchor, &pg);
    // A âncora (início da página que estava sendo lida) aparece na 1ª linha da página nova.
    TEST_ASSERT_TRUE(pg.start <= anchor);
    TEST_ASSERT_TRUE(anchor < pg.lines[0].end);
  }
}

static void test_resize_toggle_does_not_drift() {
  // A+ A− A+ A− ... com a âncora guardada (ResizeAnchor) volta sempre à mesma página do tamanho original.
  const std::string text = bookText(22, 6000);
  FakeFlow f(text);
  const auto p = readerParams();
  ScaledMetrics small(13), big(19);
  ReaderSession rs(f, small, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  for (int i = 0; i < 9; ++i) ASSERT_STATUS(Status::Ok, rs.next());
  const Offset original = rs.position().offset;
  cyd::reader::ResizeAnchor anchor;
  Offset shown = original;
  for (int i = 0; i < 10; ++i) {
    const cyd::font::FontMetrics& m = (i % 2 == 0) ? static_cast<const cyd::font::FontMetrics&>(big) : small;
    shown = reopenWith(f, m, p, anchor.anchorFor(shown));
  }
  TEST_ASSERT_EQUAL_UINT32(original, shown);  // número par de trocas: tamanho original, mesma página
  // Sem a âncora (sempre o início da página exibida), a página pode recuar a cada troca: o teste
  // documenta por que a âncora existe — nunca avança além do original.
  Offset naive = original;
  for (int i = 0; i < 10; ++i) {
    const cyd::font::FontMetrics& m = (i % 2 == 0) ? static_cast<const cyd::font::FontMetrics&>(big) : small;
    naive = reopenWith(f, m, p, naive);
  }
  TEST_ASSERT_TRUE(naive <= original);
}

static void test_resize_anchor_forgotten_after_turn() {
  cyd::reader::ResizeAnchor a;
  TEST_ASSERT_FALSE(a.valid());
  TEST_ASSERT_EQUAL_UINT32(500, a.anchorFor(500));
  TEST_ASSERT_EQUAL_UINT32(500, a.anchorFor(480));  // ainda ajustando: mesma âncora
  a.onPageTurned();
  TEST_ASSERT_EQUAL_UINT32(900, a.anchorFor(900));
}

// 0.4.0: o rodapé saiu e a página ganhou 22 px. O progresso salvo (início da página) continua válido: a
// sessão com a página mais alta abre EXATAMENTE nesse deslocamento (os inícios de linha não dependem da
// altura), como a âncora do A+/A-; e a página nova tem pelo menos as linhas da antiga.
static void test_saved_offset_survives_taller_page() {
  FakeFlow f(bookText(7, 4000));
  auto old = readerParams();
  old.height = static_cast<uint16_t>(old.height - 22);  // geometria antiga: 22 px de rodapé
  ReaderSession a(f, kFont, old, kNoHyph);
  ASSERT_STATUS(Status::Ok, a.openAt(0));
  for (int i = 0; i < 9; ++i) ASSERT_STATUS(Status::Ok, a.next());
  const Offset saved = a.page().start;
  const uint8_t oldCount = a.page().count;
  const auto now = readerParams();
  FakeFlow g(bookText(7, 4000));
  ReaderSession b(g, kFont, now, kNoHyph);
  ASSERT_STATUS(Status::Ok, b.openAt(saved));
  TEST_ASSERT_EQUAL_UINT32(saved, b.page().start);
  TEST_ASSERT_TRUE(b.page().count >= oldCount);
  // Ida e volta na geometria nova a partir da página retomada: mesma página.
  ASSERT_STATUS(Status::Ok, b.next());
  ASSERT_STATUS(Status::Ok, b.prev());
  TEST_ASSERT_EQUAL_UINT32(saved, b.page().start);
}

// Fase 5: margens e entrelinha em 3 níveis repaginam pela mesma âncora do A+/A- (o progresso é um deslocamento).
// Em qualquer combinação, a página nova contém a âncora na 1ª linha, e voltar ao layout original volta à
// mesma página.
static void test_margin_and_spacing_levels_keep_anchor() {
  const std::string text = bookText(23, 6000);
  FakeFlow f(text);
  auto p = readerParams();
  p.marginB = 0;
  p.paragraphGapPx = 0;
  ReaderSession rs(f, kFont, p, kNoHyph);
  ASSERT_STATUS(Status::Ok, rs.openAt(0));
  for (int i = 0; i < 15; ++i) ASSERT_STATUS(Status::Ok, rs.next());
  const Offset anchor = rs.position().offset;
  const uint8_t margins[] = {4, 10, 18};
  const uint8_t spacings[] = {105, 120, 140};
  for (uint8_t m : margins) {
    for (uint8_t sp : spacings) {
      auto q = p;
      q.marginL = q.marginR = m;
      q.lineSpacingPct = sp;
      cyd::layout::Page pg{};
      reopenWith(f, kFont, q, anchor, &pg);
      TEST_ASSERT_TRUE(pg.start <= anchor);
      TEST_ASSERT_TRUE(anchor < pg.lines[0].end);
    }
  }
  TEST_ASSERT_EQUAL_UINT32(anchor, reopenWith(f, kFont, p, anchor));  // layout original: mesma página
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_empty_file_is_empty);
  RUN_TEST(test_resize_keeps_anchor_on_the_new_page);
  RUN_TEST(test_resize_toggle_does_not_drift);
  RUN_TEST(test_resize_anchor_forgotten_after_turn);
  RUN_TEST(test_saved_offset_survives_taller_page);
  RUN_TEST(test_margin_and_spacing_levels_keep_anchor);
  RUN_TEST(test_permille_zero_on_first_page_and_1000_on_last);
  RUN_TEST(test_forward_10_back_10_same_start);
  RUN_TEST(test_forward_10_back_10_after_open_mid_file_without_history);
  RUN_TEST(test_back_10_forward_10_after_open_mid_file_without_history);
  RUN_TEST(test_back_to_start_of_book_then_forward_returns_to_same_page);
  RUN_TEST(test_long_walk_beyond_history_keeps_continuity);
  RUN_TEST(test_offset_ring_push_pop_bottom_and_overflow);
  RUN_TEST(test_extend_back_matches_page_backward_after_open);
  RUN_TEST(test_extend_back_stops_at_book_start_and_mixes_with_history);
  RUN_TEST(test_open_at_mid_line_adjusts_back_to_line_start);
  RUN_TEST(test_open_resets_history);
  RUN_TEST(test_io_error_keeps_current_page);
  RUN_TEST(test_property_random_walk_is_continuous_and_reversible);
  RUN_TEST(test_footer_percent_reaches_100_only_at_end);
  RUN_TEST(test_progress_saver_waits_2500ms_with_simulated_clock);
  RUN_TEST(test_progress_saver_rearms_when_position_changes);
  RUN_TEST(test_progress_saver_retry_later_keeps_position_pending);
  RUN_TEST(test_progress_saver_survives_millis_wraparound);
  RUN_TEST(test_classify_tap_horizontal_thirds);
  RUN_TEST(test_tap_gate_confirms_release_after_10ms);
  RUN_TEST(test_tap_gate_bounce_shorter_than_10ms_is_one_tap);
  RUN_TEST(test_tap_gate_needs_valid_point_to_start_and_cancel_discards);
  RUN_TEST(test_turn_interval_drops_second_turn_within_120ms);
  RUN_TEST(test_turn_interval_first_turn_and_millis_wraparound);
  return UNITY_END();
}
