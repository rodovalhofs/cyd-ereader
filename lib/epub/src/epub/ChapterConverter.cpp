#include "epub/ChapterConverter.h"

#include <cstring>
#include "text/Cp1252.h"
#include "text/Utf8.h"

namespace cyd::epub {
namespace {
enum Tag : uint8_t {
  kOther, kP, kBlock, kH1, kH2, kH3, kH4, kH5, kH6, kQuote, kLi, kUl, kOl, kTr, kTd, kPre,
  kBold, kItalic, kSkip, kSvg, kFigcap,
  // vazios (não entram na pilha)
  kBr, kHr, kImg, kVoid,
};
struct TagName {
  const char* name;
  Tag tag;
};
constexpr TagName kTags[] = {
    {"p", kP},         {"div", kBlock},     {"section", kBlock},  {"article", kBlock},   {"aside", kBlock},
    {"header", kBlock}, {"footer", kBlock}, {"nav", kBlock},      {"main", kBlock},      {"figure", kBlock},
    {"figcaption", kFigcap}, {"address", kBlock}, {"center", kBlock}, {"dl", kBlock},     {"dt", kBlock},
    {"dd", kBlock},    {"caption", kBlock}, {"table", kBlock},    {"thead", kBlock},     {"tbody", kBlock},
    {"tfoot", kBlock}, {"form", kBlock},    {"fieldset", kBlock}, {"legend", kBlock},    {"details", kBlock},
    {"summary", kBlock}, {"hgroup", kBlock}, {"body", kBlock},    {"html", kBlock},      {"h1", kH1},
    {"h2", kH2},       {"h3", kH3},         {"h4", kH4},          {"h5", kH5},           {"h6", kH6},
    {"blockquote", kQuote}, {"li", kLi},    {"ul", kUl},          {"ol", kOl},           {"menu", kUl},
    {"tr", kTr},       {"td", kTd},         {"th", kTd},          {"pre", kPre},         {"b", kBold},
    {"strong", kBold}, {"i", kItalic},      {"em", kItalic},      {"cite", kItalic},     {"dfn", kItalic},
    {"var", kItalic},  {"head", kSkip},     {"script", kSkip},    {"style", kSkip},      {"template", kSkip},
    {"math", kSkip},   {"noscript", kSkip}, {"title", kSkip},     {"svg", kSvg},         {"br", kBr},
    {"hr", kHr},       {"img", kImg},       {"meta", kVoid},      {"link", kVoid},       {"input", kVoid},
    {"wbr", kVoid},    {"col", kVoid},      {"area", kVoid},      {"base", kVoid},       {"embed", kVoid},
    {"param", kVoid},  {"source", kVoid},   {"track", kVoid},     {"basefont", kVoid},
};

char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }
bool ieq(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b)
    if (lowerAscii(*a) != *b) return false;
  return *a == *b;
}
Tag classify(const char* name) {
  const char* local = xml::localName(name);
  for (const TagName& t : kTags)
    if (ieq(local, t.name)) return t.tag;
  return kOther;
}
bool isBlockTag(Tag t) {
  return t == kP || t == kBlock || (t >= kH1 && t <= kH6) || t == kQuote || t == kLi || t == kUl || t == kOl ||
         t == kTr || t == kPre || t == kSvg || t == kFigcap;
}
uint8_t tagStyle(Tag t) { return t == kBold ? kStyleBold : t == kItalic ? kStyleItalic : 0; }

// font-weight: bold/bolder/600..900; font-style: italic/oblique (CSS mínimo do atributo style).
uint8_t cssStyle(const char* css) {
  uint8_t s = 0;
  if (const char* w = std::strstr(css, "font-weight")) {
    const char* v = std::strchr(w, ':');
    if (v) {
      ++v;
      while (*v == ' ') ++v;
      if (std::strncmp(v, "bold", 4) == 0 || ((*v >= '6' && *v <= '9') && v[1] == '0' && v[2] == '0')) s |= kStyleBold;
    }
  }
  if (const char* f = std::strstr(css, "font-style")) {
    const char* v = std::strchr(f, ':');
    if (v) {
      ++v;
      while (*v == ' ') ++v;
      if (std::strncmp(v, "italic", 6) == 0 || std::strncmp(v, "oblique", 7) == 0) s |= kStyleItalic;
    }
  }
  return s;
}

