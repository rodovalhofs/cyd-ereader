#include "opds/FeedParser.h"

#include <cstring>

#include "opds/Opds2Parser.h"

namespace cyd::opds {
namespace {

constexpr char kEllipsis[] = "\xE2\x80\xA6";
constexpr char kReplacement[] = "\xEF\xBF\xBD";
// Final da arena reservado para os links do feed (next/search), que podem vir depois das entradas.
constexpr size_t kFeedReserve = 2 * kMaxHref;
// O resumo é o campo dispensável: só usa a arena além de uma reserva para o essencial (título, autor, links)
// das entradas que ainda cabem na página. Sem ela, resumos longos enchiam a arena e as entradas seguintes eram
// descartadas inteiras, inalcançáveis (a próxima página do servidor começa depois delas). Resumo sem lugar
// para pelo menos kMinSummary bytes fica de fora; o que não couber inteiro é cortado com "…".
constexpr size_t kEssentialPerEntry = 96;
constexpr size_t kMinSummary = 64;
constexpr char kAcqRel[] = "http://opds-spec.org/acquisition";

bool is(const char* a, const char* b) { return std::strcmp(a, b) == 0; }
char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
bool isWs(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool startsWith(const char* s, const char* prefix) { return std::strncmp(s, prefix, std::strlen(prefix)) == 0; }

bool endsWith(const char* s, size_t n, const char* suffix) {
  const size_t m = std::strlen(suffix);
  return n >= m && std::memcmp(s + n - m, suffix, m) == 0;
}

// Elementos XHTML/HTML que separam palavras (os demais, como <a> e <b>, são inline).
bool isBlock(const char* name) {
  static const char* const kBlocks[] = {"p", "div", "br", "li", "ul", "ol", "dd", "dt", "dl", "tr", "td", "th",
                                        "h1", "h2", "h3", "h4", "h5", "h6", "blockquote", "hr", "pre", "table"};
  for (const char* b : kBlocks)
    if (is(name, b)) return true;
  return false;
}

// Tipo de mídia em minúsculas, sem parâmetros e sem espaços, em out (cap bytes).
void mediaType(const char* type, char* out, size_t cap) {
  size_t o = 0;
  for (const char* p = type; *p && *p != ';' && o + 1 < cap; ++p)
    if (!isWs(*p)) out[o++] = lower(*p);
  out[o] = '\0';
}

// Rels de links de entrada que NÃO levam a outra página de catálogo da própria entrada.
bool isNavRel(const char* rel) {
  if (!*rel || is(rel, "subsection") || is(rel, "collection") || is(rel, "alternate")) return true;
  static const char* const kNo[] = {"self", "related", "search", "start", "up", "first", "last", "next", "previous", "prev"};
  for (const char* r : kNo)
    if (is(rel, r)) return false;
  if (startsWith(rel, "http://opds-spec.org/image") || startsWith(rel, "http://opds-spec.org/thumbnail") ||
      startsWith(rel, kAcqRel))
    return false;
  return startsWith(rel, "http://opds-spec.org/");  // sort/new, featured, recommended, shelf...
}

}  // namespace

FeedParser::FeedParser(Page& page) : page_(page) { reset(); }

void FeedParser::reset() {
  page_.clear();
  xml_.reset();
  result_ = Status::Ok;
  charset_ = Charset::Utf8;
  charsetFromHttp_ = badCharset_ = notOpds_ = entityUtf8_ = false;
  pending_ = Elem::Other;
  inEntry_ = skipEntry_ = entryOverflow_ = inAuthor_ = htmlContent_ = false;
  depth_ = entryDepth_ = entryMark_ = 0;
  cur_ = Entry{};
  field_ = Field::None;
  target_ = nullptr;
  attr_ = Attr::None;
  hrefTooLong_ = false;
  hrefLen_ = 0;
  relLen_ = typeLen_ = lenLen_ = 0;
}

void FeedParser::applyCharset(const char* name) {
  char cs[24];
  size_t n = 0;
  for (const char* p = name; *p && n + 1 < sizeof cs; ++p)
    if (!isWs(*p) && *p != '"' && *p != '\'') cs[n++] = lower(*p);
  cs[n] = '\0';
  if (!n) return;
  if (is(cs, "utf-8") || is(cs, "utf8") || is(cs, "us-ascii") || is(cs, "ascii")) {
    charset_ = Charset::Utf8;
  } else if (is(cs, "iso-8859-1") || is(cs, "iso8859-1") || is(cs, "latin1") || is(cs, "latin-1") ||
             is(cs, "iso-8859-15") || is(cs, "windows-1252") || is(cs, "cp1252")) {
    charset_ = Charset::Latin1;  // windows-1252: 0x80-0x9F viram os controles C1 (aproximação aceitável)
  } else {
    badCharset_ = true;
  }
}

void FeedParser::setCharset(const char* charset) {
  if (!charset || !*charset) return;
  applyCharset(charset);
  charsetFromHttp_ = true;
}

Status FeedParser::feed(const uint8_t* data, size_t n) {
  if (result_ != Status::Ok) return result_;
  if (badCharset_) return result_ = Status::Unsupported;
  const Status st = xml_.feed(data, n, *this);
  if (notOpds_ || badCharset_) return result_ = Status::Unsupported;
  if (st != Status::Ok) result_ = st;
  return st;
}

Status FeedParser::finish() {
  if (result_ == Status::End) return Status::Ok;
  if (result_ != Status::Ok) return result_;
  const Status st = xml_.finish();
  if (st != Status::Ok && inEntry_) page_.used = entryMark_;  // entrada pela metade: desfaz
  return st;
}

// ------------------------------------------------------------------------------- estrutura

void FeedParser::beginEntry() {
  inEntry_ = true;
  entryDepth_ = depth_;
  entryMark_ = page_.used;
  entryOverflow_ = false;
  inAuthor_ = false;
  skipEntry_ = page_.count >= kMaxEntries;
  cur_ = Entry{};
}

void FeedParser::endEntry() {
  if (skipEntry_ || entryOverflow_) {
    page_.used = entryMark_;
    if (page_.dropped < 0xFFFF) ++page_.dropped;
  } else {
    page_.entries[page_.count++] = cur_;
  }
  inEntry_ = skipEntry_ = entryOverflow_ = inAuthor_ = false;
}

void FeedParser::startElement(const char* local) {
  ++depth_;
  pending_ = Elem::Other;
  attr_ = Attr::None;
  hrefTooLong_ = false;
  hrefLen_ = relLen_ = typeLen_ = lenLen_ = 0;
  href_[0] = rel_[0] = type_[0] = length_[0] = '\0';
  if (notOpds_ || badCharset_) return;
  if (is(local, "?xml")) {
    pending_ = Elem::XmlDecl;
    return;
  }
  if (depth_ == 1) {
    if (is(local, "entry")) beginEntry();  // documento de uma entrada só (OPDS "entry")
    else if (!is(local, "feed")) notOpds_ = true;
    return;
  }
  if (field_ != Field::None) {  // dentro de um campo (XHTML do resumo)
    if (field_ == Field::Summary && isBlock(local)) capPendingSpace_ = capLen_ > 0;
    return;
  }
  if (inEntry_) {
    if (skipEntry_) return;
    const uint16_t rel = static_cast<uint16_t>(depth_ - entryDepth_);
    if (rel == 1) {
      if (is(local, "title")) pending_ = Elem::Title;
      else if (is(local, "author")) inAuthor_ = true;
      else if (is(local, "creator")) pending_ = Elem::Name;  // dc:creator
      else if (is(local, "summary") || is(local, "content")) pending_ = Elem::Content;
      else if (is(local, "language")) pending_ = Elem::Language;
      else if (is(local, "link")) pending_ = Elem::Link;
    } else if (rel == 2 && inAuthor_ && is(local, "name")) {
      pending_ = Elem::Name;
    }
    return;
  }
  if (depth_ == 2) {
    if (is(local, "entry")) beginEntry();
    else if (is(local, "title")) pending_ = Elem::Title;
    else if (is(local, "link")) pending_ = Elem::Link;
  }
}

void FeedParser::attrBegin(const char* local) {
  attr_ = Attr::None;
  switch (pending_) {
    case Elem::Link:
      if (is(local, "href")) attr_ = Attr::Href;
      else if (is(local, "rel")) attr_ = Attr::Rel;
      else if (is(local, "type")) attr_ = Attr::Type;
      else if (is(local, "length")) attr_ = Attr::Length;
      break;
    case Elem::Content:
      if (is(local, "type")) attr_ = Attr::Type;
      break;
    case Elem::XmlDecl:
      if (is(local, "encoding")) attr_ = Attr::Encoding;
      break;
    default:
      break;
  }
}

void FeedParser::attrData(const char* data, size_t n) {
  auto append = [&](char* buf, size_t cap, uint8_t& len) {
    for (size_t i = 0; i < n && len + 1u < cap; ++i) buf[len++] = data[i];
    buf[len] = '\0';
  };
  switch (attr_) {
    case Attr::Href:
      if (hrefTooLong_) return;  // ex.: data:image/png;base64,... de vários KB: nada é guardado
      if (hrefLen_ + n >= sizeof href_) {
        hrefTooLong_ = true;
        return;
      }
      std::memcpy(href_ + hrefLen_, data, n);
      hrefLen_ = static_cast<uint16_t>(hrefLen_ + n);
      href_[hrefLen_] = '\0';
      if (hrefLen_ >= 5 && std::strncmp(href_, "data:", 5) == 0) hrefTooLong_ = true;
      break;
    case Attr::Rel: append(rel_, sizeof rel_, relLen_); break;
    case Attr::Type:
    case Attr::Encoding: append(type_, sizeof type_, typeLen_); break;
    case Attr::Length: append(length_, sizeof length_, lenLen_); break;
    case Attr::None: break;
  }
}

void FeedParser::attrEnd() { attr_ = Attr::None; }

void FeedParser::startElementEnd(bool selfClosing) {
  (void)selfClosing;
  const Elem e = pending_;
  pending_ = Elem::Other;
  switch (e) {
    case Elem::XmlDecl:
      if (!charsetFromHttp_ && typeLen_) applyCharset(type_);
      break;
    case Elem::Title:
      if (inEntry_) {
        if (cur_.title.empty()) beginCapture(Field::Title, &cur_.title, kMaxTitle);
      } else if (page_.title.empty()) {
        beginCapture(Field::FeedTitle, &page_.title, kMaxFeedTitle);
      }
      break;
    case Elem::Name:
      if (cur_.author.empty()) beginCapture(Field::Author, &cur_.author, kMaxAuthor);
      break;
    case Elem::Language:
      if (cur_.language.empty()) beginCapture(Field::Language, &cur_.language, kMaxLanguage);
      break;
    case Elem::Content:
      if (cur_.summary.empty()) {
        char mt[16];
        mediaType(type_, mt, sizeof mt);
        htmlContent_ = is(mt, "html") || is(mt, "text/html");
        beginCapture(Field::Summary, &cur_.summary, kMaxSummary);
      }
      break;
    case Elem::Link:
      endLink();
      break;
    case Elem::Other:
      break;
  }
}

void FeedParser::endElement(const char* local) {
  if (!notOpds_ && !badCharset_) {
    if (field_ != Field::None) {
      if (depth_ == capDepth_) commitCapture();
      else if (field_ == Field::Summary && isBlock(local)) capPendingSpace_ = capLen_ > 0;
    }
    if (inEntry_) {
      if (inAuthor_ && depth_ == entryDepth_ + 1 && is(local, "author")) inAuthor_ = false;
      if (depth_ == entryDepth_) endEntry();
    }
  }
  if (depth_ > 0) --depth_;
}

void FeedParser::text(const char* data, size_t n) {
  if (field_ != Field::None) captureBytes(data, n);
}

void FeedParser::entityText(const char* utf8, size_t n) {
  entityUtf8_ = true;
  text(utf8, n);
  entityUtf8_ = false;
}

// ---------------------------------------------------------------------------------- links

size_t FeedParser::arenaLimit() const {
  const size_t end = inEntry_ ? kArenaBytes - kFeedReserve : kArenaBytes;
  const size_t used = page_.used;
  return used + 1 < end ? end - used - 1 : 0;  // bytes de texto que ainda cabem (sem o NUL)
}

bool FeedParser::storeHref(const char* href, size_t n, Text& out) {
  if (n > arenaLimit()) {
    page_.arenaFull = true;
    if (inEntry_) entryOverflow_ = true;
    return false;
  }
  std::memcpy(page_.arena + page_.used, href, n);
  page_.arena[page_.used + n] = '\0';
  out.off = page_.used;
  out.len = static_cast<uint16_t>(n);
  page_.used = static_cast<uint16_t>(page_.used + n + 1);
  return true;
}

void FeedParser::endLink() {
  if (field_ != Field::None || hrefTooLong_ || hrefLen_ == 0) return;
  // href sem espaços nas pontas.
  const char* h = href_;
  size_t hn = hrefLen_;
  while (hn && isWs(*h)) { ++h; --hn; }
  while (hn && isWs(h[hn - 1])) --hn;
  if (!hn) return;
  char mt[48];
  mediaType(type_, mt, sizeof mt);

  if (inEntry_) {
    if (skipEntry_ || depth_ != entryDepth_ + 1) return;
    if (startsWith(rel_, kAcqRel)) {
      const char* sub = rel_ + sizeof kAcqRel - 1;
      if (*sub && !is(sub, "/open-access")) return;  // buy, borrow, subscribe, sample...
      Format fmt;
      if (is(mt, "application/epub+zip")) fmt = Format::Epub;
      else if (is(mt, "text/plain")) fmt = Format::Txt;
      else return;
      Variant var = Variant::None;
      uint8_t rank = 1;
      if (fmt == Format::Epub) {
        size_t pathLen = 0;
        while (pathLen < hn && h[pathLen] != '?' && h[pathLen] != '#') ++pathLen;
        if (endsWith(h, pathLen, ".epub.noimages")) { var = Variant::NoImages; rank = 5; }
        else if (endsWith(h, pathLen, ".epub.images")) { var = Variant::Images; rank = 4; }
        else if (endsWith(h, pathLen, ".epub3.images")) { var = Variant::Epub3Images; rank = 3; }
        else { var = Variant::Other; rank = 3; }
      }
      if (rank <= cur_.acq.rank) return;
      Acquisition a;
      if (!storeHref(h, hn, a.href)) return;
      a.format = fmt;
      a.variant = var;
      a.rank = rank;
      // length: dígitos, com espaços nas pontas tolerados; inválido = desconhecido.
      const char* d = length_;
      while (isWs(*d)) ++d;
      uint64_t v = 0;
      bool ok = *d >= '0' && *d <= '9';
      for (; ok && *d >= '0' && *d <= '9'; ++d) {
        v = v * 10 + static_cast<uint64_t>(*d - '0');
        if (v > 0xFFFFFFFFull) ok = false;
      }
      while (isWs(*d)) ++d;
      a.length = ok && !*d ? static_cast<uint32_t>(v) : 0;
      cur_.acq = a;
      return;
    }
    const bool feedType = is(mt, "application/atom+xml") || is(mt, "application/opds+json");  // OPDS 1 ou 2
    if (feedType && isNavRel(rel_) && cur_.navHref.empty()) storeHref(h, hn, cur_.navHref);
    return;
  }
  if (depth_ != 2) return;
  if (is(rel_, "next")) {
    if (page_.nextHref.empty()) storeHref(h, hn, page_.nextHref);
  } else if (is(rel_, "search")) {
    bool tmpl = false;
    for (size_t i = 0; i + 13 <= hn && !tmpl; ++i) tmpl = std::memcmp(h + i, "{searchTerms}", 13) == 0;
    if (tmpl && page_.searchKind != SearchKind::Template) {
      if (storeHref(h, hn, page_.searchHref)) page_.searchKind = SearchKind::Template;
    } else if (!tmpl && page_.searchKind == SearchKind::None && is(mt, "application/opensearchdescription+xml")) {
      if (storeHref(h, hn, page_.searchHref)) page_.searchKind = SearchKind::Description;
    }
  }
}

// --------------------------------------------------------------------------------- captura

void FeedParser::beginCapture(Field f, Text* target, size_t max) {
  if (inEntry_ && skipEntry_) return;
  size_t arena = arenaLimit();
  if (f == Field::Summary) {
    const size_t later = (kMaxEntries - 1 - page_.count) * kEssentialPerEntry;  // count < kMaxEntries aqui
    arena = arena > later ? arena - later : 0;
    if (arena < kMinSummary) return;
  }
  field_ = f;
  target_ = target;
  capDepth_ = depth_;
  capStart_ = page_.used;
  capLen_ = 0;
  capByArena_ = arena < max - 1;
  capLimit_ = static_cast<uint16_t>(capByArena_ ? arena : max - 1);
  capTruncated_ = false;
  capPendingSpace_ = false;
  htmlInTag_ = htmlInEnt_ = false;
  htmlLen_ = 0;
  u8Need_ = 0;
  if (f != Field::Summary) htmlContent_ = false;
}

void FeedParser::emitUtf8(const char* p, size_t n) {
  if (capTruncated_) return;
  const size_t space = capPendingSpace_ ? 1 : 0;
  if (capLen_ + space + n > capLimit_) {
    capTruncated_ = true;
    return;
  }
  char* dst = page_.arena + capStart_ + capLen_;
  if (space) *dst++ = ' ';
  std::memcpy(dst, p, n);
  capLen_ = static_cast<uint16_t>(capLen_ + space + n);
  capPendingSpace_ = false;
}

void FeedParser::captureByte(uint8_t b) {
  if (charset_ == Charset::Latin1 && b >= 0x80 && !entityUtf8_) {
    char buf[2] = {static_cast<char>(0xC0 | (b >> 6)), static_cast<char>(0x80 | (b & 0x3F))};
    emitUtf8(buf, 2);
    return;
  }
  if (u8Need_) {
    if (b >= u8Lo_ && b <= u8Hi_) {
      u8Buf_[u8Len_++] = static_cast<char>(b);
      u8Lo_ = 0x80;
      u8Hi_ = 0xBF;
      if (--u8Need_ == 0) emitUtf8(u8Buf_, u8Len_);
      return;
    }
    u8Need_ = 0;
    emitUtf8(kReplacement, 3);  // sequência interrompida; o byte atual é reprocessado
  }
  if (b < 0x80) {
    if (b <= 0x20 || b == 0x7F) {  // espaço, controles: colapsa
      capPendingSpace_ = capLen_ > 0;
      return;
    }
    const char c = static_cast<char>(b);
    emitUtf8(&c, 1);
    return;
  }
  u8Lo_ = 0x80;
  u8Hi_ = 0xBF;
  if (b >= 0xC2 && b <= 0xDF) u8Need_ = 1;
  else if (b == 0xE0) { u8Need_ = 2; u8Lo_ = 0xA0; }
  else if (b == 0xED) { u8Need_ = 2; u8Hi_ = 0x9F; }
  else if (b >= 0xE1 && b <= 0xEF) u8Need_ = 2;
  else if (b == 0xF0) { u8Need_ = 3; u8Lo_ = 0x90; }
  else if (b >= 0xF1 && b <= 0xF3) u8Need_ = 3;
  else if (b == 0xF4) { u8Need_ = 3; u8Hi_ = 0x8F; }
  else {
    emitUtf8(kReplacement, 3);
    return;
  }
  u8Buf_[0] = static_cast<char>(b);
  u8Len_ = 1;
}

// Resumo em HTML escapado: tira as tags (as de bloco viram espaço) e decodifica as entidades.
void FeedParser::htmlByte(uint8_t b) {
  const char c = static_cast<char>(b);
  if (htmlInTag_) {
    if (c == '>') {
      htmlBuf_[htmlLen_] = '\0';
      if (isBlock(htmlBuf_)) capPendingSpace_ = capLen_ > 0;
      htmlInTag_ = false;
    } else if (c == '/' && htmlLen_ == 0) {
      // fechamento: ignora a barra
    } else if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) &&
               htmlLen_ < sizeof htmlBuf_ - 1) {
      htmlBuf_[htmlLen_++] = lower(c);
    } else {
      htmlBuf_[htmlLen_] = '\0';
      htmlLen_ = sizeof htmlBuf_ - 1;  // nome terminou: o resto da tag (atributos) é ignorado
    }
    return;
  }
  if (htmlInEnt_) {
    if (c == ';') {
      char buf[4];
      const size_t n = detail::decodeEntity(htmlBuf_, htmlLen_, buf);
      htmlInEnt_ = false;
      if (n) {
        const bool was = entityUtf8_;
        entityUtf8_ = true;
        for (size_t i = 0; i < n; ++i) captureByte(static_cast<uint8_t>(buf[i]));
        entityUtf8_ = was;
      } else {
        captureByte('&');
        for (uint8_t i = 0; i < htmlLen_; ++i) captureByte(static_cast<uint8_t>(htmlBuf_[i]));
        captureByte(';');
      }
      return;
    }
    if (htmlLen_ < sizeof htmlBuf_ - 1 && (c == '#' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
      htmlBuf_[htmlLen_++] = c;
      return;
    }
    htmlInEnt_ = false;  // '&' solto
    captureByte('&');
    for (uint8_t i = 0; i < htmlLen_; ++i) captureByte(static_cast<uint8_t>(htmlBuf_[i]));
  }
  if (c == '<') {
    htmlInTag_ = true;
    htmlLen_ = 0;
  } else if (c == '&') {
    htmlInEnt_ = true;
    htmlLen_ = 0;
  } else {
    captureByte(b);
  }
}

void FeedParser::captureBytes(const char* data, size_t n) {
  const bool html = field_ == Field::Summary && htmlContent_;
  for (size_t i = 0; i < n && !capTruncated_; ++i) {
    const auto b = static_cast<uint8_t>(data[i]);
    if (html) htmlByte(b);
    else captureByte(b);
  }
}

void FeedParser::commitCapture() {
  if (u8Need_) {
    u8Need_ = 0;
    emitUtf8(kReplacement, 3);
  }
  if (capTruncated_) {
    if (capByArena_ && field_ != Field::Summary) {  // resumo cortado pela reserva: a entrada fica
      page_.arenaFull = true;
      if (inEntry_) entryOverflow_ = true;
    }
    // Abre espaço para "…" voltando por pontos de código inteiros (nunca corta um caractere).
    char* s = page_.arena + capStart_;
    while (capLen_ > 0 && (capLen_ + 3 > capLimit_ || s[capLen_ - 1] == ' ')) {
      --capLen_;
      while (capLen_ > 0 && (static_cast<uint8_t>(s[capLen_]) & 0xC0) == 0x80) --capLen_;
    }
    if (capLen_ + 3 <= capLimit_) {
      std::memcpy(s + capLen_, kEllipsis, 3);
      capLen_ = static_cast<uint16_t>(capLen_ + 3);
    }
  }
  if (capLen_ > 0) {
    page_.arena[capStart_ + capLen_] = '\0';
    target_->off = capStart_;
    target_->len = capLen_;
    page_.used = static_cast<uint16_t>(capStart_ + capLen_ + 1);
  }
  field_ = Field::None;
  target_ = nullptr;
  htmlContent_ = false;
}

// ------------------------------------------------------------------------------------ Page

void Page::clear() {
  title = nextHref = searchHref = Text{};
  searchKind = SearchKind::None;
  count = 0;
  dropped = 0;
  noDownload = 0;
  arenaFull = false;
  for (Entry& e : entries) e = Entry{};
  arena[0] = '\0';
  used = 1;
}

FeedKind Page::kind() const {
  for (uint8_t i = 0; i < count; ++i)
    if (entries[i].kind() == EntryKind::Book) return FeedKind::Acquisition;
  return FeedKind::Navigation;
}

int Page::bestBook() const {
  int best = -1;
  uint8_t rank = 0;
  for (uint8_t i = 0; i < count; ++i)
    if (entries[i].acq.rank > rank) {
      rank = entries[i].acq.rank;
      best = i;
    }
  return best;
}

// -------------------------------------------------------------------------------- FeedSink

FeedFormat detectFeedFormat(const char* contentType, const uint8_t* data, size_t n) {
  if (is(contentType, "application/opds+json") || is(contentType, "application/json")) return FeedFormat::Opds2;
  for (size_t i = 0; i < n; ++i)
    if (!isWs(static_cast<char>(data[i]))) return data[i] == '{' ? FeedFormat::Opds2 : FeedFormat::Atom;
  return FeedFormat::Unknown;
}

Status FeedSink::useOpds2() {
  if (!opds2_) {
    error_ = net::NetError::UnexpectedContent;
    return Status::Unsupported;
  }
  opds2_->reset();
  return Status::Ok;
}

Status FeedSink::onHead(const net::HttpHead& head) {
  if (net::isRedirectStatus(head.status)) return Status::End;
  if (head.status != 200) {
    error_ = net::NetError::HttpStatus;
    return Status::Unsupported;
  }
  format_ = detectFeedFormat(head.contentType, nullptr, 0);
  if (is(head.contentType, "text/html") || (format_ == FeedFormat::Opds2 && !opds2_)) {
    error_ = net::NetError::UnexpectedContent;
    return Status::Unsupported;
  }
  parser_.reset();
  parser_.setCharset(head.charset);
  done_ = false;
  return format_ == FeedFormat::Opds2 ? useOpds2() : Status::Ok;
}

Status FeedSink::onBody(const uint8_t* data, size_t n) {
  if (done_) return Status::Ok;  // raiz já fechou: o resto é ignorado
  if (format_ == FeedFormat::Unknown) {
    // Brancos e BOM antes do 1º byte útil: o formato não depende de onde a resposta foi cortada.
    while (n && (isWs(static_cast<char>(*data)) || *data == 0xEF || *data == 0xBB || *data == 0xBF)) ++data, --n;
    format_ = detectFeedFormat("", data, n);
    if (format_ == FeedFormat::Unknown) return Status::Ok;  // só brancos: os dois parsers os ignoram
    if (format_ == FeedFormat::Opds2 && useOpds2() != Status::Ok) return Status::Unsupported;
  }
  const Status st = format_ == FeedFormat::Opds2 ? opds2_->feed(data, n) : parser_.feed(data, n);
  if (st == Status::End) {
    done_ = true;
    return Status::Ok;
  }
  if (st == Status::Unsupported) error_ = net::NetError::UnexpectedContent;
  else if (st != Status::Ok) error_ = net::NetError::Protocol;
  return st;
}

Status FeedSink::finish() {
  const Status st = format_ == FeedFormat::Opds2 ? opds2_->finish() : parser_.finish();
  if (st != Status::Ok && error_ == net::NetError::None) error_ = st == Status::Truncated ? net::NetError::Incomplete : net::NetError::Protocol;
  return st;
}

}  // namespace cyd::opds
