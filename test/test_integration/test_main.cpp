// test_integration — TxtFlow real + VlwMetrics real (teste-16.vlw) + layout sobre os fixtures de texto.
// Cobre o que os testes unitários de layout (FakeFlow) não alcançam: RF-06 (nenhuma linha estoura a largura),
// RF-07 (avançar N / voltar N exato), equivalência de codificações e corte forçado (ADR-0005 §4-§5).
#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "flow/TxtFlow.h"
#include "font/VlwMetrics.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"
#include "layout/PageText.h"
#include "reader/ReaderSession.h"
#include "store/MemFileSystem.h"
#include "text/Encoding.h"

using cyd::Status;
using cyd::flow::Offset;
using cyd::flow::ParagraphMode;
using cyd::text::Encoding;
using namespace cyd::layout;

void setUp() {}
void tearDown() {}

namespace {
const ParagraphMode kBlank = ParagraphMode::BlankLineSeparated;
const ParagraphMode kLine = ParagraphMode::LinePerParagraph;
NoHyphenation gNoHyph;

std::string readAll(const char* path) {
  std::ifstream in(path, std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Fonte real: carrega o cabeçalho + tabela de glifos do VLW de teste.
struct RealFont {
  cyd::store::MemFileSystem fs;
  std::vector<uint32_t> table = std::vector<uint32_t>(16384);  // alinhada a 4 bytes (64 KB)
  cyd::font::VlwMetrics metrics;
  RealFont() {
    fs.put("/f.vlw", readAll("test/fixtures/unit/font/teste-16.vlw"));
    auto f = fs.open("/f.vlw", cyd::store::OpenMode::Read);
    TEST_ASSERT_NOT_NULL(f.get());
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                      static_cast<int>(metrics.load(*f, reinterpret_cast<uint8_t*>(table.data()), table.size() * 4)));
    TEST_ASSERT_TRUE(metrics.glyphCount() > 100);
  }
};

// Livro real: arquivo em MemFileSystem + TxtFlow com janela pequena (força recargas).
struct Book {
  cyd::store::MemFileSystem fs;
  std::unique_ptr<cyd::store::File> file;
  uint8_t win[256];
  std::unique_ptr<cyd::flow::TxtFlow> flow;
  Book(const char* path, ParagraphMode m, Encoding e = Encoding::Utf8) {
    fs.put("/b.txt", readAll(path));
    file = fs.open("/b.txt", cyd::store::OpenMode::Read);
    TEST_ASSERT_NOT_NULL(file.get());
    flow = std::make_unique<cyd::flow::TxtFlow>(*file, e, m, win, sizeof win);
  }
};

Params screen() {  // 240x320 retrato, padrões de Settings (margem 10, entrelinha 120%, recuo 16)
  Params p{};
  p.width = 240;
  p.height = 320;
  p.marginL = p.marginR = p.marginT = p.marginB = 10;
  p.lineSpacingPct = 120;
  p.indentPx = 16;
  p.paragraphGapPx = 0;
  p.justify = false;
  return p;
}

std::vector<Line> allLines(Book& b, const RealFont& rf, const Params& p) {
  std::vector<Line> v;
  Offset cur = 0;
  bool fob = true;
  for (;;) {
    Line l{};
    Status st = nextLine(*b.flow, rf.metrics, p, gNoHyph, cur, fob, l);
    if (st == Status::End) break;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(st));
    TEST_ASSERT_TRUE_MESSAGE(l.end > cur, "nextLine precisa progredir");
    v.push_back(l);
    cur = l.end;
    fob = l.lastOfBlock;
    if (v.size() > 100000) TEST_FAIL_MESSAGE("laço sem fim");
  }
  return v;
}

// Texto decodificado da linha: o que o renderer desenharia (sem espaços finais, sem hífen suave).
std::u32string lineText(Book& b, const Line& l) {
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(b.flow->seek(l.start)));
  std::u32string t;
  for (;;) {
    auto it = b.flow->next();
    if (it.kind == cyd::flow::ItemKind::End || it.offset >= l.end) break;
    if (it.kind == cyd::flow::ItemKind::Char && it.cp != 0xAD) t.push_back(it.cp);
  }
  while (!t.empty() && (t.back() == U' ' || t.back() == U'\t')) t.pop_back();
  return t;
}

