#include "keyboard/Keyboard.h"

#include <cstring>

namespace cyd::kbd {
namespace {

constexpr int16_t kK = 24;  // tecla de caractere
constexpr int16_t y(int row) { return int16_t(kTop + row * kRowH); }

#define C(col, row, t) Key{int16_t((col) * kK), y(row), kK, kRowH, KeyKind::Char, t}
// Linha 2: [função 36] + 7 teclas de 24 a partir de x = 36 + [Apagar 36].
#define C2(i, t) Key{int16_t(36 + (i) * kK), y(2), kK, kRowH, KeyKind::Char, t}
#define BOTTOM                                                                          \
  Key{0, y(4), 120, kRowH, KeyKind::Cancel, "Cancelar"}, Key{120, y(4), 120, kRowH, KeyKind::Ok, "OK"}

const Key kLetters[] = {
    C(0, 0, "q"), C(1, 0, "w"), C(2, 0, "e"), C(3, 0, "r"), C(4, 0, "t"),
    C(5, 0, "y"), C(6, 0, "u"), C(7, 0, "i"), C(8, 0, "o"), C(9, 0, "p"),
    C(0, 1, "a"), C(1, 1, "s"), C(2, 1, "d"), C(3, 1, "f"), C(4, 1, "g"),
    C(5, 1, "h"), C(6, 1, "j"), C(7, 1, "k"), C(8, 1, "l"), C(9, 1, "\xC3\xA7"),
    Key{0, y(2), 36, kRowH, KeyKind::Shift, "Shift"},
    C2(0, "z"), C2(1, "x"), C2(2, "c"), C2(3, "v"), C2(4, "b"), C2(5, "n"), C2(6, "m"),
    Key{204, y(2), 36, kRowH, KeyKind::Backspace, "<"},
    Key{0, y(3), 48, kRowH, KeyKind::ToSymbols, "?123"},
    Key{48, y(3), 48, kRowH, KeyKind::ToAccents, "\xC3\xA1\xC3\xA9"},
    Key{96, y(3), 96, kRowH, KeyKind::Space, "espa\xC3\xA7o"},
    Key{192, y(3), kK, kRowH, KeyKind::Char, "."},
    Key{216, y(3), kK, kRowH, KeyKind::Char, "-"},
    BOTTOM,
};

const Key kAccents[] = {
    C(0, 0, "\xC3\xA1"), C(1, 0, "\xC3\xA0"), C(2, 0, "\xC3\xA2"), C(3, 0, "\xC3\xA3"), C(4, 0, "\xC3\xA4"),
    C(5, 0, "\xC3\xA9"), C(6, 0, "\xC3\xA8"), C(7, 0, "\xC3\xAA"), C(8, 0, "\xC3\xAB"), C(9, 0, "\xC3\xAD"),
    C(0, 1, "\xC3\xB3"), C(1, 1, "\xC3\xB2"), C(2, 1, "\xC3\xB4"), C(3, 1, "\xC3\xB5"), C(4, 1, "\xC3\xB6"),
    C(5, 1, "\xC3\xBA"), C(6, 1, "\xC3\xB9"), C(7, 1, "\xC3\xBB"), C(8, 1, "\xC3\xBC"), C(9, 1, "\xC3\xA7"),
    Key{0, y(2), 36, kRowH, KeyKind::Shift, "Shift"},
    C2(0, "\xC3\xAC"), C2(1, "\xC3\xAE"), C2(2, "\xC3\xAF"), C2(3, "\xC3\xB1"), C2(4, "\xC3\xBD"),
    C2(5, "\xC2\xBF"), C2(6, "\xC2\xA1"),
    Key{204, y(2), 36, kRowH, KeyKind::Backspace, "<"},
    Key{0, y(3), 48, kRowH, KeyKind::ToSymbols, "?123"},
    Key{48, y(3), 48, kRowH, KeyKind::ToLetters, "abc"},
    Key{96, y(3), 96, kRowH, KeyKind::Space, "espa\xC3\xA7o"},
    Key{192, y(3), kK, kRowH, KeyKind::Char, ","},
    Key{216, y(3), kK, kRowH, KeyKind::Char, "'"},
    BOTTOM,
};

const Key kSymbols[] = {
    C(0, 0, "1"), C(1, 0, "2"), C(2, 0, "3"), C(3, 0, "4"), C(4, 0, "5"),
    C(5, 0, "6"), C(6, 0, "7"), C(7, 0, "8"), C(8, 0, "9"), C(9, 0, "0"),
    C(0, 1, "@"), C(1, 1, "#"), C(2, 1, "$"), C(3, 1, "%"), C(4, 1, "&"),
    C(5, 1, "*"), C(6, 1, "("), C(7, 1, ")"), C(8, 1, "-"), C(9, 1, "+"),
    Key{0, y(2), 36, kRowH, KeyKind::ToSymbols2, "=\\<"},
    C2(0, "!"), C2(1, "\""), C2(2, "'"), C2(3, ":"), C2(4, ";"), C2(5, "/"), C2(6, "?"),
    Key{204, y(2), 36, kRowH, KeyKind::Backspace, "<"},
    Key{0, y(3), 48, kRowH, KeyKind::ToLetters, "abc"},
    Key{48, y(3), 48, kRowH, KeyKind::ToAccents, "\xC3\xA1\xC3\xA9"},
    Key{96, y(3), 96, kRowH, KeyKind::Space, "espa\xC3\xA7o"},
    Key{192, y(3), kK, kRowH, KeyKind::Char, ","},
    Key{216, y(3), kK, kRowH, KeyKind::Char, "."},
    BOTTOM,
};

const Key kSymbols2[] = {
    C(0, 0, "~"), C(1, 0, "`"), C(2, 0, "|"), C(3, 0, "\\"), C(4, 0, "{"),
    C(5, 0, "}"), C(6, 0, "["), C(7, 0, "]"), C(8, 0, "<"), C(9, 0, ">"),
    C(0, 1, "^"), C(1, 1, "_"), C(2, 1, "="), C(3, 1, "\xC2\xA2"), C(4, 1, "\xC2\xA3"),
    C(5, 1, "\xC2\xA5"), C(6, 1, "\xC2\xA7"), C(7, 1, "\xC2\xB0"), C(8, 1, "\xC2\xAB"), C(9, 1, "\xC2\xBB"),
    Key{0, y(2), 36, kRowH, KeyKind::ToSymbols, "?123"},
    C2(0, "\xC2\xB7"), C2(1, "\xC2\xAC"), C2(2, "\xC2\xA9"), C2(3, "\xC2\xAE"), C2(4, "\xC2\xB1"),
    C2(5, "\xC2\xB5"), C2(6, "\xC2\xA8"),
    Key{204, y(2), 36, kRowH, KeyKind::Backspace, "<"},
    Key{0, y(3), 48, kRowH, KeyKind::ToLetters, "abc"},
    Key{48, y(3), 48, kRowH, KeyKind::ToAccents, "\xC3\xA1\xC3\xA9"},
    Key{96, y(3), 96, kRowH, KeyKind::Space, "espa\xC3\xA7o"},
    Key{192, y(3), kK, kRowH, KeyKind::Char, ","},
    Key{216, y(3), kK, kRowH, KeyKind::Char, "."},
    BOTTOM,
};

#undef C
#undef C2
#undef BOTTOM

struct PageKeys {
  const Key* keys;
  size_t n;
};

PageKeys keysOf(Page p) {
  switch (p) {
    case Page::Letters: return {kLetters, sizeof kLetters / sizeof kLetters[0]};
    case Page::Accents: return {kAccents, sizeof kAccents / sizeof kAccents[0]};
    case Page::Symbols: return {kSymbols, sizeof kSymbols / sizeof kSymbols[0]};
    case Page::Symbols2: return {kSymbols2, sizeof kSymbols2 / sizeof kSymbols2[0]};
  }
  return {kLetters, 0};
}

}  // namespace

const char* upperOf(const char* s, char* out, size_t cap) {
  if (cap == 0) return out;
  const auto* u = reinterpret_cast<const uint8_t*>(s);
  size_t n = std::strlen(s);
  if (n + 1 > cap) n = cap - 1;
  std::memcpy(out, s, n);
  out[n] = '\0';
  if (n == 1 && u[0] >= 'a' && u[0] <= 'z') {
    out[0] = char(u[0] - 'a' + 'A');
  } else if (n == 2 && u[0] == 0xC3 && u[1] >= 0xA0 && u[1] <= 0xBE && u[1] != 0xB7) {
    out[1] = char(u[1] - 0x20);  // U+00E0..U+00FE -> U+00C0..U+00DE (menos ÷)
  } else if (n == 2 && u[0] == 0xC3 && u[1] == 0xBF && cap >= 3) {
    out[0] = char(0xC5);  // ÿ -> Ÿ (U+0178)
    out[1] = char(0xB8);
  }
  return out;
}

bool popUtf8(char* s, size_t& len) {
  if (len == 0) return false;
  do {
    --len;
  } while (len > 0 && (uint8_t(s[len]) & 0xC0) == 0x80);
  s[len] = '\0';
  return true;
}

Keyboard::Keyboard(size_t maxBytes) : max_(maxBytes > kMaxText ? kMaxText : maxBytes) {}

void Keyboard::reset(const char* initial, size_t maxBytes) {
  if (maxBytes) max_ = maxBytes > kMaxText ? kMaxText : maxBytes;
  page_ = Page::Letters;
  shift_ = ShiftState::Off;
  len_ = 0;
  // O texto pode ser uma senha: apaga o buffer inteiro (volatile: o compilador não elimina a escrita).
  volatile char* v = text_;
  for (size_t i = 0; i < sizeof text_; ++i) v[i] = 0;
  if (initial) {
    size_t n = std::strlen(initial);
    if (n > max_) {
      n = max_;
      while (n > 0 && (uint8_t(initial[n]) & 0xC0) == 0x80) --n;  // não parte o caractere
    }
    std::memcpy(text_, initial, n);
    text_[n] = '\0';
    len_ = n;
  }
}

size_t Keyboard::keyCount() const { return keysOf(page_).n; }
const Key& Keyboard::key(size_t i) const { return keysOf(page_).keys[i]; }

int Keyboard::keyAt(int16_t x, int16_t yy) const {
  const PageKeys pk = keysOf(page_);
  for (size_t i = 0; i < pk.n; ++i)
    if (pk.keys[i].contains(x, yy)) return int(i);
  return -1;
}

const char* Keyboard::label(const Key& k, char* buf, size_t cap) const {
  if (k.kind == KeyKind::Char && upper()) return upperOf(k.text, buf, cap);
  return k.text;
}

bool Keyboard::append(const char* s) {
  const size_t n = std::strlen(s);
  if (len_ + n > max_) return false;
  std::memcpy(text_ + len_, s, n + 1);
  len_ += n;
  return true;
}

Action Keyboard::tap(int16_t x, int16_t yy) {
  const int i = keyAt(x, yy);
  return i < 0 ? Action::None : press(size_t(i));
}

Action Keyboard::press(size_t i) {
  if (i >= keyCount()) return Action::None;
  const Key& k = key(i);
  switch (k.kind) {
    case KeyKind::Char: {
      char buf[8];
      const bool wasOnce = shift_ == ShiftState::Once;
      if (!append(label(k, buf, sizeof buf))) return Action::Full;
      if (wasOnce) {
        shift_ = ShiftState::Off;
        return Action::Redraw;  // as letras voltam a minúsculas: redesenha o teclado
      }
      return Action::Typed;
    }
    case KeyKind::Space:
      return append(" ") ? Action::Typed : Action::Full;
    case KeyKind::Backspace:
      return popUtf8(text_, len_) ? Action::Deleted : Action::None;
    case KeyKind::Shift:
      shift_ = shift_ == ShiftState::Off ? ShiftState::Once : shift_ == ShiftState::Once ? ShiftState::Lock : ShiftState::Off;
      return Action::Redraw;
    case KeyKind::ToLetters: page_ = Page::Letters; shift_ = ShiftState::Off; return Action::Redraw;
    case KeyKind::ToAccents: page_ = Page::Accents; shift_ = ShiftState::Off; return Action::Redraw;
    case KeyKind::ToSymbols: page_ = Page::Symbols; shift_ = ShiftState::Off; return Action::Redraw;
    case KeyKind::ToSymbols2: page_ = Page::Symbols2; shift_ = ShiftState::Off; return Action::Redraw;
    case KeyKind::Ok: return Action::Ok;
    case KeyKind::Cancel: return Action::Cancel;
  }
  return Action::None;
}

}  // namespace cyd::kbd
