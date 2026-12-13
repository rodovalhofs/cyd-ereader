// Testes de lib/keyboard (fase 3): layout do teclado na tela (sem buracos nem sobreposição, 240 px de
// largura em cada linha), toque -> tecla, Shift, páginas, apagar em UTF-8 e limite de tamanho.
#include <unity.h>

#include <cstring>
#include <set>
#include <string>

#include "keyboard/Keyboard.h"

using namespace cyd::kbd;

namespace {

const Page kPages[] = {Page::Letters, Page::Accents, Page::Symbols, Page::Symbols2};

void goTo(Keyboard& k, Page p) {
  for (int guard = 0; k.page() != p && guard < 8; ++guard) {
    for (size_t i = 0; i < k.keyCount(); ++i) {
      const KeyKind kind = k.key(i).kind;
      const bool want = (p == Page::Letters && kind == KeyKind::ToLetters) ||
                        (p == Page::Accents && kind == KeyKind::ToAccents) ||
                        (p == Page::Symbols && kind == KeyKind::ToSymbols) ||
                        (p == Page::Symbols2 && kind == KeyKind::ToSymbols2);
      if (want) {
        k.press(i);
        break;
      }
    }
    if (k.page() != p && p == Page::Symbols2) {  // 2ª página de símbolos só a partir da 1ª
      for (size_t i = 0; i < k.keyCount(); ++i)
        if (k.key(i).kind == KeyKind::ToSymbols) k.press(i);
    }
  }
  TEST_ASSERT_TRUE(k.page() == p);
}

// Cada pixel da área do teclado (y >= kTop) cai em exatamente uma tecla.
void test_layout_tiles_the_area() {
  Keyboard k;
  for (Page p : kPages) {
    goTo(k, p);
    for (int16_t yy = kTop; yy < kTop + 5 * kRowH; yy += 2) {
      for (int16_t x = 0; x < kWidth; ++x) {
        int hits = 0;
        for (size_t i = 0; i < k.keyCount(); ++i) hits += k.key(i).contains(x, yy) ? 1 : 0;
        TEST_ASSERT_EQUAL_MESSAGE(1, hits, "pixel sem tecla ou com duas");
      }
    }
    TEST_ASSERT_EQUAL(-1, k.keyAt(120, kTop - 1));
    TEST_ASSERT_EQUAL(-1, k.keyAt(240, kTop + 10));
  }
}

void test_key_centers_map_back() {
  Keyboard k;
  for (Page p : kPages) {
    goTo(k, p);
    for (size_t i = 0; i < k.keyCount(); ++i) {
      const Key& key = k.key(i);
      TEST_ASSERT_EQUAL(int(i), k.keyAt(int16_t(key.x + key.w / 2), int16_t(key.y + key.h / 2)));
      TEST_ASSERT_EQUAL(int(i), k.keyAt(key.x, key.y));                                     // canto de cima
      TEST_ASSERT_EQUAL(int(i), k.keyAt(int16_t(key.x + key.w - 1), int16_t(key.y + key.h - 1)));  // de baixo
      TEST_ASSERT_TRUE(key.h >= 40);
      TEST_ASSERT_TRUE(key.w >= 24);
      if (key.kind != KeyKind::Char) TEST_ASSERT_TRUE(key.w >= 36);
    }
  }
}

// Todos os ASCII imprimíveis podem ser digitados (senhas).
void test_all_printable_ascii_reachable() {
  std::set<std::string> typed;
  Keyboard k;
  for (Page p : kPages) {
    goTo(k, p);
    for (size_t i = 0; i < k.keyCount(); ++i) {
      const Key& key = k.key(i);
      if (key.kind == KeyKind::Char) {
        typed.insert(key.text);
        char up[8];
        typed.insert(upperOf(key.text, up, sizeof up));
      }
      if (key.kind == KeyKind::Space) typed.insert(" ");
    }
  }
  for (char c = 0x20; c < 0x7F; ++c) {
    const std::string s(1, c);
    TEST_ASSERT_TRUE_MESSAGE(typed.count(s) == 1, s.c_str());
  }
}

void test_typing_and_shift() {
  Keyboard k(32);
  // "q" em (12, 140), Shift em (18, 220), "a" em (12, 180).
  TEST_ASSERT_EQUAL(Action::Typed, k.tap(12, 140));
  TEST_ASSERT_EQUAL(Action::Redraw, k.tap(18, 220));  // Shift uma vez
  TEST_ASSERT_TRUE(k.shift() == ShiftState::Once);
  TEST_ASSERT_EQUAL(Action::Redraw, k.tap(12, 180));  // "A" e o Shift solta (redesenha minúsculas)
  TEST_ASSERT_EQUAL(Action::Typed, k.tap(12, 180));   // "a"
  TEST_ASSERT_EQUAL_STRING("qAa", k.text());
  k.tap(18, 220);
  k.tap(18, 220);  // trava
  TEST_ASSERT_TRUE(k.shift() == ShiftState::Lock);
  TEST_ASSERT_EQUAL(Action::Typed, k.tap(12, 180));
  TEST_ASSERT_EQUAL(Action::Typed, k.tap(228, 180));  // "Ç"
  TEST_ASSERT_EQUAL_STRING("qAaA\xC3\x87", k.text());
  k.tap(18, 220);  // solta
  TEST_ASSERT_TRUE(k.shift() == ShiftState::Off);
  TEST_ASSERT_EQUAL(Action::Typed, k.tap(140, 260));  // espaço
  TEST_ASSERT_EQUAL_STRING("qAaA\xC3\x87 ", k.text());
}

void test_accents_and_backspace() {
  Keyboard k(32);
  goTo(k, Page::Accents);
  k.tap(12, 140);   // á
  k.tap(84, 140);   // ã
  k.tap(18, 220);   // Shift
  k.tap(12, 180);   // Ó
  TEST_ASSERT_EQUAL_STRING("\xC3\xA1\xC3\xA3\xC3\x93", k.text());
  TEST_ASSERT_EQUAL(6, k.length());
  TEST_ASSERT_EQUAL(Action::Deleted, k.tap(222, 220));  // apaga o "Ó" inteiro (2 bytes)
  TEST_ASSERT_EQUAL_STRING("\xC3\xA1\xC3\xA3", k.text());
  k.tap(222, 220);
  k.tap(222, 220);
  TEST_ASSERT_EQUAL_STRING("", k.text());
  TEST_ASSERT_EQUAL(Action::None, k.tap(222, 220));
}

void test_upper_mapping() {
  char b[8];
  TEST_ASSERT_EQUAL_STRING("Z", upperOf("z", b, sizeof b));
  TEST_ASSERT_EQUAL_STRING("\xC3\x89", upperOf("\xC3\xA9", b, sizeof b));  // é -> É
  TEST_ASSERT_EQUAL_STRING("\xC3\xB7", upperOf("\xC3\xB7", b, sizeof b));  // ÷ fica
  TEST_ASSERT_EQUAL_STRING("\xC5\xB8", upperOf("\xC3\xBF", b, sizeof b));  // ÿ -> Ÿ
  TEST_ASSERT_EQUAL_STRING("1", upperOf("1", b, sizeof b));
  TEST_ASSERT_EQUAL_STRING("\xC2\xBF", upperOf("\xC2\xBF", b, sizeof b));
}

void test_max_length_and_reset() {
  Keyboard k(3);
  k.tap(12, 140);
  k.tap(12, 140);
  goTo(k, Page::Accents);
  TEST_ASSERT_EQUAL(Action::Full, k.tap(12, 140));  // "á" (2 B) não cabe no 3º byte
  goTo(k, Page::Letters);
  TEST_ASSERT_EQUAL(Action::Typed, k.tap(12, 140));
  TEST_ASSERT_EQUAL(Action::Full, k.tap(12, 140));
  TEST_ASSERT_EQUAL_STRING("qqq", k.text());
  k.reset("\xC3\xA1\xC3\xA1", 3);  // inicial maior que o limite: corta sem partir
  TEST_ASSERT_EQUAL_STRING("\xC3\xA1", k.text());
  TEST_ASSERT_TRUE(k.page() == Page::Letters);
  // Senha digitada e apagada pela metade: o reset não deixa resto nenhum no buffer.
  Keyboard s;
  for (int i = 0; i < 8; ++i) s.tap(12, 140);
  for (int i = 0; i < 4; ++i) TEST_ASSERT_EQUAL(Action::Deleted, s.tap(222, 220));
  s.reset("");
  for (size_t i = 0; i <= kMaxText; ++i) TEST_ASSERT_EQUAL_CHAR(0, s.text()[i]);
}

void test_ok_cancel_and_pages() {
  Keyboard k;
  TEST_ASSERT_EQUAL(Action::Cancel, k.tap(60, 300));
  TEST_ASSERT_EQUAL(Action::Ok, k.tap(180, 300));
  TEST_ASSERT_EQUAL(Action::Redraw, k.tap(24, 260));  // ?123
  TEST_ASSERT_TRUE(k.page() == Page::Symbols);
  k.tap(12, 140);  // "1"
  k.tap(18, 220);  // =\<
  TEST_ASSERT_TRUE(k.page() == Page::Symbols2);
  k.tap(84, 140);  // "\"
  TEST_ASSERT_EQUAL_STRING("1\\", k.text());
  char b[8];
  TEST_ASSERT_EQUAL_STRING("abc", k.label(k.key(size_t(k.keyAt(24, 260))), b, sizeof b));
  TEST_ASSERT_EQUAL(Action::Redraw, k.tap(24, 260));
  TEST_ASSERT_TRUE(k.page() == Page::Letters);
}

void test_pop_utf8() {
  char s[16] = "a\xF0\x9F\x98\x80";
  size_t n = std::strlen(s);
  TEST_ASSERT_TRUE(popUtf8(s, n));
  TEST_ASSERT_EQUAL_STRING("a", s);
  TEST_ASSERT_TRUE(popUtf8(s, n));
  TEST_ASSERT_FALSE(popUtf8(s, n));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_layout_tiles_the_area);
  RUN_TEST(test_key_centers_map_back);
  RUN_TEST(test_all_printable_ascii_reachable);
  RUN_TEST(test_typing_and_shift);
  RUN_TEST(test_accents_and_backspace);
  RUN_TEST(test_upper_mapping);
  RUN_TEST(test_max_length_and_reset);
  RUN_TEST(test_ok_cancel_and_pages);
  RUN_TEST(test_pop_utf8);
  return UNITY_END();
}
