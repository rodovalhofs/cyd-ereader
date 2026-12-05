#include <unity.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "flow/TxtFlow.h"
#include "store/FileSystem.h"
#include "text/Encoding.h"

using namespace cyd;
using namespace cyd::flow;
using cyd::text::Encoding;

namespace {
class BytesFile : public store::File {
 public:
  explicit BytesFile(std::vector<uint8_t> d, bool failAfterFirst = false) : d_(std::move(d)), failLater_(failAfterFirst) {}
  int32_t read(uint8_t* dst, size_t n) override {
    ++readCalls;
    if (failLater_ && reads_++ >= 1) return -1;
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
  int readCalls = 0;

 private:
  std::vector<uint8_t> d_;
  size_t pos_ = 0;
  bool failLater_;
  int reads_ = 0;
};

std::vector<uint8_t> bytes(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

std::vector<uint8_t> readFile(const char* path) {
  std::ifstream in(path, std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::vector<Item> drain(FlowSource& f, size_t limit = 1000000) {
  std::vector<Item> v;
  for (size_t i = 0; i < limit; ++i) {
    Item it = f.next();
    v.push_back(it);
    if (it.kind == ItemKind::End) break;
  }
  return v;
}

// Renderização legível: caracteres ASCII como estão, BlockEnd como '|'.
std::string render(const std::vector<Item>& items) {
  std::string s;
  for (const Item& it : items) {
    if (it.kind == ItemKind::BlockEnd) s += '|';
    else if (it.kind == ItemKind::Char) s += it.cp < 0x80 ? static_cast<char>(it.cp) : '#';
  }
  return s;
}

struct Fx {
  std::vector<uint8_t> data;
  BytesFile file;
  uint8_t win[64];
  TxtFlow flow;
  Fx(const std::string& s, ParagraphMode m, Encoding e = Encoding::Utf8)
      : data(bytes(s)), file(data), flow(file, e, m, win, sizeof win) {}
  Fx(std::vector<uint8_t> d, ParagraphMode m, Encoding e = Encoding::Utf8)
      : data(std::move(d)), file(data), flow(file, e, m, win, sizeof win) {}
};

const ParagraphMode kBlank = ParagraphMode::BlankLineSeparated;
const ParagraphMode kLine = ParagraphMode::LinePerParagraph;
}  // namespace

void setUp() {}
void tearDown() {}

void test_line_per_paragraph_splits_on_each_newline() {
  Fx fx("ab\ncd\n", kLine);
  auto items = drain(fx.flow);
  TEST_ASSERT_EQUAL_STRING("ab|cd|", render(items).c_str());
  TEST_ASSERT_EQUAL_UINT32(2, items[2].offset);      // BlockEnd = posição do \n
  TEST_ASSERT_EQUAL_UINT32(3, items[2].nextOffset);
  TEST_ASSERT_EQUAL_UINT32(3, items[3].offset);      // 'c'
  TEST_ASSERT_EQUAL(static_cast<int>(ItemKind::End), static_cast<int>(items.back().kind));
}

void test_line_per_paragraph_skips_blank_lines() {
  Fx fx("ab\n\n\ncd", kLine);
  TEST_ASSERT_EQUAL_STRING("ab|cd|", render(drain(fx.flow)).c_str());
}

void test_blank_mode_joins_lines_with_space_and_splits_on_blank_line() {
  Fx fx("ab\ncd\n\nef", kBlank);
  auto items = drain(fx.flow);
  TEST_ASSERT_EQUAL_STRING("ab cd|ef|", render(items).c_str());
  TEST_ASSERT_EQUAL_UINT32(2, items[2].offset);      // o espaço nasce no \n
  TEST_ASSERT_EQUAL_UINT32(3, items[2].nextOffset);  // e o próximo item é o 'c'
  TEST_ASSERT_EQUAL_UINT32(3, items[3].offset);
}

void test_blank_mode_blank_line_with_spaces_and_collapse() {
  Fx fx("  ab   \t cd \n  \n\n\n ef\n", kBlank);
  auto items = drain(fx.flow);
  TEST_ASSERT_EQUAL_STRING("ab cd|ef|", render(items).c_str());
  TEST_ASSERT_EQUAL_UINT32(2, items[0].offset);  // espaços iniciais descartados
}

void test_crlf_equals_lf() {
  Fx lf("ab\ncd\n\nef", kBlank);
  Fx crlf("ab\r\ncd\r\n\r\nef", kBlank);
  auto a = drain(lf.flow), b = drain(crlf.flow);
  TEST_ASSERT_EQUAL_STRING(render(a).c_str(), render(b).c_str());
}

void test_crlf_offsets() {
  Fx fx("ab\r\ncd\r\n\r\nef", kBlank);
  auto items = drain(fx.flow);
  // a0 b1 \r2 \n3 c4 d5 \r6 \n7 \r8 \n9 e10 f11
  TEST_ASSERT_EQUAL_UINT32(2, items[2].offset);
  TEST_ASSERT_EQUAL_UINT32(4, items[2].nextOffset);
  TEST_ASSERT_EQUAL_UINT32(4, items[3].offset);
  TEST_ASSERT_EQUAL_UINT32(8, items[5].offset);       // BlockEnd na linha em branco
  TEST_ASSERT_EQUAL_UINT32(10, items[5].nextOffset);
  TEST_ASSERT_EQUAL_UINT32(10, items[6].offset);
}

void test_lone_cr_is_newline() {
  Fx fx("ab\rcd", kLine);
  TEST_ASSERT_EQUAL_STRING("ab|cd|", render(drain(fx.flow)).c_str());
}

void test_utf8_multibyte_offsets() {
  // a(1) ç(2) €(3) 😀(4) b(1)
  Fx fx("a\xC3\xA7\xE2\x82\xAC\xF0\x9F\x98\x80" "b", kLine);
  auto items = drain(fx.flow);
  const uint32_t off[] = {0, 1, 3, 6, 10};
  const char32_t cps[] = {'a', 0xE7, 0x20AC, 0x1F600, 'b'};
  for (int i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL_UINT32(off[i], items[i].offset);
    TEST_ASSERT_EQUAL_UINT32(cps[i], items[i].cp);
    TEST_ASSERT_EQUAL_UINT32(i < 4 ? off[i + 1] : 11, items[i].nextOffset);
  }
}

void test_invalid_utf8_becomes_replacement_one_byte() {
  Fx fx("a\xFF" "b\xE2\x82", kLine);  // 0xFF solto; sequência truncada no fim do arquivo
  auto items = drain(fx.flow);
  TEST_ASSERT_EQUAL_UINT32(0xFFFD, items[1].cp);
  TEST_ASSERT_EQUAL_UINT32(1, items[1].offset);
  TEST_ASSERT_EQUAL_UINT32(2, items[1].nextOffset);
  TEST_ASSERT_EQUAL_UINT32('b', items[2].cp);
  TEST_ASSERT_EQUAL_UINT32(0xFFFD, items[3].cp);
  TEST_ASSERT_EQUAL_UINT32(3, items[3].offset);
}

void test_cp1252_offsets_are_bytes() {
  Fx fx("a\xE7\x80\x93" "b", kLine, Encoding::Cp1252);  // ç € “
  auto items = drain(fx.flow);
  const char32_t cps[] = {'a', 0xE7, 0x20AC, 0x201C, 'b'};
  for (uint32_t i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL_UINT32(cps[i], items[i].cp);
    TEST_ASSERT_EQUAL_UINT32(i, items[i].offset);
    TEST_ASSERT_EQUAL_UINT32(i + 1, items[i].nextOffset);
  }
}

void test_bom_is_skipped() {
  Fx fx("\xEF\xBB\xBF" "ab", kLine);
  auto items = drain(fx.flow);
  TEST_ASSERT_EQUAL_UINT32('a', items[0].cp);
  TEST_ASSERT_EQUAL_UINT32(3, items[0].offset);
  TEST_ASSERT_EQUAL_UINT32(3, fx.flow.blockStartAtOrBefore(4));
  TEST_ASSERT_EQUAL_UINT32(3, fx.flow.blockStartAtOrBefore(0));
}

void test_empty_and_whitespace_only_files() {
  Fx e("", kBlank);
  TEST_ASSERT_EQUAL(static_cast<int>(ItemKind::End), static_cast<int>(e.flow.next().kind));
  TEST_ASSERT_EQUAL_UINT32(0, e.flow.blockStartAtOrBefore(0));
  Fx w(readFile("test/fixtures/txt/so_espacos.txt"), kBlank);
  auto items = drain(w.flow);
  TEST_ASSERT_EQUAL_UINT32(1, items.size());  // só End
}

void test_block_start_normal_paragraphs() {
  // 0123456789...
  Fx fx("abc def\nghi\n\njkl mno\npqr", kBlank);
  // a0 .. f6 \n7 g8 h9 i10 \n11 \n12 j13 ... o19 \n20 p21 q22 r23
  TEST_ASSERT_EQUAL_UINT32(0, fx.flow.blockStartAtOrBefore(0));
  TEST_ASSERT_EQUAL_UINT32(0, fx.flow.blockStartAtOrBefore(10));
  TEST_ASSERT_EQUAL_UINT32(0, fx.flow.blockStartAtOrBefore(12));  // 12 = meio da linha em branco
  TEST_ASSERT_EQUAL_UINT32(13, fx.flow.blockStartAtOrBefore(13));
  TEST_ASSERT_EQUAL_UINT32(13, fx.flow.blockStartAtOrBefore(23));
  TEST_ASSERT_EQUAL_UINT32(13, fx.flow.blockStartAtOrBefore(9999));  // além do fim: limitado ao tamanho
  Fx ln("abc\ndef\r\nghi", kLine);
  TEST_ASSERT_EQUAL_UINT32(0, ln.flow.blockStartAtOrBefore(3));
  TEST_ASSERT_EQUAL_UINT32(4, ln.flow.blockStartAtOrBefore(5));
  TEST_ASSERT_EQUAL_UINT32(9, ln.flow.blockStartAtOrBefore(11));
  TEST_ASSERT_EQUAL_UINT32(4, ln.flow.blockStartAtOrBefore(8));  // 8 = \n do \r\n: meio da unidade
}

// Oráculo independente do ADR-0005 §5: bloco termina após o 1º espaço ' ' >= cada múltiplo de 4096.
std::vector<uint32_t> expectedCutStarts(const std::vector<uint8_t>& d) {
  std::vector<uint32_t> starts;
  for (uint32_t k = kForcedCutStride; k < d.size(); k += kForcedCutStride) {
    uint32_t c = k;
    while (c < d.size() && d[c] != ' ') ++c;
    if (c + 1 <= d.size() && c < d.size()) {
      if (starts.empty() || starts.back() != c + 1) starts.push_back(c + 1);
    }
  }
  return starts;
}

void test_forced_cut_in_file_without_newlines() {
  auto data = readFile("test/fixtures/unit/flow/sem-quebras-20k.txt");
  TEST_ASSERT_TRUE(data.size() > 19000 && std::memchr(data.data(), '\n', data.size()) == nullptr);
  auto starts = expectedCutStarts(data);
  TEST_ASSERT_EQUAL_UINT32(4, starts.size());
  for (Encoding enc : {Encoding::Utf8}) {
    Fx fx(data, kBlank, enc);
    // blockStartAtOrBefore
    TEST_ASSERT_EQUAL_UINT32(0, fx.flow.blockStartAtOrBefore(starts[0] - 1));
    for (size_t i = 0; i < starts.size(); ++i) {
      TEST_ASSERT_EQUAL_UINT32(starts[i], fx.flow.blockStartAtOrBefore(starts[i]));
      TEST_ASSERT_EQUAL_UINT32(starts[i], fx.flow.blockStartAtOrBefore(starts[i] + 1000));
      if (i + 1 < starts.size()) TEST_ASSERT_EQUAL_UINT32(starts[i], fx.flow.blockStartAtOrBefore(starts[i + 1] - 1));
      TEST_ASSERT_TRUE(starts[i] - (i ? starts[i - 1] : 0) < 2 * kForcedCutStride);  // busca limitada (~8 KB)
    }
    // O fluxo emite BlockEnd exatamente nesses pontos (offset = espaço de corte, next = início do bloco).
    auto items = drain(fx.flow);
    size_t n = 0;
    for (const Item& it : items) {
      if (it.kind != ItemKind::BlockEnd) continue;
      if (n < starts.size()) {
        TEST_ASSERT_EQUAL_UINT32(starts[n], it.nextOffset);
        TEST_ASSERT_EQUAL_UINT32(starts[n] - 1, it.offset);
      }
      ++n;
    }
    TEST_ASSERT_EQUAL_UINT32(starts.size() + 1, n);  // 4 cortes + fim do arquivo
  }
}

void test_forced_cut_is_independent_of_paragraph_mode_and_crlf() {
  std::string s;
  while (s.size() < 9000) s += "palavra ";
  Fx a(s, kLine), b(s, kBlank);
  TEST_ASSERT_EQUAL_STRING(render(drain(a.flow)).c_str(), render(drain(b.flow)).c_str());
  // CRLF exatamente no múltiplo: o corte vai para depois do \n.
  std::string t(4094, 'x');
  t += "\r\nyy zz";  // \r em 4094, \n em 4095; primeiro ws >= 4096 é o espaço em 4098
  Fx c(t, kBlank);
  std::string u(4096, 'x');
  u += "\r\nyy zz";  // CR em 4096 = 1o espaco >= 4096: o corte vai para depois do CRLF inteiro
  Fx d(u, kBlank);
  TEST_ASSERT_EQUAL_UINT32(0, d.flow.blockStartAtOrBefore(4097));
  TEST_ASSERT_EQUAL_UINT32(4098, d.flow.blockStartAtOrBefore(4098));
  TEST_ASSERT_EQUAL_UINT32(0, c.flow.blockStartAtOrBefore(4098));  // em c o corte é no espaço de 4098
  TEST_ASSERT_EQUAL_UINT32(4099, c.flow.blockStartAtOrBefore(4099));
}

// Propriedade central (ADR-0005 §3, RF-07): seek em qualquer início de item reproduz o resto do fluxo.
void checkSeekEquivalence(const std::vector<uint8_t>& data, ParagraphMode mode, Encoding enc, size_t step) {
  BytesFile f0(data);
  uint8_t w0[64];
  TxtFlow ref(f0, enc, mode, w0, sizeof w0);
  auto all = drain(ref);
  BytesFile f1(data);
  uint8_t w1[23];  // janela pequena e "torta" para exercitar recargas
  TxtFlow sub(f1, enc, mode, w1, sizeof w1);
  for (size_t i = 0; i < all.size(); i += step) {
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(sub.seek(all[i].offset)));
    if (all[i].offset >= data.size()) continue;  // seek(size()) vai direto para End
    for (size_t j = i; j < all.size() && j < i + 40; ++j) {
      Item x = sub.next();
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(all[j].kind), static_cast<uint8_t>(x.kind));
      TEST_ASSERT_EQUAL_UINT32(all[j].cp, x.cp);
      TEST_ASSERT_EQUAL_UINT32(all[j].offset, x.offset);
      TEST_ASSERT_EQUAL_UINT32(all[j].nextOffset, x.nextOffset);
    }
    // e a partir do início do bloco que contém o item, o fluxo chega a ele com os mesmos itens
    if (all[i].kind == ItemKind::End) continue;  // o End em size() é precedido pelo BlockEnd final
    Offset bs = sub.blockStartAtOrBefore(all[i].offset);
    TEST_ASSERT_TRUE(bs <= all[i].offset);
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(sub.seek(bs)));
    Item x;
    do {
      x = sub.next();
    } while (x.kind != ItemKind::End && x.offset < all[i].offset);
    TEST_ASSERT_EQUAL_UINT32(all[i].offset, x.offset);
    TEST_ASSERT_EQUAL_UINT32(all[i].cp, x.cp);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(all[i].kind), static_cast<uint8_t>(x.kind));
  }
}

