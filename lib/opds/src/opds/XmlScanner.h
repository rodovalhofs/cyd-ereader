#pragma once
// Tokenizador XML mínimo e privado de lib/opds (não depende de lib/xml de propósito). Push: aceita pedaços
// de qualquer tamanho. Sem heap e sem guardar texto nem valores de atributo: entrega trechos ao handler
// (zero-cópia quando possível), com as entidades predefinidas e as numéricas já decodificadas.
//   - Comentários, PIs (exceto <?xml?>) e DOCTYPE (com subconjunto interno) são pulados; entidades
//     declaradas no DTD NÃO são expandidas (sem "billion laughs").
//   - <![CDATA[...]]> vira texto. Nomes passam como nome local (sem o prefixo), truncados em kMaxName.
//   - Confere se a tag de fechamento casa com a de abertura por um hash de 16 bits do nome (128 B de pilha
//     de nomes em vez de 64 x 40 B).
//   - <?xml ...?> é entregue como um elemento vazio de nome "?xml" (para o atributo encoding).
#include <cstddef>
#include <cstdint>
#include "core/Status.h"

namespace cyd::opds::detail {

// Decodifica a referência `&name;` (sem & e ;): predefinidas do XML, &nbsp; e numéricas (&#N; &#xH;).
// Escreve UTF-8 em out (até 4 bytes) e devolve o tamanho; 0 se desconhecida/malformada. Numéricas
// inválidas (0, controles, surrogates, > U+10FFFF) viram U+FFFD.
size_t decodeEntity(const char* name, size_t n, char out[4]);
size_t encodeUtf8(uint32_t cp, char out[4]);

class XmlHandler {
 public:
  virtual ~XmlHandler() = default;
  virtual void startElement(const char* local) = 0;
  virtual void attrBegin(const char* local) = 0;
  virtual void attrData(const char* data, size_t n) = 0;
  virtual void attrEnd() = 0;
  virtual void startElementEnd(bool selfClosing) = 0;  // depois de selfClosing vem endElement
  virtual void endElement(const char* local) = 0;
  virtual void text(const char* data, size_t n) = 0;
  // Texto de uma entidade já decodificada: sempre UTF-8, qualquer que seja a codificação do documento.
  virtual void entityText(const char* utf8, size_t n) { text(utf8, n); }
};

class XmlScanner {
 public:
  static constexpr size_t kMaxName = 40;
  static constexpr uint16_t kMaxDepth = 64;

  XmlScanner() { reset(); }
  void reset();
  // Ok; End quando o elemento raiz fecha (o resto é ignorado); Corrupt (malformado ou fundo demais);
  // Unsupported (BOM de UTF-16/32).
  Status feed(const uint8_t* data, size_t n, XmlHandler& h);
  // Ok se a raiz fechou; Empty se nenhum elemento apareceu; Truncated se parou no meio.
  Status finish() const;
  uint16_t depth() const { return depth_; }

 private:
  enum class St : uint8_t {
    Bom, Text, TagOpen, StartName, AttrsWait, AttrName, AttrEq, AttrQuote, AttrValue, SelfClose, PiClose,
    EndName, EndWait, Bang, Comment, CData, Decl, Pi, Entity
  };

  Status fail(Status s) { st_ = St::Text; result_ = s; return s; }
  void emitEntity(XmlHandler& h);

  St st_ = St::Bom;
  St entityReturn_ = St::Text;  // estado de onde veio o '&'
  Status result_ = Status::Ok;
  uint16_t depth_ = 0;
  bool rootSeen_ = false;
  bool rootClosed_ = false;
  bool isXmlDecl_ = false;
  char quote_ = 0;
  uint8_t nameLen_ = 0;
  uint8_t attrLen_ = 0;
  uint8_t entLen_ = 0;
  uint8_t bomLen_ = 0;
  uint8_t bangLen_ = 0;
  uint8_t dashes_ = 0;    // '-' seguidos (comentário) / ']' seguidos (CDATA) / '?' (PI)
  uint16_t declDepth_ = 0;
  char declQuote_ = 0;
  uint16_t hashes_[kMaxDepth] = {0};  // hash do nome de cada elemento aberto
  char name_[kMaxName + 1] = {0};
  char attr_[kMaxName + 1] = {0};
  char ent_[12] = {0};
  char bang_[8] = {0};
};

}  // namespace cyd::opds::detail
