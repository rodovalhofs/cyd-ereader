#pragma once
// Tokenizador JSON mínimo e privado de lib/opds, no mesmo estilo do XmlScanner. Push: aceita pedaços de
// qualquer tamanho. Memória fixa (56 B, sem heap): não guarda strings de valor, entrega trechos ao handler
// (zero-cópia quando não há escape) com os escapes já decodificados para UTF-8:
//   - \uXXXX com pares surrogate vira o ponto de código; surrogate solto vira U+FFFD;
//   - chaves ficam num buffer de kMaxKey bytes; uma chave maior é cortada em fronteira de UTF-8 (e, por
//     ser longa, nunca casa com as chaves curtas que o parser procura);
//   - números e true/false/null são validados pela gramática da RFC 8259; o texto do número vai ao handler;
//   - aninhamento > kMaxDepth, sintaxe inválida ou controle cru dentro de string -> Corrupt;
//   - BOM UTF-8 antes do valor raiz é tolerado (a RFC 8259 permite ignorar).
// O UTF-8 cru das strings não é validado aqui (o FeedParser troca sequências inválidas por U+FFFD).
#include <cstddef>
#include <cstdint>
#include "core/Status.h"

namespace cyd::opds::detail {

enum class JsonValue : uint8_t { Object, Array, String, Number, Literal };

class JsonHandler {
 public:
  virtual ~JsonHandler() = default;
  // Começo de um valor. key = chave do membro (nullptr dentro de lista e na raiz).
  virtual void begin(const char* key, JsonValue v) = 0;
  // Pedaços de string (UTF-8, escapes decodificados) ou do texto de um número, como veio.
  virtual void data(const char* d, size_t n) = 0;
  virtual void end() = 0;  // fim do valor aberto mais recente
};

class JsonScanner {
 public:
  static constexpr uint8_t kMaxDepth = 32;
  static constexpr size_t kMaxKey = 32;

  JsonScanner() { reset(); }
  void reset();
  // Ok; End quando o valor raiz termina (o resto é ignorado); Corrupt (malformado ou fundo demais).
  Status feed(const uint8_t* data, size_t n, JsonHandler& h);
  // Ok se o valor raiz terminou; Empty se só veio branco; Truncated se parou no meio.
  Status finish(JsonHandler& h);
  uint8_t depth() const { return depth_; }

 private:
  enum class St : uint8_t { Value, FirstValue, FirstKey, Key, Colon, Next, Str, Esc, Hex, Num, Lit, Done };

  Status fail() { result_ = Status::Corrupt; return result_; }
  void out(JsonHandler& h, const char* d, size_t n);
  void flushHigh(JsonHandler& h);
  void unicode(JsonHandler& h, uint16_t u);
  void close(JsonHandler& h);  // fim de um valor: volta ao contêiner (ou termina a raiz)

  St st_ = St::Value;
  Status result_ = Status::Ok;
  bool started_ = false;
  bool inKey_ = false;
  bool hasKey_ = false;  // key_ vale para o próximo valor
  bool keyCut_ = false;
  uint8_t depth_ = 0;
  uint8_t keyLen_ = 0;
  uint8_t hex_ = 0;
  uint8_t num_ = 0;  // subestado do número
  uint8_t litPos_ = 0;
  uint8_t lit_ = 0;  // índice em true/false/null (um ponteiro custaria 8 B no nativo)
  uint16_t cp_ = 0;
  uint16_t high_ = 0;   // surrogate alto esperando o baixo
  uint32_t arrays_ = 0;  // bit d-1 = o contêiner na profundidade d é lista
  char key_[kMaxKey + 1] = {0};
};

}  // namespace cyd::opds::detail