void test_seek_equivalence_on_fixtures() {
  auto conto = readFile("test/fixtures/txt/pt_conto_utf8.txt");
  checkSeekEquivalence(conto, kLine, Encoding::Utf8, 7);
  checkSeekEquivalence(conto, kBlank, Encoding::Utf8, 7);
  checkSeekEquivalence(readFile("test/fixtures/txt/pt_conto_utf8_crlf.txt"), kBlank, Encoding::Utf8, 5);
  checkSeekEquivalence(readFile("test/fixtures/txt/pt_conto_cp1252.txt"), kLine, Encoding::Cp1252, 11);
  checkSeekEquivalence(readFile("test/fixtures/unit/flow/gutenberg-estilo.txt"), kBlank, Encoding::Utf8, 3);
  checkSeekEquivalence(readFile("test/fixtures/unit/flow/um-paragrafo-por-linha.txt"), kLine, Encoding::Utf8, 13);
  checkSeekEquivalence(readFile("test/fixtures/txt/utf8_invalido.txt"), kLine, Encoding::Utf8, 1);
  checkSeekEquivalence(readFile("test/fixtures/unit/flow/sem-quebras-20k.txt"), kBlank, Encoding::Utf8, 97);
  checkSeekEquivalence(readFile("test/fixtures/unit/flow/sem-quebras-20k.txt"), kLine, Encoding::Utf8, 211);
}