std::vector<std::u32string> allLineTexts(const char* path, ParagraphMode m, Encoding e, const RealFont& rf) {
  Book b(path, m, e);
  std::vector<std::u32string> out;
  for (const Line& l : allLines(b, rf, screen())) out.push_back(lineText(b, l));
  return out;
}

// RF-06 + encadeamento: nenhuma linha passa da largura útil e as linhas cobrem o arquivo todo.
void checkWidthAndCoverage(Book& b, const RealFont& rf) {
  const Params p = screen();
  const uint32_t cw = p.width - p.marginL - p.marginR;
  auto ls = allLines(b, rf, p);
  TEST_ASSERT_TRUE(ls.size() > 20);
  for (const Line& l : ls)
    TEST_ASSERT_TRUE_MESSAGE(static_cast<uint32_t>((l.firstOfBlock ? p.indentPx : 0) + l.width) <= cw,
                             "linha mais larga que a área útil");
  TEST_ASSERT_EQUAL_UINT32(b.flow->size(), ls.back().end);
}

// Avançar N páginas e voltar N: para cada página k, voltar a partir do seu início termina exatamente lá,
// não começa depois da página anterior, e avançar de novo reproduz a mesma página k.
void checkForwardBackExact(Book& b, const RealFont& rf) {
  const Params p = screen();
  std::vector<Offset> starts;
  Offset cur = 0;
  for (;;) {
    Page pg{};
    Status st = pageForward(*b.flow, rf.metrics, p, gNoHyph, cur, pg);
    if (st == Status::End) break;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(st));
    starts.push_back(pg.start);
    cur = pg.end;
    if (pg.atEnd) break;
  }
  TEST_ASSERT_EQUAL_UINT32(b.flow->size(), cur);
  TEST_ASSERT_TRUE(starts.size() >= 3);
  for (size_t k = 1; k < starts.size(); ++k) {
    Page back{};
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                      static_cast<int>(pageBackward(*b.flow, rf.metrics, p, gNoHyph, starts[k], back)));
    TEST_ASSERT_EQUAL_UINT32(starts[k], back.end);
    TEST_ASSERT_TRUE(back.start <= starts[k - 1]);
    Page fwd{};
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                      static_cast<int>(pageFrom(*b.flow, rf.metrics, p, gNoHyph, back.end,
                                                back.lines[back.count - 1].lastOfBlock, kNoStop, fwd)));
    TEST_ASSERT_EQUAL_UINT32(starts[k], fwd.start);
    TEST_ASSERT_EQUAL_UINT32(k + 1 < starts.size() ? starts[k + 1] : b.flow->size(), fwd.end);
  }
}

// Arquivo que passa a falhar (read -> -1) quando armado, contando as chamadas de read: simula o cartão
// removido no meio da leitura (RF-12). O fluxo precisa desistir logo, sem varrer o arquivo byte a byte.
class FlakyFile : public cyd::store::File {
 public:
  explicit FlakyFile(std::string d) : d_(std::move(d)) {}
  int32_t read(uint8_t* dst, size_t n) override {
    ++reads;
    if (failing) return -1;
    const size_t left = pos_ < d_.size() ? d_.size() - pos_ : 0;
    const size_t k = n < left ? n : left;
    for (size_t i = 0; i < k; ++i) dst[i] = static_cast<uint8_t>(d_[pos_ + i]);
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

  bool failing = false;
  uint32_t reads = 0;

 private:
  std::string d_;
  size_t pos_ = 0;
};

// --- Bancada de regressão do desenho (issue #3) -------------------------------------------------------
// FlowSource que conta seek/next (o "custo de fluxo" de cada página) e File que conta leituras (proxy das
// leituras do SD). Janela de 4 KB como no firmware.
class CountingFlow : public cyd::flow::FlowSource {
 public:
  explicit CountingFlow(cyd::flow::FlowSource& f) : f_(f) {}
  Offset size() const override { return f_.size(); }
  Status seek(Offset pos) override {
    ++seeks;
    return f_.seek(pos);
  }
  cyd::flow::Item next() override {
    ++nexts;
    return f_.next();
  }
  Status lastError() const override { return f_.lastError(); }
  Offset blockStartAtOrBefore(Offset pos) override { return f_.blockStartAtOrBefore(pos); }
  uint32_t seeks = 0, nexts = 0;