const xml::Attr* findAttr(const xml::Attr* attrs, size_t n, const char* name) {
  for (size_t i = 0; i < n; ++i)
    if (ieq(xml::localName(attrs[i].name), name)) return &attrs[i];
  return nullptr;
}

constexpr uint32_t kAnchorPending = 0xFFFFFFFEu;
bool isHeading(BlockType t) { return t >= BlockType::H1 && t <= BlockType::H6; }
constexpr uint16_t kShortHeading = 16;  // bytes de texto do "número do capítulo" que acompanha o título

size_t seqLen(uint8_t b) { return b >= 0xC2 && b <= 0xDF ? 2 : b >= 0xE0 && b <= 0xEF ? 3 : b >= 0xF0 && b <= 0xF4 ? 4 : 1; }
bool isCont(uint8_t b) { return (b & 0xC0) == 0x80; }
bool isSpace(char32_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
size_t utf8Len(char32_t c) { return c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4; }

bool isLatin1Name(const char* v, size_t n) {
  static const char* const kNames[] = {"iso-8859-1", "iso8859-1", "iso_8859-1", "latin1", "latin-1", "l1",
                                       "windows-1252", "cp1252", "iso-8859-15", "us-ascii"};
  char low[16];
  if (n == 0 || n >= sizeof(low)) return false;
  for (size_t i = 0; i < n; ++i) low[i] = lowerAscii(v[i]);
  low[n] = '\0';
  for (const char* k : kNames)
    if (std::strcmp(low, k) == 0) return std::strcmp(k, "us-ascii") != 0;  // ASCII é UTF-8
  return false;
}
}  // namespace

bool ChapterConverter::begin(store::File& out, xml::Tokenizer& xml, uint32_t sourceCrc) {
  out_ = &out;
  xml_ = &xml;
  xml_->reset(*this);
  body_ = 0;
  sourceCrc_ = sourceCrc;
  flags_ = 0;
  blockBytes_ = overflow_ = outLen_ = 0;
  depth_ = skip_ = carryLen_ = sniffLen_ = emittedStyle_ = 0;
  styleCache_ = 0;
  typeCache_ = BlockType::Paragraph;
  pre_ = 0;
  blockType_ = BlockType::Paragraph;
  ioError_ = decided_ = latin1_ = blockOpen_ = pendingSpace_ = pendingBreak_ = resume_ = listPrefix_ = false;
  listNumber_ = 0;
  for (uint16_t i = 0; i < anchorN_; ++i) anchorOff_[i] = kNoAnchor;
  anchorsPending_ = 0;
  headStart_ = 0;
  headLen_ = 0;
  textChars_ = 0;
  prevHeading_ = blockCont_ = sawImage_ = false;
  imgN_ = 0;
  imgOpen_ = false;
  capDepth_ = 0;
  FlowHeader h;
  h.version = kFlowVersion;
  h.sourceCrc = sourceCrc;
  uint8_t hb[kFlowHeaderSize];
  writeFlowHeader(h, hb);
  if (!out_->seek(0) || out_->write(hb, sizeof(hb)) != static_cast<int32_t>(sizeof(hb))) ioError_ = true;
  return !ioError_;
}

bool ChapterConverter::write(const uint8_t* d, size_t n) {
  if (ioError_) return false;
  if (decided_) feedXml(d, n);
  else sniff(d, n);
  return !ioError_;
}

// Guarda o começo do documento até ver o fim da declaração <?xml ...?> (ou encher o buffer) para decidir a
// codificação antes de entregar qualquer byte ao tokenizador.
void ChapterConverter::sniff(const uint8_t* d, size_t n) {
  size_t take = sizeof(sniff_) - sniffLen_;
  if (take > n) take = n;
  std::memcpy(sniff_ + sniffLen_, d, take);
  sniffLen_ = static_cast<uint8_t>(sniffLen_ + take);
  if (sniffLen_ < sizeof(sniff_) && !std::memchr(sniff_, '>', sniffLen_) && n == take) return;
  decided_ = true;
  size_t start = 0;
  const bool bom = sniffLen_ >= 3 && sniff_[0] == 0xEF && sniff_[1] == 0xBB && sniff_[2] == 0xBF;
  if (bom) start = 3;
  if (!bom && sniffLen_ - start >= 5 && std::memcmp(sniff_ + start, "<?xml", 5) == 0) {
    const uint8_t* end = static_cast<const uint8_t*>(std::memchr(sniff_, '>', sniffLen_));
    const size_t declLen = end ? static_cast<size_t>(end - sniff_) : sniffLen_;
    for (size_t i = start; i + 9 < declLen; ++i) {
      if (std::memcmp(sniff_ + i, "encoding", 8) != 0) continue;
      size_t j = i + 8;
      while (j < declLen && (sniff_[j] == ' ' || sniff_[j] == '=')) ++j;
      if (j >= declLen || (sniff_[j] != '"' && sniff_[j] != '\'')) break;
      const uint8_t q = sniff_[j++];
      size_t k = j;
      while (k < declLen && sniff_[k] != q) ++k;
      latin1_ = isLatin1Name(reinterpret_cast<const char*>(sniff_ + j), k - j);
      break;
    }
  }
  if (latin1_) flags_ |= kFlagTranscoded;
  const uint8_t len = sniffLen_;
  feedXml(sniff_, len);
  if (take < n) feedXml(d + take, n - take);
}