std::vector<char32_t> cpsOf(const std::vector<Item>& items) {
  std::vector<char32_t> v;
  for (const Item& it : items) if (it.kind == ItemKind::Char) v.push_back(it.cp);
  return v;
}

void test_encodings_and_line_endings_of_master_text_agree() {
  Fx master(readFile("test/fixtures/txt/pt_conto_utf8.txt"), kLine);
  auto ref = cpsOf(drain(master.flow));
  TEST_ASSERT_TRUE(ref.size() > 2000);
  Fx bom(readFile("test/fixtures/txt/pt_conto_utf8_bom.txt"), kLine);
  Fx crlf(readFile("test/fixtures/txt/pt_conto_utf8_crlf.txt"), kLine);
  Fx cr(readFile("test/fixtures/txt/pt_conto_utf8_cr.txt"), kLine);
  Fx cp(readFile("test/fixtures/txt/pt_conto_cp1252.txt"), kLine, Encoding::Cp1252);
  TEST_ASSERT_TRUE(ref == cpsOf(drain(bom.flow)));
  TEST_ASSERT_TRUE(ref == cpsOf(drain(crlf.flow)));
  TEST_ASSERT_TRUE(ref == cpsOf(drain(cr.flow)));
  TEST_ASSERT_TRUE(ref == cpsOf(drain(cp.flow)));
}

