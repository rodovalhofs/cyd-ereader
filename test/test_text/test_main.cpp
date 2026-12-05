// Testes de lib/text (arquitetura §16.5 item 1): Utf8, Cp1252, detectEncoding, compareTitles.
//
// Fixtures: o diretório de trabalho do `pio test` costuma ser a raiz do projeto, mas não dependemos
// disso: tentamos "test/fixtures/..." (relativo ao cwd) e, se não abrir, o caminho relativo a este
// arquivo (__FILE__ -> ../fixtures/...), que funciona com qualquer cwd.
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "text/Collation.h"
#include "text/Cp1252.h"
#include "text/Encoding.h"
#include "text/Utf8.h"

using namespace cyd::text;

namespace {
bool tryRead(const std::string& path, std::string& out) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  out.clear();
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return true;
}

std::string fixture(const char* rel) {
  std::string out;
  if (tryRead(std::string("test/fixtures/") + rel, out)) return out;
  std::string here = __FILE__;
  size_t cut = here.find_last_of("/\\");
  if (cut != std::string::npos) {
    std::string base = here.substr(0, cut) + "/../fixtures/";
    if (tryRead(base + rel, out)) return out;
  }
  TEST_FAIL_MESSAGE("fixture nao encontrada");
  return out;
}

const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }
const uint8_t* u8(const char* s) { return reinterpret_cast<const uint8_t*>(s); }

// Decodifica tudo e recodifica em UTF-8 (válido).
std::string roundTrip(const uint8_t* b, size_t len) {
  std::string out;
  size_t pos = 0;
  while (pos < len) {
    char tmp[4];
    out.append(tmp, encodeUtf8(decodeUtf8(b, len, pos), tmp));
  }
  return out;
}

char32_t dec1(const char* s, size_t len, size_t& pos) {
  pos = 0;
  return decodeUtf8(u8(s), len, pos);
}
}  // namespace

// ---- Utf8 ----
void test_utf8_valid_lengths_1_to_4() {
  size_t pos;
  TEST_ASSERT_EQUAL_UINT32(0x41, dec1("A", 1, pos));
  TEST_ASSERT_EQUAL_size_t(1, pos);
  TEST_ASSERT_EQUAL_UINT32(0xE7, dec1("\xC3\xA7", 2, pos));  // ç
  TEST_ASSERT_EQUAL_size_t(2, pos);
  TEST_ASSERT_EQUAL_UINT32(0x20AC, dec1("\xE2\x82\xAC", 3, pos));  // €
  TEST_ASSERT_EQUAL_size_t(3, pos);
  TEST_ASSERT_EQUAL_UINT32(0x1F600, dec1("\xF0\x9F\x98\x80", 4, pos));
  TEST_ASSERT_EQUAL_size_t(4, pos);
  TEST_ASSERT_EQUAL_UINT32(0x10FFFF, dec1("\xF4\x8F\xBF\xBF", 4, pos));
  TEST_ASSERT_EQUAL_UINT32(0x7F, dec1("\x7F", 1, pos));
  TEST_ASSERT_EQUAL_UINT32(0x80, dec1("\xC2\x80", 2, pos));
  TEST_ASSERT_EQUAL_UINT32(0x7FF, dec1("\xDF\xBF", 2, pos));
  TEST_ASSERT_EQUAL_UINT32(0x800, dec1("\xE0\xA0\x80", 3, pos));
  TEST_ASSERT_EQUAL_UINT32(0xFFFF, dec1("\xEF\xBF\xBF", 3, pos));
  TEST_ASSERT_EQUAL_UINT32(0x10000, dec1("\xF0\x90\x80\x80", 4, pos));
}

void test_utf8_decodes_from_middle_position() {
  const char* s = "a\xC3\xA7z";
  size_t pos = 1;
  TEST_ASSERT_EQUAL_UINT32(0xE7, decodeUtf8(u8(s), 4, pos));
  TEST_ASSERT_EQUAL_size_t(3, pos);
  TEST_ASSERT_EQUAL_UINT32('z', decodeUtf8(u8(s), 4, pos));
  TEST_ASSERT_EQUAL_size_t(4, pos);
}