 private:
  cyd::flow::FlowSource& f_;
};

struct RecSink : GlyphSink {
  std::vector<uint64_t> g;
  void glyph(uint16_t cp, int16_t x, int16_t y, uint8_t) override {
    g.push_back((uint64_t(cp) << 32) | (uint64_t(uint16_t(x)) << 16) | uint16_t(y));
  }
};

struct BenchTotals {
  uint32_t pages = 0, legacySeeks = 0, legacyNexts = 0, legacyFileReads = 0;
  uint32_t cachedSeeks = 0, cachedNexts = 0, cachedFileReads = 0, maxGlyphs = 0;
};

// Pagina o livro inteiro (ReaderSession, fonte real) e desenha cada página em 8 faixas de 40 px dos dois
// jeitos: o antigo (linha relida do fluxo a cada faixa) e o cache (uma passada + faixas da memória).
BenchTotals benchBook(const char* path, ParagraphMode m, Encoding e, bool justify) {
  RealFont rf;
  FlakyFile file(readAll(path));
  static uint8_t win[4096];
  cyd::flow::TxtFlow flow(file, e, m, win, sizeof win);
  CountingFlow cf(flow);
  Params p = screen();
  p.marginT = 8;
  p.marginB = 0;
  p.justify = justify;
  cyd::reader::ReaderSession rs(cf, rf.metrics, p, gNoHyph);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(rs.openAt(0)));
  static PageText text;
  BenchTotals t;
  for (;;) {
    const Page& page = rs.page();
    RecSink legacy, cached;
    cf.seeks = cf.nexts = 0;
    file.reads = 0;
    for (int16_t y0 = 0; y0 < 320; y0 += 40)
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                        static_cast<int>(drawBand(page, nullptr, cf, rf.metrics, p, y0, 40, legacy)));
    t.legacySeeks += cf.seeks;
    t.legacyNexts += cf.nexts;
    t.legacyFileReads += file.reads;

    cf.seeks = cf.nexts = 0;
    file.reads = 0;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(buildPageText(cf, rf.metrics, p, page, text)));
    for (int16_t y0 = 0; y0 < 320; y0 += 40)
      TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                        static_cast<int>(drawBand(page, &text, cf, rf.metrics, p, y0, 40, cached)));
    TEST_ASSERT_TRUE_MESSAGE(cf.seeks <= 1, "cache: mais de uma passada pelo fluxo na página");
    t.cachedSeeks += cf.seeks;
    t.cachedNexts += cf.nexts;
    t.cachedFileReads += file.reads;
    for (uint8_t i = 0; i < page.count; ++i) TEST_ASSERT_TRUE_MESSAGE(text.lines[i].complete, "página não coube no cache");
    if (text.glyphCount > t.maxGlyphs) t.maxGlyphs = text.glyphCount;
    TEST_ASSERT_TRUE_MESSAGE(legacy.g == cached.g, "cache desenha diferente do caminho antigo");
    ++t.pages;
    const Status st = rs.next();
    if (st == Status::End) break;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(st));
    TEST_ASSERT_TRUE_MESSAGE(t.pages < 10000, "laço sem fim");
  }
  char msg[200];
  snprintf(msg, sizeof msg,
           "%s: %lu pags | por pag: antigo seeks=%.1f next=%.0f leituras=%.2f | cache seeks=%.1f next=%.0f "
           "leituras=%.2f | glifos max=%lu",
           path, (unsigned long)t.pages, double(t.legacySeeks) / t.pages, double(t.legacyNexts) / t.pages,
           double(t.legacyFileReads) / t.pages, double(t.cachedSeeks) / t.pages, double(t.cachedNexts) / t.pages,
           double(t.cachedFileReads) / t.pages, (unsigned long)t.maxGlyphs);
  TEST_MESSAGE(msg);
  return t;
}
}  // namespace