void test_conto_both_modes_agree() {
  auto d = readFile("test/fixtures/txt/pt_conto_utf8.txt");
  Fx a(d, kLine), b(d, kBlank);
  TEST_ASSERT_EQUAL_STRING(render(drain(a.flow)).c_str(), render(drain(b.flow)).c_str());
}

void test_invalid_utf8_fixture_matches_oracle() {
  Fx fx(readFile("test/fixtures/txt/utf8_invalido.txt"), kLine);
  auto got = cpsOf(drain(fx.flow));
  // Oráculo: o arquivo esperado (UTF-8 válido), sem os \n e espaços finais normalizados pelo fluxo.
  auto exp = readFile("test/fixtures/txt/utf8_invalido.esperado.txt");
  Fx ex(exp, kLine);
  TEST_ASSERT_TRUE(got == cpsOf(drain(ex.flow)));
}

void test_detect_paragraph_mode() {
  auto g = readFile("test/fixtures/unit/flow/gutenberg-estilo.txt");
  TEST_ASSERT_EQUAL(static_cast<int>(kBlank), static_cast<int>(detectParagraphMode(g.data(), g.size())));
  auto p = readFile("test/fixtures/unit/flow/um-paragrafo-por-linha.txt");
  TEST_ASSERT_EQUAL(static_cast<int>(kLine), static_cast<int>(detectParagraphMode(p.data(), p.size())));
  // pt_conto: um parágrafo por linha, sempre com linha em branco entre eles; o veredito é ambíguo, mas os
  // dois modos precisam dar o mesmo fluxo (ver test_conto_both_modes_agree).
  auto n = readFile("test/fixtures/unit/flow/sem-quebras-20k.txt");
  TEST_ASSERT_EQUAL(static_cast<int>(kLine), static_cast<int>(detectParagraphMode(n.data(), 16384)));
  TEST_ASSERT_EQUAL(static_cast<int>(kLine), static_cast<int>(detectParagraphMode(nullptr, 0)));
  // CRLF não muda o veredito; amostra cortada no meio de uma linha ignora a linha parcial.
  std::string s = "curta um\r\ncurta dois\r\n\r\ncurta tres\r\ncurta quatro\r\n\r\nlinha cortada sem fim";
  s += std::string(300, 'x');
  TEST_ASSERT_EQUAL(static_cast<int>(kBlank),
                    static_cast<int>(detectParagraphMode(reinterpret_cast<const uint8_t*>(s.data()), s.size())));
}