void test_utf8_stray_continuation_and_forbidden_bytes() {
  size_t pos;
  const char* bad[] = {"\x80", "\xBF", "\xF5", "\xFE", "\xFF", "\xC0", "\xC1"};
  for (const char* b : bad) {
    TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1(b, 1, pos));
    TEST_ASSERT_EQUAL_size_t(1, pos);
  }
  // seguidos de texto válido: avança só 1 byte e o resto continua decodificável
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xFFz", 2, pos));
  TEST_ASSERT_EQUAL_size_t(1, pos);
}

void test_utf8_overlong_is_replacement() {
  size_t pos;
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xC0\xAF", 2, pos));
  TEST_ASSERT_EQUAL_size_t(1, pos);
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xE0\x80\xAF", 3, pos));  // overlong de 3 bytes
  TEST_ASSERT_EQUAL_size_t(1, pos);
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xF0\x80\x80\xAF", 4, pos));  // overlong de 4 bytes
  TEST_ASSERT_EQUAL_size_t(1, pos);
}

void test_utf8_surrogate_and_above_max_is_replacement() {
  size_t pos;
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xED\xA0\x80", 3, pos));  // U+D800
  TEST_ASSERT_EQUAL_size_t(1, pos);
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xED\xBF\xBF", 3, pos));  // U+DFFF
  TEST_ASSERT_EQUAL_UINT32(0xD7FF, dec1("\xED\x9F\xBF", 3, pos));        // último antes dos surrogates
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1("\xF4\x90\x80\x80", 4, pos));  // U+110000
  TEST_ASSERT_EQUAL_size_t(1, pos);
}

void test_utf8_truncated_never_reads_past_len() {
  // O buffer tem continuações válidas depois de len; o decodificador deve parar em len.
  const char* s = "\xE2\x82\xAC";
  size_t pos;
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1(s, 1, pos));  // só o lead
  TEST_ASSERT_TRUE(pos >= 1 && pos <= 1);
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1(s, 2, pos));  // lead + 1 de 2 continuações
  TEST_ASSERT_TRUE(pos >= 1 && pos <= 2);
  const char* four = "\xF0\x9F\x98\x80";
  TEST_ASSERT_EQUAL_UINT32(kReplacement, dec1(four, 3, pos));
  TEST_ASSERT_TRUE(pos >= 1 && pos <= 3);
  // pos sempre avança e termina: decodificar o resto não pode laçar nem passar de len
  for (size_t len = 1; len <= 3; ++len) {
    size_t p = 0;
    int guard = 0;
    while (p < len && guard++ < 10) decodeUtf8(u8(s), len, p);
    TEST_ASSERT_EQUAL_size_t(len, p);
  }
}

void test_utf8_truncated_followed_by_ascii_advances_over_subpart() {
  // "E2 80" + 'a': FFFD cobrindo o prefixo, depois 'a' intacto (prática do Unicode)
  const std::string s("\xE2\x80" "a", 3);
  size_t pos = 0;
  TEST_ASSERT_EQUAL_UINT32(kReplacement, decodeUtf8(u8(s), s.size(), pos));
  TEST_ASSERT_TRUE(pos >= 1 && pos <= 2);
  TEST_ASSERT_EQUAL_STRING("\xEF\xBF\xBD" "a", roundTrip(u8(s), s.size()).c_str());
}

void test_utf8_fixture_invalid_matches_oracle() {
  std::string in = fixture("txt/utf8_invalido.txt");
  std::string expected = fixture("txt/utf8_invalido.esperado.txt");
  std::string got = roundTrip(u8(in), in.size());
  TEST_ASSERT_EQUAL_size_t(expected.size(), got.size());
  TEST_ASSERT_TRUE(expected == got);
}