void ChapterConverter::feedXml(const uint8_t* d, size_t n) {
  if (!latin1_) {
    xml_->feed(d, n);
    return;
  }
  uint8_t tmp[192];
  size_t t = 0;
  for (size_t i = 0; i < n; ++i) {
    if (d[i] < 0x80) {
      tmp[t++] = d[i];
    } else {
      char u[4];
      const size_t k = text::encodeUtf8(text::decodeCp1252(d[i]), u);
      std::memcpy(tmp + t, u, k);
      t += k;
    }
    if (t + 4 > sizeof(tmp)) {
      xml_->feed(tmp, t);
      t = 0;
    }
  }
  if (t) xml_->feed(tmp, t);
}

Status ChapterConverter::finish(uint16_t extraFlags) {
  if (!decided_) {
    decided_ = true;
    if (sniffLen_) {
      const uint8_t len = sniffLen_;
      feedXml(sniff_, len);
    }
  }
  xml_->finish();
  flushCarry();
  if (xml_->recoveries()) flags_ |= kFlagMarkupRecovered;
  flags_ |= extraFlags;
  breakBlock();
  flushOut();
  if (capDepth_) imgs_[imgN_ - 1].capEnd = static_cast<uint32_t>(kFlowHeaderSize + body_);  // sem </figcaption>
  capDepth_ = 0;
  if (textChars_ == 0 && sawImage_) flags_ |= kFlagImageOnly;
  if (anchorsPending_) {  // âncora depois do último texto: sem destino (o salto vai ao início do capítulo)
    for (uint16_t i = 0; i < anchorN_; ++i)
      if (anchorOff_[i] == kAnchorPending) anchorOff_[i] = kNoAnchor;
    anchorsPending_ = 0;
  }
  if (!ioError_) {
    FlowHeader h;
    h.version = kFlowVersion;
    h.flags = flags_;
    h.bodySize = body_;
    h.sourceCrc = sourceCrc_;
    uint8_t hb[kFlowHeaderSize];
    writeFlowHeader(h, hb);
    if (!out_->seek(0) || out_->write(hb, sizeof(hb)) != static_cast<int32_t>(sizeof(hb)) || !out_->flush())
      ioError_ = true;
  }
  return ioError_ ? Status::IoError : Status::Ok;
}

// ----------------------------------------------- saída ---------------------------------------------------
bool ChapterConverter::flushOut() {
  if (outLen_ && !ioError_) {
    if (out_->write(outBuf_, outLen_) != static_cast<int32_t>(outLen_)) ioError_ = true;
  }
  outLen_ = 0;
  return !ioError_;
}

void ChapterConverter::putByte(uint8_t b) {
  if (outLen_ == sizeof(outBuf_)) flushOut();
  outBuf_[outLen_++] = b;
  ++body_;
}

void ChapterConverter::putBytes(const uint8_t* b, size_t n) {
  for (size_t i = 0; i < n; ++i) putByte(b[i]);
}

void ChapterConverter::putCp(char32_t cp) {
  char u[4];
  const size_t n = text::encodeUtf8(cp, u);
  putBytes(reinterpret_cast<const uint8_t*>(u), n);
  blockBytes_ = static_cast<uint16_t>(blockBytes_ + n);
}

// ----------------------------------------------- blocos --------------------------------------------------
void ChapterConverter::breakBlock() {
  blockOpen_ = false;
  pendingSpace_ = false;
  pendingBreak_ = false;
  resume_ = false;
}

