#include "opds/Opds2Parser.h"

#include <cstdio>
#include <cstring>

#include "opds/FeedParser.h"

namespace cyd::opds {
namespace {

using detail::JsonValue;

constexpr char kAcqRel[] = "http://opds-spec.org/acquisition";

bool is(const char* a, const char* b) { return std::strcmp(a, b) == 0; }
bool startsWith(const char* s, const char* prefix) { return std::strncmp(s, prefix, std::strlen(prefix)) == 0; }

void append(char* buf, size_t cap, uint8_t& len, const char* d, size_t n) {
  for (size_t i = 0; i < n && len + 1u < cap; ++i) buf[len++] = d[i];
  buf[len] = '\0';
}

// Tipo de mídia sem parâmetros é EPUB ou TXT (sem diferenciar maiúsculas).
bool isBookType(const char* type) {
  char mt[24];
  size_t o = 0;
  for (const char* p = type; *p && *p != ';' && o + 1 < sizeof mt; ++p)
    if (*p != ' ' && *p != '\t') mt[o++] = (*p >= 'A' && *p <= 'Z') ? static_cast<char>(*p - 'A' + 'a') : *p;
  mt[o] = '\0';
  return is(mt, "application/epub+zip") || is(mt, "text/plain");
}

}  // namespace

Opds2Parser::Opds2Parser(FeedParser& parser)
    : parser_(parser), atom_(static_cast<detail::XmlHandler&>(parser)), page_(parser.page_) {
  reset();
}

void Opds2Parser::reset() {
  parser_.reset();
  json_.reset();
  result_ = Status::Ok;
  notOpds_ = collections_ = scalar_ = false;
  sink_ = Sink::None;
  closeName_ = nullptr;
  depth_ = 0;
  ctx_[0] = Ctx::Skip;
  entryOpen_ = pubEntry_ = authorOpen_ = authorText_ = sepPending_ = nameTaken_ = false;
  count0_ = 0;
  mark_ = 0;
  hrefBad_ = indirectBad_ = false;
  hrefLen_ = 0;
  relLen_ = typeLen_ = sizeLen_ = indLen_ = 0;
  href_[0] = rel_[0] = type_[0] = size_[0] = ind_[0] = '\0';
}

Status Opds2Parser::feed(const uint8_t* data, size_t n) {
  if (result_ != Status::Ok) return result_;
  const Status st = json_.feed(data, n, *this);
  if (notOpds_) return result_ = Status::Unsupported;
  if (st != Status::Ok) result_ = st;
  return st;
}

Status Opds2Parser::finish() {
  if (result_ == Status::End) return Status::Ok;
  Status st = result_;
  if (st == Status::Ok) st = json_.finish(*this);
  if (notOpds_) st = Status::Unsupported;
  if (st != Status::Ok && entryOpen_) page_.used = mark_;  // entrada pela metade: desfaz
  return st;
}

// ------------------------------------------------------------------------------- estrutura

void Opds2Parser::begin(const char* key, JsonValue v) {
  const Ctx parent = ctx_[depth_];
  if (v != JsonValue::Object && v != JsonValue::Array) {
    scalar_ = true;
    sink_ = Sink::None;
    if (depth_ == 0) notOpds_ = true;
    else scalar(parent, key, v);
    return;
  }
  const bool arr = v == JsonValue::Array;
  auto k = [&](const char* s) { return key && is(key, s); };
  Ctx c = Ctx::Skip;
  switch (parent) {
    case Ctx::Skip:
      if (depth_ == 0) {  // raiz
        if (arr) notOpds_ = true;
        else c = Ctx::Root;
      }
      break;
    case Ctx::Root:
      if (!arr && k("metadata")) c = Ctx::FeedMeta;
      else if (arr && k("links")) c = Ctx::FeedLinks;
      else if (arr && k("groups")) c = Ctx::Groups;
      [[fallthrough]];
    case Ctx::Group:  // um grupo só contribui com as suas listas; metadata e links dele são ignorados
      if (arr && k("navigation")) c = Ctx::Navs;
      else if (arr && k("publications")) c = Ctx::Pubs;
      break;
    case Ctx::FeedMeta: c = !arr && k("title") ? Ctx::Title : Ctx::Skip; break;
    case Ctx::FeedLinks: c = arr ? Ctx::Skip : Ctx::FeedLink; break;
    case Ctx::Groups: c = arr ? Ctx::Skip : Ctx::Group; break;
    case Ctx::Navs: c = arr ? Ctx::Skip : Ctx::Nav; break;
    case Ctx::Pubs: c = arr ? Ctx::Skip : Ctx::Pub; break;
    case Ctx::Pub:
      if (!arr && k("metadata")) c = Ctx::PubMeta;
      else if (arr && k("links")) c = Ctx::PubLinks;
      break;
    case Ctx::PubMeta:
      if (!arr && k("title")) c = Ctx::Title;  // mapa de idiomas
      else if (k("author")) c = arr ? Ctx::Authors : Ctx::Author;
      else if (arr && k("language")) c = Ctx::Langs;
      break;
    case Ctx::Authors: c = arr ? Ctx::Skip : Ctx::Author; break;
    case Ctx::Author: c = !arr && k("name") ? Ctx::Name : Ctx::Skip; break;
    case Ctx::PubLinks: c = arr ? Ctx::Skip : Ctx::PubLink; break;
    case Ctx::FeedLink:
    case Ctx::Nav:
    case Ctx::PubLink:
      if (arr && k("rel")) c = Ctx::Rels;
      else if (!arr && k("properties")) c = Ctx::Props;
      break;
    case Ctx::Props: c = k("indirectAcquisition") ? Ctx::Indirect : Ctx::Skip; break;
    case Ctx::Indirect: c = Ctx::Indirect; break;  // "child" aninha mais níveis
    default: break;
  }
  ctx_[++depth_] = c;
  switch (c) {
    case Ctx::Root: atom_.startElement("feed"); break;
    case Ctx::Navs:
    case Ctx::Pubs:
    case Ctx::Groups: collections_ = true; break;
    case Ctx::Nav:
    case Ctx::Pub: beginEntry(c == Ctx::Pub); [[fallthrough]];
    case Ctx::FeedLink:
    case Ctx::PubLink:
      hrefBad_ = indirectBad_ = false;
      hrefLen_ = 0;
      relLen_ = typeLen_ = sizeLen_ = 0;
      rel_[0] = type_[0] = size_[0] = '\0';
      break;
    case Ctx::Name: nameTaken_ = false; break;
    default: break;
  }
}

void Opds2Parser::end() {
  if (scalar_) {
    scalar_ = false;
    endScalar();
    return;
  }
  const Ctx c = ctx_[depth_--];
  switch (c) {
    case Ctx::Root:
      atom_.endElement("feed");
      if (!collections_) notOpds_ = true;
      break;
    case Ctx::FeedLink: emitLink(false, is(rel_, "search")); break;
    case Ctx::Nav:
      emitLink(true, false);
      endEntry();
      break;
    case Ctx::PubLink:
      // Só aquisições (as demais não servem a um livro); o FeedParser escolhe entre elas.
      if (startsWith(rel_, kAcqRel) && !indirectBad_) emitLink(false, false);
      break;
    case Ctx::Pub: endEntry(); break;
    case Ctx::Authors: closeAuthor(); break;
    case Ctx::Author:
      if (ctx_[depth_] == Ctx::PubMeta) closeAuthor();
      break;
    default: break;
  }
}

void Opds2Parser::scalar(Ctx parent, const char* key, JsonValue v) {
  auto k = [&](const char* s) { return key && is(key, s); };
  const bool str = v == JsonValue::String;
  switch (parent) {
    case Ctx::FeedMeta:
      if (str && k("title")) openText("title");
      break;
    case Ctx::Title:  // mapa de idiomas: o FeedParser fica com o primeiro valor não vazio
      if (str) openText("title");
      break;
    case Ctx::PubMeta:
      if (!str) break;
      if (k("title")) openText("title");
      else if (k("author")) openAuthor();
      else if (k("description")) openText("summary", true);
      else if (k("language")) openText("language");
      break;
    case Ctx::Langs:
      if (str) openText("language");
      break;
    case Ctx::Authors:
      if (str) openAuthor();
      break;
    case Ctx::Author:
      if (str && k("name")) openAuthor();
      break;
    case Ctx::Name:
      if (str && !nameTaken_) {
        nameTaken_ = true;
        openAuthor();
      }
      break;
    case Ctx::Nav:
      if (str && k("title")) {
        openText("title");
        break;
      }
      [[fallthrough]];
    case Ctx::FeedLink:
    case Ctx::PubLink:
      if (str && k("href")) {
        sink_ = Sink::Href;
        hrefLen_ = 0;
        hrefBad_ = false;
      } else if (str && k("type")) {
        sink_ = Sink::Type;
        typeLen_ = 0;
        type_[0] = '\0';
      } else if (str && k("rel")) {
        beginRel();
      } else if (v == JsonValue::Number && k("size")) {
        sink_ = Sink::Size;
        sizeLen_ = 0;
        size_[0] = '\0';
      }
      break;
    case Ctx::Rels:
      if (str) beginRel();
      break;
    case Ctx::Props:  // indirectAcquisition como string (fora da especificação): vale como o tipo final
      if (!(str && k("indirectAcquisition"))) break;
      [[fallthrough]];
    case Ctx::Indirect:
      if (str && (parent == Ctx::Props || k("type"))) {
        sink_ = Sink::IndType;
        indLen_ = 0;
        ind_[0] = '\0';
      }
      break;
    default: break;
  }
}

void Opds2Parser::data(const char* d, size_t n) {
  switch (sink_) {
    case Sink::Text: atom_.text(d, n); break;
    case Sink::Author:
      if (!n) break;
      if (sepPending_) atom_.text(", ", 2);
      sepPending_ = false;
      authorText_ = true;
      atom_.text(d, n);
      break;
    case Sink::Href:
      if (hrefBad_) break;
      if (hrefLen_ + n >= sizeof href_) {
        hrefBad_ = true;
        break;
      }
      for (size_t i = 0; i < n; ++i)
        if (static_cast<uint8_t>(d[i]) < 0x20) hrefBad_ = true;
      std::memcpy(href_ + hrefLen_, d, n);
      hrefLen_ = static_cast<uint16_t>(hrefLen_ + n);
      break;
    case Sink::Type: append(type_, sizeof type_, typeLen_, d, n); break;
    case Sink::Rel: append(rel_, sizeof rel_, relLen_, d, n); break;
    case Sink::Size: append(size_, sizeof size_, sizeLen_, d, n); break;
    case Sink::IndType: append(ind_, sizeof ind_, indLen_, d, n); break;
    case Sink::None: break;
  }
}

void Opds2Parser::endScalar() {
  switch (sink_) {
    case Sink::Text: atom_.endElement(closeName_); break;
    case Sink::Author:
      if (ctx_[depth_] == Ctx::PubMeta) closeAuthor();  // "author": "Nome"
      break;
    case Sink::Rel: {
      // Rels curtos da OPDS 2.0 atual -> os do OPDS 1.x, que o FeedParser conhece.
      static const char* const kShort[][2] = {{"acquisition", ""},  {"download", "/open-access"},
                                              {"borrow", "/borrow"}, {"buy", "/buy"},
                                              {"preview", "/sample"}, {"subscribe", "/subscribe"}};
      for (const auto& m : kShort)
        if (is(rel_, m[0])) {
          relLen_ = static_cast<uint8_t>(std::snprintf(rel_, sizeof rel_, "%s%s", kAcqRel, m[1]));
          break;
        }
      break;
    }
    case Sink::IndType:
      if (!isBookType(ind_)) indirectBad_ = true;
      break;
    default: break;
  }
  sink_ = Sink::None;
}

// ---------------------------------------------------------------------- eventos Atom

void Opds2Parser::openText(const char* name, bool html) {
  atom_.startElement(name);
  if (html) {  // description traz HTML (<br>, <p>, &amp;) nos catálogos reais: tags tiradas como no Atom
    atom_.attrBegin("type");
    atom_.attrData("html", 4);
    atom_.attrEnd();
  }
  atom_.startElementEnd(false);
  sink_ = Sink::Text;
  closeName_ = name;
}

void Opds2Parser::openAuthor() {
  if (!authorOpen_) {
    atom_.startElement("author");
    atom_.startElementEnd(false);
    atom_.startElement("name");
    atom_.startElementEnd(false);
    authorOpen_ = true;
    authorText_ = false;
  }
  sepPending_ = authorText_;  // ", " só antes de um nome que tenha texto
  sink_ = Sink::Author;
}

void Opds2Parser::closeAuthor() {
  if (!authorOpen_) return;
  atom_.endElement("name");
  atom_.endElement("author");
  authorOpen_ = sepPending_ = false;
}

// Num rel em lista, o que interessa (aquisição, next, search) não é trocado pelos seguintes.
void Opds2Parser::beginRel() {
  if (startsWith(rel_, kAcqRel) || is(rel_, "next") || is(rel_, "search")) return;
  relLen_ = 0;
  rel_[0] = '\0';
  sink_ = Sink::Rel;
}

void Opds2Parser::beginEntry(bool pub) {
  atom_.startElement("entry");
  atom_.startElementEnd(false);
  entryOpen_ = true;
  pubEntry_ = pub;
  mark_ = page_.used;
  count0_ = page_.count;
}

void Opds2Parser::endEntry() {
  atom_.endElement("entry");
  entryOpen_ = false;
  if (pubEntry_ && page_.count > count0_ && page_.entries[page_.count - 1].acq.rank == 0) {
    --page_.count;  // publicação sem download direto: sai da página, só é contada
    page_.used = mark_;
    if (page_.noDownload < 0xFFFF) ++page_.noDownload;
  }
}

void Opds2Parser::emitLink(bool nav, bool search) {
  if (!hrefLen_ || hrefBad_) return;
  auto attr = [&](const char* name, const char* v, size_t n) {
    atom_.attrBegin(name);
    if (n) atom_.attrData(v, n);
    atom_.attrEnd();
  };
  atom_.startElement("link");
  if (!nav) attr("rel", rel_, relLen_);  // item de navigation[] é navegação qualquer que seja o rel
  attr("type", type_, typeLen_);
  attr("length", size_, sizeLen_);
  atom_.attrBegin("href");
  emitHref(search);
  atom_.attrEnd();
  atom_.startElementEnd(true);
  atom_.endElement("link");
}

// Modelo RFC 6570 -> {searchTerms}: a expressão com a variável "query" vira "?query={searchTerms}" (ou
// "&query=..." com o operador &, ou só "{searchTerms}"); as demais expressões somem (variáveis indefinidas).
void Opds2Parser::emitHref(bool search) {
  if (!search) {
    atom_.attrData(href_, hrefLen_);
    return;
  }
  const char* p = href_;
  const char* const e = href_ + hrefLen_;
  while (p < e) {
    const char* open = static_cast<const char*>(std::memchr(p, '{', static_cast<size_t>(e - p)));
    const char* close = open ? static_cast<const char*>(std::memchr(open, '}', static_cast<size_t>(e - open))) : nullptr;
    if (!close) {  // sem expressão (ou sem '}'): o resto fica como veio
      atom_.attrData(p, static_cast<size_t>(e - p));
      return;
    }
    if (open > p) atom_.attrData(p, static_cast<size_t>(open - p));
    if (close - open == 12 && std::memcmp(open + 1, "searchTerms", 11) == 0) {  // modelo OpenSearch: fica como veio
      atom_.attrData(open, 13);
      p = close + 1;
      continue;
    }
    const char* v = open + 1;
    const char op = std::strchr("+#./;?&", *v) ? *v++ : 0;
    bool query = false;
    while (v < close) {
      const char* sep = v;
      while (sep < close && *sep != ',') ++sep;
      const char* nameEnd = v;
      while (nameEnd < sep && *nameEnd != ':' && *nameEnd != '*') ++nameEnd;  // modificadores
      if (nameEnd - v == 5 && std::memcmp(v, "query", 5) == 0) query = true;
      v = sep + 1;
    }
    if (query) {
      if (op == '?' || op == '&') {
        const char pre[] = {op, 'q', 'u', 'e', 'r', 'y', '='};
        atom_.attrData(pre, sizeof pre);
      }
      atom_.attrData("{searchTerms}", 13);
    }
    p = close + 1;
  }
}

}  // namespace cyd::opds