void test_utf8_encode_roundtrip_and_sizes() {
  char out[4];
  TEST_ASSERT_EQUAL_size_t(1, encodeUtf8(0x41, out));
  TEST_ASSERT_EQUAL_UINT8(0x41, (uint8_t)out[0]);
  TEST_ASSERT_EQUAL_size_t(2, encodeUtf8(0xE7, out));
  TEST_ASSERT_EQUAL_UINT8_ARRAY("\xC3\xA7", out, 2);
  TEST_ASSERT_EQUAL_size_t(3, encodeUtf8(0x20AC, out));
  TEST_ASSERT_EQUAL_UINT8_ARRAY("\xE2\x82\xAC", out, 3);
  TEST_ASSERT_EQUAL_size_t(4, encodeUtf8(0x1F600, out));
  TEST_ASSERT_EQUAL_UINT8_ARRAY("\xF0\x9F\x98\x80", out, 4);
  // inválidos viram U+FFFD
  TEST_ASSERT_EQUAL_size_t(3, encodeUtf8(0xD800, out));
  TEST_ASSERT_EQUAL_UINT8_ARRAY("\xEF\xBF\xBD", out, 3);
  TEST_ASSERT_EQUAL_size_t(3, encodeUtf8(0x110000, out));
  TEST_ASSERT_EQUAL_UINT8_ARRAY("\xEF\xBF\xBD", out, 3);
}

void test_utf8_encode_decode_every_scalar_roundtrip() {
  for (char32_t cp = 0; cp <= 0x10FFFF; cp += (cp < 0x3000 ? 1 : 97)) {
    if (cp >= 0xD800 && cp <= 0xDFFF) continue;
    char out[4];
    size_t n = encodeUtf8(cp, out);
    size_t pos = 0;
    TEST_ASSERT_EQUAL_UINT32(cp, decodeUtf8(u8(out), n, pos));
    TEST_ASSERT_EQUAL_size_t(n, pos);
  }
}

// ---- Cp1252 ----
void test_cp1252_ascii_and_latin1_identity() {
  for (int b = 0; b < 0x80; ++b) TEST_ASSERT_EQUAL_UINT32(b, decodeCp1252((uint8_t)b));
  for (int b = 0xA0; b <= 0xFF; ++b) TEST_ASSERT_EQUAL_UINT32(b, decodeCp1252((uint8_t)b));
}

void test_cp1252_80_9F_table() {
  // Tabela oficial Microsoft/WHATWG (windows-1252), literal independente do código.
  const uint32_t expected[32] = {
      0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
      0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
      0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
      0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
  for (int i = 0; i < 32; ++i) TEST_ASSERT_EQUAL_UINT32(expected[i], decodeCp1252((uint8_t)(0x80 + i)));
}

void test_cp1252_named_cases() {
  TEST_ASSERT_EQUAL_UINT32(0x20AC, decodeCp1252(0x80));
  TEST_ASSERT_EQUAL_UINT32(0x201C, decodeCp1252(0x93));
  TEST_ASSERT_EQUAL_UINT32(0x201D, decodeCp1252(0x94));
  TEST_ASSERT_EQUAL_UINT32(0x2013, decodeCp1252(0x96));
  TEST_ASSERT_EQUAL_UINT32(kReplacement, decodeCp1252(0x81));
  TEST_ASSERT_EQUAL_UINT32(kReplacement, decodeCp1252(0x8D));
  TEST_ASSERT_EQUAL_UINT32(kReplacement, decodeCp1252(0x8F));
  TEST_ASSERT_EQUAL_UINT32(kReplacement, decodeCp1252(0x90));
  TEST_ASSERT_EQUAL_UINT32(kReplacement, decodeCp1252(0x9D));
}

void test_cp1252_fixture_equals_utf8_master() {
  std::string cp = fixture("txt/pt_conto_cp1252.txt");
  std::string master = fixture("txt/pt_conto_utf8.txt");
  std::string out;
  for (unsigned char c : cp) {
    char tmp[4];
    out.append(tmp, encodeUtf8(decodeCp1252(c), tmp));
  }
  TEST_ASSERT_TRUE(out == master);
}

void test_cp1252_iso8859_fixture_has_no_replacement() {
  std::string iso = fixture("txt/pt_conto_iso8859-1.txt");
  for (unsigned char c : iso) TEST_ASSERT_NOT_EQUAL_UINT32(kReplacement, decodeCp1252(c));
}

// ---- detectEncoding ----
void test_bom_length() {
  TEST_ASSERT_EQUAL_size_t(3, utf8BomLength(u8("\xEF\xBB\xBF" "abc"), 6));
  TEST_ASSERT_EQUAL_size_t(0, utf8BomLength(u8("abc"), 3));
  TEST_ASSERT_EQUAL_size_t(0, utf8BomLength(u8("\xEF\xBB"), 2));
  TEST_ASSERT_EQUAL_size_t(0, utf8BomLength(u8("\xEF\xBB\xBE"), 3));
  TEST_ASSERT_EQUAL_size_t(0, utf8BomLength(u8(""), 0));
}

void test_detect_ascii_empty_and_bom_are_utf8() {
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8("hello"), 5, true));
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8(""), 0, true));
  // BOM vence mesmo com bytes inválidos depois
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8("\xEF\xBB\xBF" "a\xE9"), 5, true));
}

