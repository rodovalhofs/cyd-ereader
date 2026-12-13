// Intenção de reinício (ADR-0009, issue #45): o que um app deixa para o outro na troca Leitor <-> Rede, que é um
// esp_restart. Leitor -> Rede: a tela da Rede a abrir (netTarget) e para onde voltar (kind/path/posição). Rede ->
// Leitor: a biblioteca na mesma coleção, o livro na mesma posição ou o livro recém-baixado.
//
// Até a 1.0.0 ficava na RTC_NOINIT, cujo endereço o linker escolhe por app: um RTC_DATA_ATTR só do Leitor deslocou
// a seção em 4 B e cada app passou a ler a intenção do outro como lixo. Agora o canal é um blob na NVS (chave
// "intent" do NvsStore), com formato próprio, versão e soma. Esta lib não toca a NVS: roda e é testada no PC.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace cyd::handoff {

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

// Por que a intenção lida não vale (Ok = vale). Toda leitura apaga o blob, valendo ou não.
enum class Verdict : uint8_t {
  Ok,
  Empty,             // não havia intenção
  NotSoftwareReset,  // o boot não veio de um esp_restart (energia, panic, WDT, brownout, sono): é velha
  BadMagic,
  BadVersion,  // outro formato (outra versão do firmware no outro slot)
  BadSum,      // corrompida
  BadField,    // tipo/tela/posição fora da faixa
  BadPath,     // caminho sem terminador
};

constexpr size_t kWireSize = 180;  // mudou o tamanho ou a ordem dos campos: suba kVersion em Intent.cpp

void encode(const RestartIntent& in, uint8_t (&out)[kWireSize]);
// Só escreve `out` se devolver Ok. softwareReset: esp_reset_reason() == ESP_RST_SW.
Verdict decode(const uint8_t* buf, size_t len, bool softwareReset, RestartIntent& out);

// Rede: para onde o "Sair" volta. A origem que o Leitor deixou (sem a tela da Rede); sem intenção válida, a raiz
// da biblioteca.
RestartIntent exitIntent(Verdict v, const RestartIntent& received);

// Para a serial: "tipo=livro pos=1 cap=3 off=1234 caminho=\"/books/a.epub\"" (sem a tela).
void describe(const RestartIntent& in, char* out, size_t cap);
const char* name(Verdict v);
const char* name(IntentKind k);
const char* name(NetTarget t);

}  // namespace cyd::handoff
