#pragma once
// Teclado na tela (fase 3): senha do Wi-Fi e busca nos catálogos. Puro: layout (retângulos em coordenadas de
// tela, retrato 240 x 320), mapeamento do toque para a tecla e edição do texto em UTF-8. A tela
// (src/ui/KeyboardView) só desenha o que está aqui.
//
// Layout (5 linhas de 40 px a partir de y = kTop; QWERTY com o "ç" no lugar do ABNT2):
//   letras:   q w e r t y u i o p | a s d f g h j k l ç | [Shift] z x c v b n m [Apagar]
//             [?123] [áé] [espaço] [.] [-] | [Cancelar] [OK]
//   acentos:  á à â ã ä é è ê ë í | ó ò ô õ ö ú ù û ü ç | [Shift] ì î ï ñ ý ¿ ¡ [Apagar] | [?123] [abc] ...
//   símbolos: 1..0 | @ # $ % & * ( ) - + | [=\<] ! " ' : ; / ? [Apagar] | [abc] [áé] [espaço] [,] [.]
//   símbolos 2: ~ ` | \ { } [ ] < > | ^ _ = ¢ £ ¥ § ° « » | [?123] · ¬ © ® ± µ ¨ [Apagar]
// Os 95 ASCII imprimíveis estão nas páginas (senhas). As teclas de letra têm 24 x 40 px: menos que o alvo de
// 40 x 40 do RNF-12, a exceção consciente de um QWERTY em 240 px (as de função têm >= 36 px de largura).
// Shift: um toque = a próxima letra maiúscula; dois = trava; três = solta.
#include <cstddef>
#include <cstdint>

namespace cyd::kbd {

constexpr int16_t kTop = 120;
constexpr int16_t kRowH = 40;
constexpr int16_t kWidth = 240;
constexpr size_t kMaxText = 96;  // bytes (SSID 32, senha WPA 63, busca)

enum class KeyKind : uint8_t { Char, Shift, Backspace, Space, ToLetters, ToAccents, ToSymbols, ToSymbols2, Ok, Cancel };
enum class Page : uint8_t { Letters, Accents, Symbols, Symbols2 };
enum class ShiftState : uint8_t { Off, Once, Lock };
enum class Action : uint8_t { None, Typed, Deleted, Redraw, Ok, Cancel, Full };

struct Key {
  int16_t x, y, w, h;
  KeyKind kind;
  const char* text;  // Char: o caractere em minúscula (UTF-8); demais: rótulo curto
  bool contains(int16_t px, int16_t py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// Maiúscula de um caractere (ASCII e Latin-1 com acento; ÿ -> Ÿ). Outros voltam iguais. out >= 4 bytes + NUL.
const char* upperOf(const char* utf8, char* out, size_t cap);

class Keyboard {
 public:
  explicit Keyboard(size_t maxBytes = kMaxText);
  void reset(const char* initial = "", size_t maxBytes = 0);  // maxBytes 0 = mantém

  Page page() const { return page_; }
  ShiftState shift() const { return shift_; }
  bool upper() const { return shift_ != ShiftState::Off; }

  size_t keyCount() const;          // da página atual
  const Key& key(size_t i) const;   // da página atual
  int keyAt(int16_t x, int16_t y) const;  // índice ou -1
  // Rótulo a desenhar (letras em maiúscula com o Shift).
  const char* label(const Key& k, char* buf, size_t cap) const;

  Action tap(int16_t x, int16_t y);
  Action press(size_t i);

  const char* text() const { return text_; }
  size_t length() const { return len_; }
  size_t maxBytes() const { return max_; }

 private:
  bool append(const char* s);
  Page page_ = Page::Letters;
  ShiftState shift_ = ShiftState::Off;
  size_t max_;
  size_t len_ = 0;
  char text_[kMaxText + 1] = {0};
};

// Apaga o último caractere UTF-8 inteiro de s (len atualizado). false se vazio.
bool popUtf8(char* s, size_t& len);

}  // namespace cyd::kbd