// Abertura do livro (issue #3): a janela pode vir preenchida com o começo do arquivo (os 4 KB já lidos
// para o BookId e a detecção); o fluxo não relê o cartão e entrega os mesmos itens.
void test_preloaded_window_skips_first_read() {
  const std::string text = "\xEF\xBB\xBF" "Primeiro par\xC3\xA1grafo.\nSegundo, mais longo que a janela.\n";
  for (size_t pre : {size_t(16), size_t(64)}) {
    std::vector<uint8_t> d = bytes(text);
    BytesFile ref(d), file(d);
    uint8_t w1[64], w2[64];
    TxtFlow a(ref, Encoding::Utf8, kLine, w1, sizeof w1);
    std::memcpy(w2, d.data(), pre);
    TxtFlow b(file, Encoding::Utf8, kLine, w2, sizeof w2, pre);
    TEST_ASSERT_EQUAL_INT(0, file.readCalls);  // o BOM foi conferido na janela pronta
    const auto ia = drain(a), ib = drain(b);
    TEST_ASSERT_EQUAL_size_t(ia.size(), ib.size());
    for (size_t i = 0; i < ia.size(); ++i) {
      TEST_ASSERT_EQUAL_UINT32(ia[i].cp, ib[i].cp);
      TEST_ASSERT_EQUAL_UINT32(ia[i].offset, ib[i].offset);
    }
  }
}

