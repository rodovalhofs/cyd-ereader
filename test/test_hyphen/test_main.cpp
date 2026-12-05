#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "hyphen/Liang.h"
#include "text/Utf8.h"

using namespace cyd;
using namespace cyd::hyphen;

namespace {
std::u32string u32(const char* utf8) {
  std::u32string out;
  const auto* p = reinterpret_cast<const uint8_t*>(utf8);
  size_t len = 0;
  while (p[len]) ++len;
  size_t pos = 0;
  while (pos < len) out.push_back(text::decodeUtf8(p, len, pos));
  return out;
}

// Palavra com os pontos de quebra marcados por '-' (ex.: "pa-la-vra").
std::string hyph(const layout::Hyphenator& h, const char* word) {
  std::u32string w = u32(word);
  uint8_t out[32];
  const uint8_t n = h.breaks(w.data(), static_cast<uint8_t>(w.size()), out, sizeof(out));
  std::string s;
  uint8_t k = 0;
  for (size_t i = 0; i < w.size(); ++i) {
    if (k < n && out[k] == i) {
      s += '|';
      ++k;
    }
    char b[4];
    s.append(b, text::encodeUtf8(w[i], b));
  }
  return s;
}
}  // namespace

void test_portuguese_words() {
  LiangHyphenator h(patternsForLanguage("pt-BR"));
  // Quebras conferidas à mão contra os padrões hyph-pt (com lefthyphenmin 2 e righthyphenmin 3).
  TEST_ASSERT_EQUAL_STRING("pa|la|vra", hyph(h, "palavra").c_str());
  TEST_ASSERT_EQUAL_STRING("co|ra|ção", hyph(h, "coração").c_str());
  TEST_ASSERT_EQUAL_STRING("hi|fe|ni|za|ção", hyph(h, "hifenização").c_str());
  TEST_ASSERT_EQUAL_STRING("car|roça", hyph(h, "carroça").c_str());
  TEST_ASSERT_EQUAL_STRING("pás|saro", hyph(h, "pássaro").c_str());
  TEST_ASSERT_EQUAL_STRING("in|fe|liz|mente", hyph(h, "infelizmente").c_str());
  TEST_ASSERT_EQUAL_STRING("psi|co|lo|gia", hyph(h, "psicologia").c_str());
  TEST_ASSERT_EQUAL_STRING("de|sen|vol|vi|mento", hyph(h, "desenvolvimento").c_str());
  TEST_ASSERT_EQUAL_STRING("guer|reiro", hyph(h, "guerreiro").c_str());
}

void test_minimum_left_and_right() {
  LiangHyphenator h(patternsForLanguage("pt"));
  TEST_ASSERT_EQUAL_STRING("casa", hyph(h, "casa").c_str());  // ca-sa violaria o mínimo de 3 à direita
  TEST_ASSERT_EQUAL_STRING("carro", hyph(h, "carro").c_str());
  TEST_ASSERT_EQUAL_STRING("água", hyph(h, "água").c_str());  // á-gua violaria o mínimo de 2 à esquerda
}

void test_uppercase_and_punctuation() {
  LiangHyphenator h(patternsForLanguage("pt"));
  TEST_ASSERT_EQUAL_STRING("CO|RA|ÇÃO", hyph(h, "CORAÇÃO").c_str());
  TEST_ASSERT_EQUAL_STRING("«pa|la|vra»,", hyph(h, "«palavra»,").c_str());
}

void test_soft_hyphen_overrides_patterns() {
  LiangHyphenator h(patternsForLanguage("pt"));
  // Com U+00AD só valem esses pontos (quebra depois do hífen suave), sem mínimos.
  TEST_ASSERT_EQUAL_STRING("ca\xC2\xAD|sa", hyph(h, "ca\xC2\xAD" "sa").c_str());
  TEST_ASSERT_EQUAL_STRING("pala\xC2\xAD|vra", hyph(h, "pala\xC2\xAD" "vra").c_str());
}

