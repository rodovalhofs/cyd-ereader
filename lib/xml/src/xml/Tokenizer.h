#pragma once
#include <cstddef>
#include <cstdint>

// Tokenizador XML/XHTML em streaming (estilo SAX), código próprio, tolerante a erro.
//
// Desvio consciente do ADR-0006 §3 (expat com alocador limitado a 16 KB): o tokenizador próprio usa ~1,5 KB
// fixos, sem heap e sem recursão, aceita XHTML mal formado sem abortar (o expat para no primeiro erro de boa
// formação) e resolve entidades HTML nomeadas mesmo sem DOCTYPE — o "risco aberto" do ADR-0006 §3. Não valida,
// não expande entidades declaradas no DTD e nunca busca DTD externo.
//
// Interface (o que o chamador precisa saber):
// - feed() aceita a entrada em pedaços de qualquer tamanho; os eventos não dependem do fatiamento.
// - Entrada em UTF-8 (BOM inicial ignorado). Outras codificações devem ser convertidas antes.
// - Eventos: startElement (nome com prefixo, ex.: "dc:title"; atributos com entidades já resolvidas),
//   endElement (também logo depois do start em <x/>; fechamentos órfãos/cruzados saem como vieram), text (UTF-8,
//   em pedaços; entidades resolvidas; CDATA cru). Comentários, PI e DOCTYPE são descartados.
// - Limites: nome de tag/atributo até kMaxName bytes; valor de atributo até kMaxValue bytes (Attr::truncated);
//   até kMaxAttrs atributos e kAttrBuffer bytes de nomes+valores por tag — o excesso é descartado sem alocar.
// - Recuperação: '<' que não abre tag e '&' que não forma entidade conhecida viram texto literal; referência
//   numérica inválida vira U+FFFD; atributo sem aspas/sem valor é aceito; '<' dentro de uma tag fecha a tag;
//   tag/comentário inacabado no fim é descartado (finish()).
// - A profundidade não é rastreada aqui (o tokenizador não tem pilha): limitar é papel do consumidor.
namespace cyd::xml {
constexpr size_t kMaxName = 64;
constexpr size_t kMaxValue = 255;
constexpr size_t kMaxAttrs = 16;
constexpr size_t kAttrBuffer = 1024;
constexpr size_t kMaxEntity = 32;

struct Attr {
  const char* name;   // terminado em NUL
  const char* value;  // terminado em NUL
  uint16_t valueLen;
  bool truncated;
};

class Handler {
 public:
  virtual ~Handler() = default;
  virtual void startElement(const char* name, const Attr* attrs, size_t count) { (void)name, (void)attrs, (void)count; }
  virtual void endElement(const char* name) { (void)name; }
  virtual void text(const char* data, size_t len) { (void)data, (void)len; }
};

// Parte local de um nome com prefixo ("dc:title" -> "title").
const char* localName(const char* name);
// Code point de uma entidade nomeada (HTML 4 + apos), ou 0 se desconhecida.
char32_t namedEntity(const char* name, size_t len);

class Tokenizer {
 public:
  void reset(Handler& h);
  void feed(const uint8_t* data, size_t len);
  void finish();
  // Quantas recuperações de erro aconteceram (texto literal, tag descartada, valor truncado...).
  uint32_t recoveries() const { return recoveries_; }

 private:
  enum class St : uint8_t {
    Text, Entity, TagOpen, StartName, BeforeAttr, AttrName, AfterAttrName, BeforeValue, ValueQuoted,
    ValueUnquoted, SelfClose, EndName, EndRest, DeclStart, DeclCdata, Comment, CData, Decl, Pi
  };
  struct AttrSlot {
    uint16_t nameOff, valueOff, valueLen;
    bool truncated;
  };
  void out(const char* s, size_t n);  // texto para o Handler, via buffer curto
  void outFlush();
  void entityDone(bool terminated);
  void emitEntityLiteral();
  void attrBegin();
  void attrChar(uint8_t c);
  void attrNameEnd();
  void attrCommit();
  void emitStart(bool selfClosing);
  void emitEnd();
  void nameChar(uint8_t c);

  Handler* h_ = nullptr;
  St st_ = St::Text;
  St entRet_ = St::Text;  // para onde voltar depois da entidade (texto ou valor de atributo)
  uint8_t bom_ = 0;
  uint8_t quote_ = 0;
  uint8_t aux_ = 0;  // traços do comentário, ']' do CDATA, posição em "[CDATA[", profundidade do DOCTYPE
  uint8_t nameLen_ = 0;
  uint8_t entLen_ = 0;
  uint8_t attrCount_ = 0;
  uint8_t outLen_ = 0;
  bool attrValid_ = false;
  bool inValue_ = false;
  uint16_t attrUsed_ = 0;
  uint16_t curName_ = 0, curValue_ = 0, curLen_ = 0;
  bool curTrunc_ = false;
  uint32_t recoveries_ = 0;
  char name_[kMaxName + 1];
  char ent_[kMaxEntity + 1];
  char outBuf_[32];
  AttrSlot slots_[kMaxAttrs];
  char attrBuf_[kAttrBuffer];
};
}  // namespace cyd::xml