void test_conto_no_line_exceeds_width() {
  RealFont rf;
  Book b("test/fixtures/txt/pt_conto_utf8.txt", kLine);
  checkWidthAndCoverage(b, rf);
}

void test_conto_forward_back_is_exact_across_book() {
  RealFont rf;
  Book b("test/fixtures/txt/pt_conto_utf8.txt", kLine);
  checkForwardBackExact(b, rf);
}

void test_encoding_and_line_ending_variants_give_same_line_texts() {
  RealFont rf;
  auto ref = allLineTexts("test/fixtures/txt/pt_conto_utf8.txt", kLine, Encoding::Utf8, rf);
  TEST_ASSERT_TRUE(ref.size() > 20);
  TEST_ASSERT_TRUE_MESSAGE(ref == allLineTexts("test/fixtures/txt/pt_conto_utf8_bom.txt", kLine, Encoding::Utf8, rf), "utf8_bom");
  TEST_ASSERT_TRUE_MESSAGE(ref == allLineTexts("test/fixtures/txt/pt_conto_utf8_crlf.txt", kLine, Encoding::Utf8, rf), "utf8_crlf");
  TEST_ASSERT_TRUE_MESSAGE(ref == allLineTexts("test/fixtures/txt/pt_conto_utf8_cr.txt", kLine, Encoding::Utf8, rf), "utf8_cr");
  TEST_ASSERT_TRUE_MESSAGE(ref == allLineTexts("test/fixtures/txt/pt_conto_cp1252.txt", kLine, Encoding::Cp1252, rf), "cp1252");
}

void test_forced_cuts_without_newlines_page_forward_and_back_exactly() {
  RealFont rf;
  for (ParagraphMode m : {kBlank, kLine}) {
    Book b("test/fixtures/unit/flow/sem-quebras-20k.txt", m);
    checkWidthAndCoverage(b, rf);
    checkForwardBackExact(b, rf);
  }
}

// RF-12: erro de E/S no meio da busca do início de bloco -> IoError logo (poucas leituras), sem varrer
// o arquivo até o começo nem devolver um início de bloco inventado.
void test_io_error_during_prev_without_history_fails_fast() {
  RealFont rf;
  FlakyFile file(readAll("test/fixtures/unit/flow/sem-quebras-20k.txt"));
  uint8_t win[256];
  cyd::flow::TxtFlow flow(file, Encoding::Utf8, kBlank, win, sizeof win);
  const Params p = screen();
  cyd::reader::ReaderSession rs(flow, rf.metrics, p, gNoHyph);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(rs.openAt(15000)));
  const Offset start = rs.position().offset;
  file.failing = true;
  file.reads = 0;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError), static_cast<int>(rs.prev()));
  TEST_ASSERT_TRUE_MESSAGE(file.reads <= 4, "prev() continuou lendo depois do erro");
  TEST_ASSERT_EQUAL_UINT32(start, rs.position().offset);  // a página atual fica intacta
}

void test_io_error_during_prev_with_history_fails_fast() {
  RealFont rf;
  FlakyFile file(readAll("test/fixtures/unit/flow/sem-quebras-20k.txt"));
  uint8_t win[256];
  cyd::flow::TxtFlow flow(file, Encoding::Utf8, kBlank, win, sizeof win);
  const Params p = screen();
  cyd::reader::ReaderSession rs(flow, rf.metrics, p, gNoHyph);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(rs.openAt(15000)));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(rs.next()));
  file.failing = true;
  file.reads = 0;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError), static_cast<int>(rs.prev()));
  TEST_ASSERT_TRUE_MESSAGE(file.reads <= 4, "prev() continuou lendo depois do erro");
}