void ChapterConverter::openBlock(bool continuation) {
  // Continuação repete o tipo do bloco; a retomada depois de uma imagem volta ao tipo do contexto.
  const BlockType t = continuation && !resume_ ? blockType_ : typeCache_;
  putByte(kMarkBlock);
  putByte(static_cast<uint8_t>(0x40 | static_cast<uint8_t>(t) | (continuation ? kContinuation : 0)));
  blockType_ = t;
  blockOpen_ = true;
  blockBytes_ = 0;
  emittedStyle_ = 0;
  blockCont_ = continuation;
  if (!continuation && !isHeading(t)) prevHeading_ = false;
  pendingSpace_ = pendingBreak_ = resume_ = false;
  if (!continuation && listPrefix_) {
    listPrefix_ = false;
    if (listNumber_ == 0) {
      putCp(0x2013);  // "– " (U+2013 está no conjunto de glifos do RNF-11; U+2022 não)
      putCp(' ');
    } else {
      char num[8];
      int k = 0;
      uint16_t v = listNumber_;
      char rev[6];
      do {
        rev[k++] = static_cast<char>('0' + v % 10);
        v = static_cast<uint16_t>(v / 10);
      } while (v && k < 6);
      int j = 0;
      while (k) num[j++] = rev[--k];
      num[j++] = '.';
      num[j++] = ' ';
      for (int i = 0; i < j; ++i) putCp(static_cast<char32_t>(num[i]));
    }
  }
}

void ChapterConverter::placeholder(BlockType t, const char* alt, size_t altLen) {
  const bool wasOpen = blockOpen_;
  imgOpen_ = false;
  capDepth_ = 0;  // imagem ou régua dentro da legenda: ela fica como texto comum
  breakBlock();
  putByte(kMarkBlock);
  putByte(static_cast<uint8_t>(0x40 | static_cast<uint8_t>(t)));
  blockType_ = t;
  blockOpen_ = true;
  blockBytes_ = 0;
  emittedStyle_ = 0;
  blockCont_ = false;
  prevHeading_ = false;
  if (anchorsPending_) resolveAnchors(static_cast<uint32_t>(kFlowHeaderSize + body_));
  if (t == BlockType::Image) sawImage_ = true;
  if (t == BlockType::Rule) {
    for (const char* s = "* * *"; *s; ++s) putCp(static_cast<char32_t>(*s));
  } else {
    for (const char* s = "[imagem"; *s; ++s) putCp(static_cast<char32_t>(*s));
    // Texto alternativo: espaços colapsados, controles fora, UTF-8 validado; estilo normal.
    bool any = false, space = false;
    size_t p = 0;
    const auto* a = reinterpret_cast<const uint8_t*>(alt);
    while (p < altLen && blockBytes_ < 200) {
      char32_t cp = text::decodeUtf8(a, altLen, p);
      if (isSpace(cp)) {
        space = any;
        continue;
      }
      if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0)) continue;
      if (!any) {
        putCp(':');
        putCp(' ');
        any = true;
      } else if (space) {
        putCp(' ');
      }
      space = false;
      putCp(cp);
    }
    putCp(']');
  }
  breakBlock();
  resume_ = wasOpen;
}

// ----------------------------------------------- pilha ---------------------------------------------------
void ChapterConverter::recache() {
  uint8_t s = 0;
  BlockType t = BlockType::Paragraph;
  bool typed = false;
  pre_ = 0;
  for (int i = depth_ - 1; i >= 0; --i) {
    s |= stack_[i].style;
    const uint8_t tag = stack_[i].tag;
    if (tag == kPre) ++pre_;
    if (typed) continue;
    if (tag >= kH1 && tag <= kH6) {
      t = static_cast<BlockType>(static_cast<uint8_t>(BlockType::H1) + (tag - kH1));
      typed = true;
    } else if (tag == kLi) {
      t = BlockType::ListItem;
      typed = true;
    } else if (tag == kQuote) {
      t = BlockType::Quote;
      typed = true;
    }
  }
  styleCache_ = s;
  typeCache_ = t;
}

void ChapterConverter::push(uint8_t tag, uint8_t style) {
  if (depth_ >= kMaxDepth) {
    ++overflow_;
    flags_ |= kFlagDepthClipped;
    return;
  }
  stack_[depth_++] = Frame{tag, style, 0};
  if (tag == kSkip || tag == kSvg) ++skip_;
  recache();
}