void test_explicit_hyphen_breaks_after_it() {
  LiangHyphenator h(patternsForLanguage("pt"));
  TEST_ASSERT_EQUAL_STRING("guarda-|chuva", hyph(h, "guarda-chuva").c_str());
  TEST_ASSERT_EQUAL_STRING("pa|la|vra-|chave", hyph(h, "palavra-chave").c_str());
}

void test_without_patterns_only_soft_and_explicit_hyphens() {
  LiangHyphenator h(nullptr);
  TEST_ASSERT_EQUAL_STRING("palavra", hyph(h, "palavra").c_str());
  TEST_ASSERT_EQUAL_STRING("well-|known", hyph(h, "well-known").c_str());
  TEST_ASSERT_EQUAL_STRING("hy\xC2\xAD|phen", hyph(h, "hy\xC2\xAD" "phen").c_str());
}

void test_language_selection() {
  TEST_ASSERT_NOT_NULL(patternsForLanguage("pt"));
  TEST_ASSERT_NOT_NULL(patternsForLanguage("PT-br"));
  TEST_ASSERT_NOT_NULL(patternsForLanguage("pt_PT"));
  TEST_ASSERT_NOT_NULL(patternsForLanguage("por"));
  TEST_ASSERT_NULL(patternsForLanguage("en"));
  TEST_ASSERT_NULL(patternsForLanguage("ptx"));
  TEST_ASSERT_NULL(patternsForLanguage(""));
  TEST_ASSERT_NULL(patternsForLanguage(nullptr));
}

void test_respects_max_and_long_words() {
  LiangHyphenator h(patternsForLanguage("pt"));
  std::u32string w = u32("hifenização");
  uint8_t out[2];
  TEST_ASSERT_EQUAL(2, h.breaks(w.data(), static_cast<uint8_t>(w.size()), out, 2));
  TEST_ASSERT_EQUAL(2, out[0]);
  TEST_ASSERT_EQUAL(4, out[1]);
  std::u32string longWord;
  for (int i = 0; i < 25; ++i) longWord += U"pa";
  for (int i = 0; i < 50; ++i) longWord += U"la";  // 150 letras: maior que o limite de segmento
  uint8_t many[64];
  TEST_ASSERT_EQUAL(0, h.breaks(longWord.data(), static_cast<uint8_t>(longWord.size()), many, 64));
  TEST_ASSERT_EQUAL(0, h.breaks(nullptr, 0, many, 64));
}

void test_matches_independent_oracle_on_story_words() {
  // oracle_words.txt: gerado por make_oracle.py (Liang ingênuo em Python sobre o .tex, sem o trie).
  std::ifstream in("test/test_hyphen/oracle_words.txt");
  TEST_ASSERT_TRUE(in.good());
  LiangHyphenator h(patternsForLanguage("pt"));
  std::string expected;
  int count = 0;
  while (std::getline(in, expected)) {
    std::string plain;
    for (char c : expected)
      if (c != '|') plain += c;
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expected.c_str(), hyph(h, plain.c_str()).c_str(), plain.c_str());
    ++count;
  }
  TEST_ASSERT_TRUE(count > 200);
}

void test_patterns_are_compact() {
  const Patterns* p = patternsForLanguage("pt");
  printf("padroes pt: %u bytes na flash\n", static_cast<unsigned>(p->flashBytes));
  TEST_ASSERT_TRUE(p->flashBytes <= 1536);
  TEST_ASSERT_EQUAL(2, p->leftMin);
  TEST_ASSERT_EQUAL(3, p->rightMin);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_portuguese_words);
  RUN_TEST(test_minimum_left_and_right);
  RUN_TEST(test_uppercase_and_punctuation);
  RUN_TEST(test_soft_hyphen_overrides_patterns);
  RUN_TEST(test_explicit_hyphen_breaks_after_it);
  RUN_TEST(test_without_patterns_only_soft_and_explicit_hyphens);
  RUN_TEST(test_language_selection);
  RUN_TEST(test_respects_max_and_long_words);
  RUN_TEST(test_matches_independent_oracle_on_story_words);
  RUN_TEST(test_patterns_are_compact);
  return UNITY_END();
}
