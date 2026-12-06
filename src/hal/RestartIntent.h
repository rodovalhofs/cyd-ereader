// Intenção de reinício (fase 3, ADR-0009): a troca entre os dois firmwares da placa (Leitor no app0, Rede no
// app1; hal/AppSlots.h) é um esp_restart, e o boot do outro app continua o que o usuário fazia. Leitor -> Rede:
// a tela da Rede a abrir (netTarget) e para onde voltar (kind/path/posição). Rede -> Leitor: a biblioteca na
// mesma coleção, o livro na mesma posição ou o livro recém-baixado. Fica na RTC_NOINIT (sobrevive ao
// esp_restart, não ao corte de energia), com magic e soma de conferência, e só vale se o último reset foi por
// software (panic/WDT/brownout descartam). Os dois apps da mesma versão leem o mesmo formato; o magic muda
// junto com o formato (um app de outra versão descarta a intenção).
#pragma once
#include <stdint.h>

namespace cyd::hal {

enum class IntentKind : uint8_t { None, Library, Book };
// Tela da Rede pedida pelo Leitor (o Leitor não conhece o netmode::Target da Rede; a Rede converte).
enum class NetTarget : uint8_t { None, Catalogs, Receive, Networks };

struct RestartIntent {
  IntentKind kind = IntentKind::None;
  bool useOffset = false;  // Book: abrir na posição (chapter/offset); false = progresso salvo do livro
  uint16_t chapter = 0;
  uint32_t offset = 0;
  char path[160] = {0};  // Library: pasta (/books/...); Book: caminho do livro
  NetTarget netTarget = NetTarget::None;  // Leitor -> Rede (None: a Rede abre a lista de redes)
};

// Grava a intenção (o chamador reinicia logo depois).
void saveRestartIntent(const RestartIntent& in);
// Consome a intenção gravada: true e `out` se havia uma válida e o reset foi por software. Sempre apaga.
bool takeRestartIntent(RestartIntent& out);

}  // namespace cyd::hal