void test_io_error_during_open_at_fails_fast() {
  RealFont rf;
  FlakyFile file(readAll("test/fixtures/unit/flow/sem-quebras-20k.txt"));
  uint8_t win[256];
  cyd::flow::TxtFlow flow(file, Encoding::Utf8, kBlank, win, sizeof win);
  const Params p = screen();
  cyd::reader::ReaderSession rs(flow, rf.metrics, p, gNoHyph);
  file.failing = true;
  file.reads = 0;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError), static_cast<int>(rs.openAt(15000)));
  TEST_ASSERT_TRUE_MESSAGE(file.reads <= 4, "openAt continuou lendo depois do erro");
}

// Issue #3: o desenho a partir do cache faz no máximo UMA passada pelo fluxo por página (o antigo relia
// cada linha em cada faixa que ela cruza) e desenha exatamente os mesmos glifos nas mesmas posições.
void test_render_cache_one_flow_pass_per_page_whole_books() {
  struct Case {
    const char* path;
    ParagraphMode m;
    Encoding e;
  } cases[] = {
      {"test/fixtures/txt/pt_conto_utf8.txt", kLine, Encoding::Utf8},
      {"test/fixtures/txt/pt_conto_cp1252.txt", kLine, Encoding::Cp1252},
      {"test/fixtures/unit/flow/gutenberg-estilo.txt", kBlank, Encoding::Utf8},
      {"test/fixtures/unit/flow/sem-quebras-20k.txt", kBlank, Encoding::Utf8},
      {"test/fixtures/txt/palavras_longas.txt", kLine, Encoding::Utf8},
  };
  for (const Case& c : cases) {
    for (bool justify : {false, true}) {
      const BenchTotals t = benchBook(c.path, c.m, c.e, justify);
      TEST_ASSERT_TRUE(t.pages >= 2);
      TEST_ASSERT_TRUE(t.cachedSeeks <= t.pages);
      TEST_ASSERT_TRUE(t.legacySeeks > t.cachedSeeks);  // o antigo relê (o problema medido)
      TEST_ASSERT_TRUE(t.cachedNexts < t.legacyNexts);
    }
  }
}

// 0.4.0: sem o rodapé de 22 px a página de leitura (240x320, margem de cima 8, de baixo 0, entrelinha 120%)
// ganha pelo menos uma linha com a fonte real.
static void test_no_footer_gives_one_more_line_per_page() {
  RealFont rf;
  Book b("test/fixtures/txt/pt_conto_utf8.txt", kLine);
  Params p = screen();
  p.marginT = 8;
  p.marginB = 0;
  Params old = p;
  old.height = static_cast<uint16_t>(old.height - 22);
  Page a{}, n{};
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(*b.flow, rf.metrics, old, gNoHyph, 0, a)));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(pageForward(*b.flow, rf.metrics, p, gNoHyph, 0, n)));
  TEST_ASSERT_EQUAL_UINT32(a.start, n.start);
  TEST_ASSERT_TRUE_MESSAGE(n.count >= a.count + 1, "a pagina sem rodape deveria ter mais uma linha");
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_conto_no_line_exceeds_width);
  RUN_TEST(test_conto_forward_back_is_exact_across_book);
  RUN_TEST(test_encoding_and_line_ending_variants_give_same_line_texts);
  RUN_TEST(test_forced_cuts_without_newlines_page_forward_and_back_exactly);
  RUN_TEST(test_io_error_during_prev_without_history_fails_fast);
  RUN_TEST(test_io_error_during_prev_with_history_fails_fast);
  RUN_TEST(test_io_error_during_open_at_fails_fast);
  RUN_TEST(test_render_cache_one_flow_pass_per_page_whole_books);
  RUN_TEST(test_no_footer_gives_one_more_line_per_page);
  return UNITY_END();
}