void ChapterConverter::popTo(int idx) {
  bool block = false;
  while (depth_ > idx) {
    const Frame& f = stack_[--depth_];
    if (f.tag == kSkip || f.tag == kSvg) --skip_;
    else if (isBlockTag(static_cast<Tag>(f.tag))) block = true;
    if (f.tag == kLi) listPrefix_ = false;
    if (capDepth_ && depth_ + 1u == capDepth_) {  // fim da legenda: o que vier depois é o bloco seguinte
      imgs_[imgN_ - 1].capEnd = static_cast<uint32_t>(kFlowHeaderSize + body_);
      capDepth_ = 0;
    }
  }
  if (block && !skip_) breakBlock();
  recache();
}

// ----------------------------------------------- âncoras -------------------------------------------------
void ChapterConverter::noteAnchors(const char* name, const xml::Attr* attrs, size_t count) {
  const bool isA = ieq(xml::localName(name), "a");
  for (size_t k = 0; k < count; ++k) {
    const char* an = xml::localName(attrs[k].name);
    if (!ieq(an, "id") && !(isA && ieq(an, "name"))) continue;
    const uint32_t h = anchorHash(attrs[k].value, attrs[k].valueLen);
    for (uint16_t i = 0; i < anchorN_; ++i) {
      if (want_[i] == h && anchorOff_[i] == kNoAnchor) {
        anchorOff_[i] = kAnchorPending;
        ++anchorsPending_;
      }
    }
  }
}

void ChapterConverter::resolveAnchors(uint32_t at) {
  for (uint16_t i = 0; i < anchorN_ && anchorsPending_; ++i) {
    if (anchorOff_[i] != kAnchorPending) continue;
    anchorOff_[i] = at;
    --anchorsPending_;
  }
}

void ChapterConverter::noteImage(const xml::Attr* src, uint32_t start) {
  if (!imgs_ || !src || src->truncated || imgN_ >= imgCap_ || !resolveHref(imgDir_, src->value, imgPath_)) return;
  imgs_[imgN_++] = ImageRef{start, 0, pathHash(imgPath_, std::strlen(imgPath_))};
  imgOpen_ = true;
  imgText_ = textChars_;
}

// ----------------------------------------------- eventos XML ---------------------------------------------
void ChapterConverter::startElement(const char* name, const xml::Attr* attrs, size_t count) {
  flushCarry();
  if (anchorN_ && !skip_) noteAnchors(name, attrs, count);
  const Tag t = classify(name);
  if (t >= kBr) {  // vazio
    if (skip_) return;
    if (t == kBr) {
      if (blockOpen_) pendingBreak_ = true;
    } else if (t == kHr) {
      placeholder(BlockType::Rule, nullptr, 0);
    } else if (t == kImg) {
      const xml::Attr* alt = findAttr(attrs, count, "alt");
      const uint32_t start = static_cast<uint32_t>(kFlowHeaderSize + body_ + 2);  // depois do 0x1E K
      placeholder(BlockType::Image, alt ? alt->value : "", alt ? alt->valueLen : 0);
      noteImage(findAttr(attrs, count, "src"), start);
    }
    return;
  }
  uint8_t style = tagStyle(t);
  if (const xml::Attr* css = findAttr(attrs, count, "style")) style |= cssStyle(css->value);
  if (!skip_) {
    if (isBlockTag(t)) {
      if (depth_ > 0 && stack_[depth_ - 1].tag == kP) popTo(depth_ - 1);  // bloco fecha o <p> aberto (HTML)
      breakBlock();
    }
    if (t == kLi) {
      listPrefix_ = true;
      listNumber_ = 0;
      for (int i = depth_ - 1; i >= 0; --i) {
        if (stack_[i].tag == kOl) {
          listNumber_ = ++stack_[i].count;
          break;
        }
        if (stack_[i].tag == kUl) break;
      }
    } else if (t == kFigcap && imgOpen_ && textChars_ == imgText_ && depth_ < kMaxDepth) {
      capDepth_ = static_cast<uint8_t>(depth_ + 1);  // legenda logo depois da imagem
      imgOpen_ = false;
    } else if (t == kTd && blockOpen_) {
      pendingSpace_ = true;
    } else if (t == kSvg) {
      placeholder(BlockType::Image, "", 0);
      resume_ = false;
    }
  }
  push(t, style);
}