void test_detect_valid_utf8() {
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8("cora\xC3\xA7\xC3\xA3o"), 8, true));
}

void test_detect_cp1252_only_invalid() {
  // "coração" em CP1252: E7 E3 isolados
  TEST_ASSERT_EQUAL((int)Encoding::Cp1252, (int)detectEncoding(u8("cora\xE7\xE3o"), 7, true));
  TEST_ASSERT_EQUAL((int)Encoding::Cp1252, (int)detectEncoding(u8("\x93hi\x94"), 4, true));
}

void test_detect_mixed_is_utf8() {
  // uma sequência válida (ç) e um byte inválido
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8("\xC3\xA7 \xE9"), 4, true));
}

// ADR-0005 §7 (revisado): uma maiúscula acentuada colada a uma pontuação CP1252 forma um par UTF-8 válido
// por acaso ("IRMÃ”" = C3 94, "CAFÉ”" = C9 94). Um par desses não pode decidir o arquivo: vale a proporção
// (UTF-8 só se as sequências multibyte válidas forem >= 1/4 das inválidas).
void test_detect_cp1252_with_accidental_valid_pair_is_cp1252() {
  // “Vem, IRMÃ” disse ela, com emoção. A canção não está à venda.”  (CP1252: 1 par válido, 9 inválidos)
  const char* irma = "\x93Vem, IRM\xC3\x94 disse ela, com emo\xE7\xE3o. A can\xE7\xE3o n\xE3o est\xE1 \xE0 venda.\x94";
  TEST_ASSERT_EQUAL((int)Encoding::Cp1252, (int)detectEncoding(u8(irma), strlen(irma), true));
  // “CAFÉ” é ótimo, não? Então vamos à padaria.”  (CP1252: 1 par válido, 7 inválidos)
  const char* cafe = "\x93" "CAF\xC9\x94 \xE9 \xF3timo, n\xE3o? Ent\xE3o vamos \xE0 padaria.\x94";
  TEST_ASSERT_EQUAL((int)Encoding::Cp1252, (int)detectEncoding(u8(cafe), strlen(cafe), true));
}

void test_detect_utf8_with_few_bad_bytes_stays_utf8() {
  // UTF-8 com muitos acentos e um byte estragado: continua UTF-8 (o byte vira U+FFFD na leitura).
  const char* s = "cora\xC3\xA7\xC3\xA3o, a\xC3\xA7\xC3\xA3o, emo\xC3\xA7\xC3\xA3o \xE9 f\xC3\xA1" "cil";
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8(s), strlen(s), true));
}

