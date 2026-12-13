#pragma once
// Parser OPDS 2.0 (JSON, application/opds+json) em streaming (issue #45). Traduz o JSON nos mesmos eventos
// Atom que o FeedParser já entende e escreve na Page dele: mesma arena, mesmos tetos, mesmo corte em UTF-8
// com "…" e mesma escolha de aquisição (Feed.h), sem duplicar essas regras. Sem heap; memória fixa ~0,6 KB
// (sizeof(Opds2Parser)) além do FeedParser e da Page, que são os da interface.
//   - metadata.title -> título da página; links: "next" -> nextHref; "search" com modelo RFC 6570
//     ({?query}, {&query}, {?query,title,...}) -> searchHref com {searchTerms} (o formato do OpenSearch);
//   - navigation[] (também dentro de groups[]) -> entradas de navegação, qualquer que seja o rel do item;
//   - publications[] (também dentro de groups[]) -> livros: título (string ou mapa de idiomas), autores
//     juntados com ", ", description (HTML) como resumo, idioma e o melhor link de aquisição;
//   - só entram publicações com EPUB/TXT direto por acquisition ou open-access (também os rels curtos
//     "acquisition"/"download" da OPDS 2.0 atual). borrow, buy, sample/preview, subscribe, PDF, áudio e
//     indirectAcquisition que passa por outro formato (DRM) ficam de fora e são contadas em Page::noDownload;
//   - facets, images e metadata/links dos grupos são ignorados. Documento de uma publicação só
//     (application/opds-publication+json) não é feed: Unsupported.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "opds/Feed.h"
#include "opds/JsonScanner.h"
#include "opds/XmlScanner.h"

namespace cyd::opds {

class FeedParser;

class Opds2Parser : private detail::JsonHandler {
 public:
  explicit Opds2Parser(FeedParser& parser);  // escreve na Page do parser, pelas regras dele
  void reset();                              // limpa a página também

  // Como FeedParser::feed: Ok; End quando o objeto raiz fecha; Corrupt (JSON inválido ou fundo demais);
  // Unsupported (raiz que não é objeto, ou sem navigation/publications/groups). Definitivos se != Ok.
  Status feed(const uint8_t* data, size_t n);
  // Como FeedParser::finish: Ok; Truncated (as entradas completas ficam); Empty; ou o erro anterior.
  Status finish();

 private:
  enum class Ctx : uint8_t {
    Skip, Root, FeedMeta, FeedLinks, FeedLink, Navs, Nav, Pubs, Pub, PubMeta, PubLinks, PubLink, Props,
    Indirect, Groups, Group, Title, Authors, Author, Name, Langs, Rels
  };
  enum class Sink : uint8_t { None, Text, Author, Href, Type, Rel, Size, IndType };

  // JsonHandler
  void begin(const char* key, detail::JsonValue v) override;
  void data(const char* d, size_t n) override;
  void end() override;

  void scalar(Ctx parent, const char* key, detail::JsonValue v);
  void endScalar();
  void openText(const char* name, bool html = false);
  void openAuthor();
  void closeAuthor();
  void beginRel();
  void beginEntry(bool pub);
  void endEntry();
  void emitLink(bool nav, bool search);
  void emitHref(bool search);

  FeedParser& parser_;
  detail::XmlHandler& atom_;
  Page& page_;
  detail::JsonScanner json_;
  Status result_ = Status::Ok;
  bool notOpds_ = false;
  bool collections_ = false;  // viu navigation/publications/groups
  bool scalar_ = false;       // o próximo end() é de um escalar
  Sink sink_ = Sink::None;
  const char* closeName_ = nullptr;  // elemento aberto pelo texto atual
  uint8_t depth_ = 0;
  Ctx ctx_[detail::JsonScanner::kMaxDepth + 1] = {};  // ctx_[0] = fora da raiz

  // Entrada aberta (para desfazer).
  bool entryOpen_ = false;
  bool pubEntry_ = false;
  uint8_t count0_ = 0;
  uint16_t mark_ = 0;
  // Autores.
  bool authorOpen_ = false;
  bool authorText_ = false;
  bool sepPending_ = false;
  bool nameTaken_ = false;  // mapa de idiomas do nome: só o primeiro valor

  // Link em montagem (as chaves chegam em qualquer ordem: o link vai ao FeedParser quando o objeto fecha).
  bool hrefBad_ = false;      // longo demais ou com controle: descartado, como no FeedParser
  bool indirectBad_ = false;  // indirectAcquisition por um formato que não é EPUB/TXT
  uint16_t hrefLen_ = 0;
  uint8_t relLen_ = 0, typeLen_ = 0, sizeLen_ = 0, indLen_ = 0;
  char href_[kMaxHref] = {0};
  char rel_[64] = {0};
  char type_[80] = {0};
  char size_[12] = {0};
  char ind_[32] = {0};
};

}  // namespace cyd::opds