void test_seek_past_end_and_io_error() {
  Fx fx("abc", kLine);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::End), static_cast<int>(fx.flow.seek(10)));
  TEST_ASSERT_EQUAL(static_cast<int>(ItemKind::End), static_cast<int>(fx.flow.next().kind));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(fx.flow.seek(1)));
  TEST_ASSERT_EQUAL_UINT32('b', fx.flow.next().cp);

  std::string big(500, 'a');
  std::vector<uint8_t> d = bytes(big);
  BytesFile bf(d, /*failAfterFirst=*/true);
  uint8_t w[16];
  TxtFlow t(bf, Encoding::Utf8, kLine, w, sizeof w);
  auto items = drain(t);
  TEST_ASSERT_EQUAL(static_cast<int>(ItemKind::End), static_cast<int>(items.back().kind));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError), static_cast<int>(t.lastError()));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_line_per_paragraph_splits_on_each_newline);
  RUN_TEST(test_line_per_paragraph_skips_blank_lines);
  RUN_TEST(test_blank_mode_joins_lines_with_space_and_splits_on_blank_line);
  RUN_TEST(test_blank_mode_blank_line_with_spaces_and_collapse);
  RUN_TEST(test_crlf_equals_lf);
  RUN_TEST(test_crlf_offsets);
  RUN_TEST(test_lone_cr_is_newline);
  RUN_TEST(test_utf8_multibyte_offsets);
  RUN_TEST(test_invalid_utf8_becomes_replacement_one_byte);
  RUN_TEST(test_cp1252_offsets_are_bytes);
  RUN_TEST(test_bom_is_skipped);
  RUN_TEST(test_empty_and_whitespace_only_files);
  RUN_TEST(test_block_start_normal_paragraphs);
  RUN_TEST(test_forced_cut_in_file_without_newlines);
  RUN_TEST(test_forced_cut_is_independent_of_paragraph_mode_and_crlf);
  RUN_TEST(test_seek_equivalence_on_fixtures);
  RUN_TEST(test_encodings_and_line_endings_of_master_text_agree);
  RUN_TEST(test_conto_both_modes_agree);
  RUN_TEST(test_invalid_utf8_fixture_matches_oracle);
  RUN_TEST(test_detect_paragraph_mode);
  RUN_TEST(test_seek_past_end_and_io_error);
  RUN_TEST(test_preloaded_window_skips_first_read);
  return UNITY_END();
}