void test_detect_truncated_tail_depends_on_atEof() {
  // ASCII + "ã" cortado no meio (só o lead C3), sem nenhuma outra sequência
  const char* s = "cora" "\xC3";
  // amostra do meio do arquivo: o corte é ignorado -> nada inválido -> UTF-8
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8(s), 5, false));
  // fim do arquivo: o lead órfão é inválido e não há multibyte válido -> CP1252
  TEST_ASSERT_EQUAL((int)Encoding::Cp1252, (int)detectEncoding(u8(s), 5, true));
  // 3 bytes cortados com 2 presentes
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8("a\xE2\x80"), 3, false));
  // com multibyte válido antes e corte no fim: UTF-8 nos dois casos
  const char* t = "\xC3\xA7" "a\xE2\x80";
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8(t), 5, false));
  TEST_ASSERT_EQUAL((int)Encoding::Utf8, (int)detectEncoding(u8(t), 5, true));
}

void test_detect_truncation_only_ignored_at_very_end() {
  // inválido no meio continua inválido mesmo com atEof=false
  TEST_ASSERT_EQUAL((int)Encoding::Cp1252, (int)detectEncoding(u8("a\xE9" "b\xC3"), 4, false));
}

void test_detect_fixtures() {
  struct Case { const char* file; Encoding enc; } cases[] = {
      {"txt/pt_conto_utf8.txt", Encoding::Utf8},
      {"txt/pt_conto_utf8_bom.txt", Encoding::Utf8},
      {"txt/pt_conto_utf8_crlf.txt", Encoding::Utf8},
      {"txt/pt_conto_cp1252.txt", Encoding::Cp1252},
      {"txt/pt_conto_iso8859-1.txt", Encoding::Cp1252},
      {"txt/utf8_invalido.txt", Encoding::Utf8},  // mistura de válidas e inválidas
      {"txt/charset_latin1_latinA_tipografia.txt", Encoding::Utf8},
      {"txt/vazio.txt", Encoding::Utf8},
      {"txt/so_espacos.txt", Encoding::Utf8},
  };
  for (const Case& c : cases) {
    std::string d = fixture(c.file);
    size_t n = d.size() < 16384 ? d.size() : 16384;
    TEST_ASSERT_EQUAL_MESSAGE((int)c.enc, (int)detectEncoding(u8(d), n, d.size() <= 16384), c.file);
  }
}

void test_bom_fixture_is_bom_plus_master() {
  std::string bom = fixture("txt/pt_conto_utf8_bom.txt");
  std::string master = fixture("txt/pt_conto_utf8.txt");
  TEST_ASSERT_EQUAL_size_t(3, utf8BomLength(u8(bom), bom.size()));
  TEST_ASSERT_TRUE(bom.substr(3) == master);
}

// ---- compareTitles ----
static int sgn(int v) { return (v > 0) - (v < 0); }

void test_collation_order_alice_alvaro_bruno() {
  TEST_ASSERT_TRUE(compareTitles("Alice", "\xC3\x81lvaro") < 0);
  TEST_ASSERT_TRUE(compareTitles("\xC3\x81lvaro", "Bruno") < 0);
  TEST_ASSERT_TRUE(compareTitles("Alice", "Bruno") < 0);
  TEST_ASSERT_TRUE(compareTitles("Bruno", "Alice") > 0);
}

