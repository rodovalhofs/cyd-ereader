#pragma once
// Parser OPDS 1.x (Atom) em streaming (ADR-0009 §7). Alimentado com pedaços de qualquer tamanho (do corpo
// HTTP), preenche uma opds::Page do chamador. Usa um tokenizador XML próprio e mínimo (sem DTD, sem
// namespaces de verdade: casa pelo nome local), sem heap:
//   - atributos que não interessam (ex.: URIs data: de vários KB do Gutenberg) passam sem ser guardados;
//   - cada campo tem teto (Feed.h) e é truncado em fronteira de UTF-8 com "…";
//   - aninhamento > kMaxDepth -> Corrupt; entradas além de kMaxEntries são contadas e descartadas;
//   - UTF-8 inválido vira U+FFFD; ISO-8859-1/windows-1252 (HTTP ou <?xml encoding?>) são convertidos.
// Memória do parser: ~0,9 KB (sizeof(FeedParser)) + a Page (~7,2 KB).
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "net/Http.h"
#include "opds/Feed.h"
#include "opds/XmlScanner.h"

namespace cyd::opds {

class FeedParser : private detail::XmlHandler {
 public:
  explicit FeedParser(Page& page);
  void reset();  // limpa a página também

  // charset do Content-Type HTTP ("" = desconhecido; o <?xml encoding?> vale se não houver).
  void setCharset(const char* charset);

  // Ok = quer mais; End = o elemento raiz fechou (o resto pode ser ignorado); Corrupt = XML inválido ou
  // fundo demais; Unsupported = não é um feed Atom (HTML, OPDS 2 em JSON...) ou codificação desconhecida.
  // Resultados diferentes de Ok são definitivos. As entradas completas até o erro ficam na página.
  Status feed(const uint8_t* data, size_t n);
  // Fim dos dados. Ok se o documento fechou; Truncated se foi cortado (entradas completas ficam);
  // Empty se não veio nenhum elemento; ou o erro anterior.
  Status finish();

 private:
  enum class Field : uint8_t { None, FeedTitle, Title, Author, Summary, Language };
  enum class Attr : uint8_t { None, Href, Rel, Type, Length, Encoding };
  enum class Charset : uint8_t { Utf8, Latin1 };

  // XmlHandler
  void startElement(const char* local) override;
  void attrBegin(const char* local) override;
  void attrData(const char* data, size_t n) override;
  void attrEnd() override;
  void startElementEnd(bool selfClosing) override;
  void endElement(const char* local) override;
  void text(const char* data, size_t n) override;
  void entityText(const char* utf8, size_t n) override;

  void applyCharset(const char* name);
  void beginEntry();
  void endEntry();
  void beginCapture(Field f, Text* target, size_t max);
  void captureBytes(const char* data, size_t n);
  void captureByte(uint8_t b);
  void htmlByte(uint8_t b);
  void emitUtf8(const char* p, size_t n);
  void commitCapture();
  void endLink();
  bool storeHref(const char* href, size_t n, Text& out);
  size_t arenaLimit() const;

  friend class Opds2Parser;  // fala com este parser pelos eventos Atom (XmlHandler) e escreve na mesma Page
  Page& page_;
  detail::XmlScanner xml_;
  Status result_ = Status::Ok;
  Charset charset_ = Charset::Utf8;
  bool charsetFromHttp_ = false;
  bool entityUtf8_ = false;  // bytes vindos de uma entidade: já são UTF-8, mesmo num documento Latin-1
  bool badCharset_ = false;
  bool notOpds_ = false;

  // Estrutura.
  enum class Elem : uint8_t { Other, XmlDecl, Link, Content, Title, Name, Language };
  Elem pending_ = Elem::Other;  // elemento cujos atributos estão chegando
  bool inEntry_ = false;
  bool skipEntry_ = false;
  bool entryOverflow_ = false;
  bool inAuthor_ = false;
  bool htmlContent_ = false;
  uint16_t depth_ = 0;       // profundidade do elemento atual (raiz = 1)
  uint16_t entryDepth_ = 0;
  uint16_t entryMark_ = 0;   // arena no início da entrada (para desfazer)
  Entry cur_;

  // Captura de texto (uma por vez).
  Field field_ = Field::None;
  Text* target_ = nullptr;
  uint16_t capDepth_ = 0;
  uint16_t capStart_ = 0;
  uint16_t capLen_ = 0;
  uint16_t capLimit_ = 0;     // teto efetivo (campo ou arena)
  bool capByArena_ = false;   // o teto efetivo é o da arena
  bool capTruncated_ = false;
  bool capPendingSpace_ = false;
  // content/summary type="html": marcação escapada dentro do texto.
  bool htmlInTag_ = false;
  bool htmlInEnt_ = false;
  uint8_t htmlLen_ = 0;
  char htmlBuf_[12] = {0};
  // UTF-8 incremental.
  uint8_t u8Need_ = 0;
  uint8_t u8Len_ = 0;
  uint8_t u8Lo_ = 0x80, u8Hi_ = 0xBF;
  char u8Buf_[4] = {0};

  // Atributos do elemento atual.
  Attr attr_ = Attr::None;
  bool hrefTooLong_ = false;
  uint16_t hrefLen_ = 0;
  uint8_t relLen_ = 0, typeLen_ = 0, lenLen_ = 0;
  char href_[kMaxHref] = {0};
  char rel_[64] = {0};
  char type_[80] = {0};
  char length_[12] = {0};
};

class Opds2Parser;

enum class FeedFormat : uint8_t { Unknown, Atom, Opds2 };

// Qual parser lê o corpo: Content-Type application/opds+json ou application/json -> Opds2; senão o
// primeiro caractere que não é branco ('{' -> Opds2, outro -> Atom). Unknown: só brancos até aqui.
FeedFormat detectFeedFormat(const char* contentType, const uint8_t* data, size_t n);

// Liga o parser do feed ao HttpResponseParser: confere status e tipo, escolhe o parser (detectFeedFormat),
// repassa o charset e o corpo. Sem opds2, OPDS 2 é recusado como conteúdo inesperado.
class FeedSink : public net::HttpBodySink {
 public:
  explicit FeedSink(FeedParser& parser, Opds2Parser* opds2 = nullptr) : parser_(parser), opds2_(opds2) {}
  Status onHead(const net::HttpHead& head) override;  // 3xx -> End; != 200 -> Unsupported (HttpStatus)
  Status onBody(const uint8_t* data, size_t n) override;
  Status finish();  // chame depois do End do HttpResponseParser
  net::NetError error() const { return error_; }
  FeedFormat format() const { return format_; }

 private:
  Status useOpds2();

  FeedParser& parser_;
  Opds2Parser* opds2_;
  net::NetError error_ = net::NetError::None;
  FeedFormat format_ = FeedFormat::Unknown;
  bool done_ = false;
};

}  // namespace cyd::opds