void ChapterConverter::endElement(const char* name) {
  flushCarry();
  const Tag t = classify(name);
  if (t >= kBr) return;
  if (overflow_ > 0) {  // além do limite não há pilha: cada fechamento consome um excedente
    --overflow_;
    return;
  }
  for (int i = depth_ - 1; i >= 0; --i) {
    if (stack_[i].tag == t) {
      popTo(i);
      return;
    }
  }
  flags_ |= kFlagMarkupRecovered;  // fechamento órfão: ignorado
}

void ChapterConverter::text(const char* data, size_t len) {
  if (skip_) return;
  const auto* d = reinterpret_cast<const uint8_t*>(data);
  size_t i = 0;
  if (carryLen_) {  // completa uma sequência UTF-8 partida entre dois pedaços
    const size_t need = seqLen(carry_[0]);
    while (carryLen_ < need && i < len && isCont(d[i])) carry_[carryLen_++] = d[i++];
    if (carryLen_ < need && i == len) return;
    flushCarry();
  }
  while (i < len) {
    const uint8_t b = d[i];
    if (b < 0x80) {
      codepoint(b);
      ++i;
      continue;
    }
    const size_t need = seqLen(b);
    if (need > 1 && i + need > len) {
      bool partial = true;
      for (size_t k = i + 1; k < len; ++k) partial = partial && isCont(d[k]);
      if (partial) {
        while (i < len) carry_[carryLen_++] = d[i++];
        return;
      }
    }
    size_t p = i;
    const char32_t cp = text::decodeUtf8(d, len, p);
    if (cp == text::kReplacement && !(p - i == 3 && b == 0xEF && d[i + 1] == 0xBF && d[i + 2] == 0xBD))
      flags_ |= kFlagBadEncoding;
    codepoint(cp);
    i = p;
  }
}

void ChapterConverter::flushCarry() {
  if (!carryLen_) return;
  size_t p = 0;
  const uint8_t n = carryLen_;
  carryLen_ = 0;
  while (p < n) {
    const char32_t cp = text::decodeUtf8(carry_, n, p);
    if (cp == text::kReplacement) flags_ |= kFlagBadEncoding;
    if (!skip_) codepoint(cp);
  }
}

void ChapterConverter::codepoint(char32_t cp) {
  if (pre_ && cp == '\n') {
    if (blockOpen_) pendingBreak_ = true;
    return;
  }
  if (isSpace(cp)) {
    if (blockOpen_ && !pendingSpace_) {
      pendingSpace_ = true;
      spaceStyle_ = styleCache_;  // o espaço tem o estilo de onde apareceu ("<b>forte</b> e": normal)
    }
    return;
  }
  if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0) || cp == 0xFEFF) return;
  if (!blockOpen_) {
    openBlock(resume_);
  } else if (pendingBreak_) {
    openBlock(true);
  } else if (pendingSpace_) {
    if (blockBytes_ >= kCutAfterBytes) {
      openBlock(true);  // corte forçado: o espaço vira o corte
    } else {
      if (spaceStyle_ != emittedStyle_) {
        putByte(kMarkStyle);
        putByte(static_cast<uint8_t>(0x40 | spaceStyle_));
        emittedStyle_ = spaceStyle_;
      }
      putCp(' ');
    }
  }
  pendingSpace_ = false;
  if (blockBytes_ + utf8Len(cp) > kMaxBlockBytes) openBlock(true);  // sem espaço: corte à força
  if (styleCache_ != emittedStyle_) {
    putByte(kMarkStyle);
    putByte(static_cast<uint8_t>(0x40 | styleCache_));
    emittedStyle_ = styleCache_;
  }
  const uint32_t at = static_cast<uint32_t>(kFlowHeaderSize + body_);
  uint32_t target = at;
  const bool heading = isHeading(blockType_);
  if (blockBytes_ == 0 && !blockCont_ && heading) {  // 1º caractere de um título
    // Logo depois de um título curto (o número do capítulo: "XX", "Capítulo 3"), a âncora vale do início dele.
    if (prevHeading_ && headLen_ <= kShortHeading) target = headStart_;
    headStart_ = at;
    headLen_ = 0;
    prevHeading_ = true;
  }
  if (anchorsPending_) resolveAnchors(target);
  ++textChars_;
  putCp(cp);
  if (heading) headLen_ = static_cast<uint16_t>(headLen_ + utf8Len(cp));
}
}  // namespace cyd::epub