void test_collation_case_and_accent_folding() {
  TEST_ASSERT_TRUE(compareTitles("\xC3\xA7" "a", "da") < 0);   // ça < da (ç ~ c)
  TEST_ASSERT_TRUE(compareTitles("\xC3\xA7" "a", "ba") > 0);   // ça > ba
  TEST_ASSERT_TRUE(compareTitles("\xC3\x87" "a", "ca") != 0);  // empate de dobra -> desempata por byte
  TEST_ASSERT_TRUE(compareTitles("Zebra", "abacaxi") > 0);     // caixa não manda
  TEST_ASSERT_TRUE(compareTitles("\xC3\x89" "pico", "Fim") < 0);  // Épico < Fim
  TEST_ASSERT_TRUE(compareTitles("\xC3\xA9" "pico", "Dom") > 0);
  TEST_ASSERT_TRUE(compareTitles("\xC5\x81" "\xC3\xB3" "d\xC5\xBA", "Lodz") != 0);  // Łódź ~ Lodz
  TEST_ASSERT_TRUE(compareTitles("\xC5\x81" "\xC3\xB3" "d\xC5\xBA", "Loe") < 0);
}

void test_collation_tie_is_bytewise_and_antisymmetric() {
  const char* a = "Cafe";
  const char* b = "caf\xC3\xA9";
  TEST_ASSERT_TRUE(compareTitles(a, b) != 0);
  TEST_ASSERT_EQUAL_INT(-sgn(compareTitles(a, b)), sgn(compareTitles(b, a)));
  TEST_ASSERT_EQUAL_INT(0, compareTitles("igual", "igual"));
  TEST_ASSERT_EQUAL_INT(0, compareTitles("", ""));
  TEST_ASSERT_TRUE(compareTitles("", "a") < 0);
  TEST_ASSERT_TRUE(compareTitles("ab", "abc") < 0);  // prefixo vem antes
}

void test_collation_invalid_utf8_does_not_crash() {
  TEST_ASSERT_TRUE(compareTitles("a\xFF" "b", "ab") != 0);
  TEST_ASSERT_TRUE(compareTitles("a\xC3", "a") > 0);
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_utf8_valid_lengths_1_to_4);
  RUN_TEST(test_utf8_decodes_from_middle_position);
  RUN_TEST(test_utf8_stray_continuation_and_forbidden_bytes);
  RUN_TEST(test_utf8_overlong_is_replacement);
  RUN_TEST(test_utf8_surrogate_and_above_max_is_replacement);
  RUN_TEST(test_utf8_truncated_never_reads_past_len);
  RUN_TEST(test_utf8_truncated_followed_by_ascii_advances_over_subpart);
  RUN_TEST(test_utf8_fixture_invalid_matches_oracle);
  RUN_TEST(test_utf8_encode_roundtrip_and_sizes);
  RUN_TEST(test_utf8_encode_decode_every_scalar_roundtrip);
  RUN_TEST(test_cp1252_ascii_and_latin1_identity);
  RUN_TEST(test_cp1252_80_9F_table);
  RUN_TEST(test_cp1252_named_cases);
  RUN_TEST(test_cp1252_fixture_equals_utf8_master);
  RUN_TEST(test_cp1252_iso8859_fixture_has_no_replacement);
  RUN_TEST(test_bom_length);
  RUN_TEST(test_detect_ascii_empty_and_bom_are_utf8);
  RUN_TEST(test_detect_valid_utf8);
  RUN_TEST(test_detect_cp1252_only_invalid);
  RUN_TEST(test_detect_mixed_is_utf8);
  RUN_TEST(test_detect_cp1252_with_accidental_valid_pair_is_cp1252);
  RUN_TEST(test_detect_utf8_with_few_bad_bytes_stays_utf8);
  RUN_TEST(test_detect_truncated_tail_depends_on_atEof);
  RUN_TEST(test_detect_truncation_only_ignored_at_very_end);
  RUN_TEST(test_detect_fixtures);
  RUN_TEST(test_bom_fixture_is_bom_plus_master);
  RUN_TEST(test_collation_order_alice_alvaro_bruno);
  RUN_TEST(test_collation_case_and_accent_folding);
  RUN_TEST(test_collation_tie_is_bytewise_and_antisymmetric);
  RUN_TEST(test_collation_invalid_utf8_does_not_crash);
  return UNITY_END();
}
