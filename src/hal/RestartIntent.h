// Intenção de reinício (fase 3, ADR-0009 §8): o modo rede sai com esp_restart (devolve o heap inteiro) e o
// boot seguinte volta ao que o usuário fazia — a biblioteca na mesma coleção, o livro na mesma posição ou o
// livro recém-baixado. Fica na RTC_NOINIT (sobrevive ao esp_restart, não ao corte de energia), com magic e
// soma de conferência, e só vale se o último reset foi por software (panic/WDT/brownout descartam).
#pragma once
#include <stdint.h>

namespace cyd::hal {

enum class IntentKind : uint8_t { None, Library, Book };

struct RestartIntent {
  IntentKind kind = IntentKind::None;
  bool useOffset = false;  // Book: abrir na posição (chapter/offset); false = progresso salvo do livro
  uint16_t chapter = 0;
  uint32_t offset = 0;
  char path[160] = {0};  // Library: pasta (/books/...); Book: caminho do livro
};

// Grava a intenção (o chamador reinicia logo depois).
void saveRestartIntent(const RestartIntent& in);
// Consome a intenção gravada: true e `out` se havia uma válida e o reset foi por software. Sempre apaga.
bool takeRestartIntent(RestartIntent& out);

}  // namespace cyd::hal
