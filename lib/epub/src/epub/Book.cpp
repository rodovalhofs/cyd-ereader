#include "epub/Book.h"

#include <cstring>

// Formato do índice book.idx, versão 2 (little-endian; a 2 acrescentou o fragmento no sumário). Mudou o formato -> muda kIndexVersion -> Corrupt -> reindexar.
//   0   'C' 'Y' 'D' 'I'
//   4   u8  versão (kIndexVersion)
//   5   u8  TocSource
//   6   u16 spineCount
//   8   u16 tocCount
//   10  u8  CoverType
//   11  u8  reservado
//   12  u32 totalUncompressed
//   16  capa: zip::Entry serializada (20 B: localOffset, compressedSize, uncompressedSize, crc32, method u16, flags u16)
//   36  u32 bytes da área do sumário
//   40  u32 tamanho total do arquivo (integridade: arquivo truncado -> Corrupt)
//   44  reservado (zeros) até 64
//   64  título [256], autor [128], idioma [16] — UTF-8 terminado em NUL
//   464 spine: spineCount × 24 B = zip::Entry (20 B; flags bit 15 = presente no ZIP) + u32 hash do caminho
//   ... sumário: por entrada, u16 índice no spine, u8 nível, u8 n, u32 fragmento (anchorHash; 0 = nenhum),
//       n bytes de título UTF-8
namespace cyd::epub {
namespace {
constexpr uint8_t kIndexVersion = 2;
constexpr uint32_t kTocRecHead = 8;
constexpr uint32_t kHeaderBytes = 64;
constexpr uint32_t kMetaBytes = kMaxTitle + kMaxAuthor + kMaxLanguage;
constexpr uint32_t kSpineStart = kHeaderBytes + kMetaBytes;  // 464
constexpr uint32_t kSpineRecord = 24;
constexpr uint16_t kPresent = 0x8000;
constexpr uint32_t kMetaFileLimit = 4u << 20;  // container/OPF/nav/NCX/encryption.xml
constexpr uint32_t kCoverLimit = 2u << 20;

void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
void putEntry(uint8_t* p, const zip::Entry& e, uint16_t extraFlags) {
  put32(p, e.localOffset);
  put32(p + 4, e.compressedSize);
  put32(p + 8, e.uncompressedSize);
  put32(p + 12, e.crc32);
  put16(p + 16, e.method);
  put16(p + 18, static_cast<uint16_t>(e.flags | extraFlags));
}
zip::Entry getEntry(const uint8_t* p) {
  zip::Entry e;
  e.localOffset = get32(p);
  e.compressedSize = get32(p + 4);
  e.uncompressedSize = get32(p + 8);
  e.crc32 = get32(p + 12);
  e.method = get16(p + 16);
  e.flags = get16(p + 18);
  return e;
}

bool writeAt(store::File& f, uint32_t pos, const uint8_t* d, size_t n) {
  return f.seek(pos) && f.write(d, n) == static_cast<int32_t>(n);
}
bool readAt(store::File& f, uint32_t pos, uint8_t* d, size_t n) {
  if (!f.seek(pos)) return false;
  size_t got = 0;
  while (got < n) {
    const int32_t r = f.read(d + got, n - got);
    if (r <= 0) return false;
    got += static_cast<size_t>(r);
  }
  return true;
}

uint32_t fnv1a(const char* s, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; ++i) {
    h ^= static_cast<uint8_t>(s[i]);
    h *= 16777619u;
  }
  return h;
}
uint32_t fnv1a(const char* s) { return fnv1a(s, std::strlen(s)); }

char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }
bool ieq(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b)
    if (lowerAscii(*a) != lowerAscii(*b)) return false;
  return *a == *b;
}
bool isName(const char* name, const char* want) { return ieq(xml::localName(name), want); }
const xml::Attr* attr(const xml::Attr* a, size_t n, const char* name) {
  for (size_t i = 0; i < n; ++i)
    if (ieq(xml::localName(a[i].name), name)) return &a[i];
  return nullptr;
}
const char* attrValue(const xml::Attr* a, size_t n, const char* name) {
  const xml::Attr* x = attr(a, n, name);
  return x && !x->truncated ? x->value : nullptr;
}
// Lista de tokens separada por espaço (properties="nav cover-image", epub:type="toc").
bool hasToken(const char* list, const char* tok) {
  const size_t n = std::strlen(tok);
  for (const char* p = list; *p;) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    const char* s = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') ++p;
    if (static_cast<size_t>(p - s) == n && std::strncmp(s, tok, n) == 0) return true;
  }
  return false;
}
int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

// Resolve href (relativo a baseDir, que termina em '/' ou é vazio) para um caminho no ZIP: tira #fragmento e
// ?consulta, decodifica %XX, normaliza "." e "..". false: esquema (http:, data:...), escapa da raiz, vazio, longo
// demais ou nome inseguro.
bool resolveHref(const char* baseDir, const char* href, char out[kMaxPath]) {
  size_t hl = 0;
  while (href[hl] && href[hl] != '#' && href[hl] != '?') ++hl;
  for (size_t i = 0; i < hl; ++i) {  // esquema: letras seguidas de ':' antes de qualquer '/'
    const char c = href[i];
    if (c == ':') return false;
    if (c == '/') break;
  }
  char tmp[kMaxPath];
  size_t tl = 0;
  const bool rooted = hl > 0 && href[0] == '/';
  if (!rooted) {
    const size_t bl = std::strlen(baseDir);
    if (bl >= kMaxPath) return false;
    std::memcpy(tmp, baseDir, bl);
    tl = bl;
  }
  for (size_t i = 0; i < hl; ++i) {
    char c = href[i];
    if (c == '%' && i + 2 < hl && hexVal(href[i + 1]) >= 0 && hexVal(href[i + 2]) >= 0) {
      c = static_cast<char>(hexVal(href[i + 1]) * 16 + hexVal(href[i + 2]));
      i += 2;
    }
    if (c == '\0' || c == '\\') return false;
    if (tl + 1 >= kMaxPath) return false;
    tmp[tl++] = c;
  }
  // Normaliza segmento a segmento.
  size_t ol = 0;
  size_t i = 0;
  while (i < tl) {
    size_t j = i;
    while (j < tl && tmp[j] != '/') ++j;
    const size_t sl = j - i;
    if (sl == 0 || (sl == 1 && tmp[i] == '.')) {
      // ignora
    } else if (sl == 2 && tmp[i] == '.' && tmp[i + 1] == '.') {
      if (ol == 0) return false;  // escapa da raiz do container
      while (ol > 0 && out[ol - 1] != '/') --ol;
      if (ol > 0) --ol;
    } else {
      if (ol > 0) out[ol++] = '/';
      std::memcpy(out + ol, tmp + i, sl);
      ol += sl;
    }
    i = j + 1;
  }
  out[ol] = '\0';
  return ol > 0 && zip::isSafeName(out, ol);
}
// Diretório de um caminho ("OEBPS/content.opf" -> "OEBPS/"), em out.
void dirOf(const char* path, char out[kMaxPath]) {
  const char* slash = std::strrchr(path, '/');
  const size_t n = slash ? static_cast<size_t>(slash - path) + 1 : 0;
  std::memcpy(out, path, n);
  out[n] = '\0';
}
uint32_t pathHash(const char* s, size_t n) { return fnv1a(s, n); }

namespace {

// Acumula texto num buffer: espaços colapsados, sem espaço nas pontas, corte numa fronteira de code point.
struct TextAcc {
  char* buf;
  size_t cap;
  size_t len = 0;
  bool space = false, full = false;
  uint8_t need = 0;  // bytes de continuação ainda aceitos da sequência atual
  TextAcc(char* b, size_t c) : buf(b), cap(c) {}  // não limpa buf: a 2ª passada do OPF reusa os metadados
  void add(const char* d, size_t n) {
    for (size_t i = 0; i < n && !full; ++i) {
      const uint8_t c = static_cast<uint8_t>(d[i]);
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        space = len > 0;
        continue;
      }
      if (c < 0x20) continue;
      if ((c & 0xC0) == 0x80) {
        if (need) {
          buf[len++] = static_cast<char>(c);
          --need;
          buf[len] = '\0';
        }
        continue;
      }
      const size_t seq = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
      if (len + (space ? 1 : 0) + seq + 1 > cap) {
        full = true;
        break;
      }
      if (space) buf[len++] = ' ';
      space = false;
      buf[len++] = static_cast<char>(c);
      need = static_cast<uint8_t>(seq - 1);
      buf[len] = '\0';
    }
  }
};

class XmlSink : public inflate::Sink {
 public:
  explicit XmlSink(xml::Tokenizer& t) : t_(t) {}
  bool write(const uint8_t* d, size_t n) override {
    t_.feed(d, n);
    return true;
  }

 private:
  xml::Tokenizer& t_;
};

// Extrai uma entrada pelo tokenizador. NotFound se não existir.
zip::ExtractStatus parseEntry(store::File& epub, Workspace& ws, const inflate::Window& win, const zip::Entry& e,
                              xml::Handler& h) {
  ws.xml.reset(h);
  XmlSink sink(ws.xml);
  zip::Limits lim;
  lim.maxOutput = kMetaFileLimit;
  const zip::ExtractResult r = zip::extract(epub, e, ws.inflater, win, sink, lim);
  ws.xml.finish();
  return r.status;
}

// ------------------------------------------------ handlers -----------------------------------------------
class ContainerHandler : public xml::Handler {
 public:
  explicit ContainerHandler(char* out) : out_(out) { out_[0] = '\0'; }
  void startElement(const char* name, const xml::Attr* a, size_t n) override {
    if (!isName(name, "rootfile")) return;
    const char* path = attrValue(a, n, "full-path");
    const char* type = attrValue(a, n, "media-type");
    if (!path) return;
    const bool opf = type && ieq(type, "application/oebps-package+xml");
    if (out_[0] && (!opf || preferred_)) return;  // fica com o primeiro rootfile OPF
    if (resolveHref("", path, out_)) preferred_ = opf;
  }

 private:
  char* out_;
  bool preferred_ = false;
};

class EncryptionHandler : public xml::Handler {
 public:
  void startElement(const char* name, const xml::Attr* a, size_t n) override {
    if (!isName(name, "EncryptionMethod")) return;
    const char* alg = attrValue(a, n, "Algorithm");
    if (!alg) {
      drm = true;
      return;
    }
    // Ofuscação de fonte (IDPF e Adobe) não é DRM: o aparelho não usa fontes embutidas (ADR-0006 §9).
    if (std::strcmp(alg, "http://www.idpf.org/2008/embedding") != 0 && std::strcmp(alg, "http://ns.adobe.com/pdf/enc#RC") != 0)
      drm = true;
  }
  bool drm = false;
};

CoverType coverTypeOf(const char* mediaType, const char* path) {
  if (mediaType) {
    if (ieq(mediaType, "image/jpeg") || ieq(mediaType, "image/jpg")) return CoverType::Jpeg;
    if (ieq(mediaType, "image/png")) return CoverType::Png;
    if (std::strncmp(mediaType, "image/", 6) == 0) return CoverType::Other;
    return CoverType::None;  // capa que não é imagem (ex.: XHTML): ignorada
  }
  const char* dot = path ? std::strrchr(path, '.') : nullptr;
  if (dot && (ieq(dot, ".jpg") || ieq(dot, ".jpeg"))) return CoverType::Jpeg;
  if (dot && ieq(dot, ".png")) return CoverType::Png;
  return CoverType::None;
}

// OPF em duas passadas: (1) metadados, propriedades do manifest e spine; (2) manifest de novo, agora sabendo o
// id do NCX (spine@toc vem depois do manifest) e os idrefs do spine.
class OpfHandler : public xml::Handler {
 public:
  OpfHandler(int pass, IndexScratch& s, BookInfo& info, const char* baseDir)
      : pass_(pass), s_(s), info_(info), base_(baseDir), title_(info.title, kMaxTitle),
        author_(info.author, kMaxAuthor), lang_(info.language, kMaxLanguage) {
    if (pass == 2) {  // não apaga os metadados da 1ª passada
      title_.full = author_.full = lang_.full = true;
    }
  }
  void startElement(const char* name, const xml::Attr* a, size_t n) override {
    const char* local = xml::localName(name);
    if (pass_ == 1) {
      if (ieq(local, "title") && !gotTitle_) capture_ = &title_;
      else if (ieq(local, "creator") && !gotAuthor_) capture_ = &author_;
      else if (ieq(local, "language") && !gotLang_) capture_ = &lang_;
      else if (ieq(local, "meta")) {
        const char* nm = attrValue(a, n, "name");
        const char* content = attrValue(a, n, "content");
        if (nm && content && ieq(nm, "cover")) {
          coverIdHash = fnv1a(content);
          haveCoverId = true;
        }
      } else if (ieq(local, "item")) {
        const char* props = attrValue(a, n, "properties");
        const char* href = attrValue(a, n, "href");
        if (props && href) {
          if (hasToken(props, "nav") && !s_.navPath[0] && !resolveHref(base_, href, s_.navPath)) s_.navPath[0] = '\0';
          if (hasToken(props, "cover-image") && !s_.coverPath[0]) {
            const CoverType t = coverTypeOf(attrValue(a, n, "media-type"), href);
            if (t != CoverType::None && resolveHref(base_, href, s_.coverPath)) info_.coverType = t;
            else s_.coverPath[0] = '\0';
          }
        }
      } else if (ieq(local, "spine")) {
        sawSpine = true;
        if (const char* toc = attrValue(a, n, "toc")) {
          tocIdHash = fnv1a(toc);
          haveTocId = true;
        }
      } else if (ieq(local, "itemref")) {
        const char* idref = attrValue(a, n, "idref");
        if (!idref) return;
        if (spineCount >= kMaxSpine) {
          truncated = true;
          return;
        }
        s_.spine[spineCount++] = fnv1a(idref);
      }
      return;
    }
    // 2ª passada
    if (!ieq(local, "item")) return;
    const char* id = attrValue(a, n, "id");
    const char* href = attrValue(a, n, "href");
    const char* type = attrValue(a, n, "media-type");
    if (!id || !href) return;
    const uint32_t h = fnv1a(id);
    const bool ncxType = type && ieq(type, "application/x-dtbncx+xml");
    if (!s_.ncxPath[0] && ((haveTocId && h == tocIdHash) || (!haveTocId && ncxType)))
      if (!resolveHref(base_, href, s_.ncxPath)) s_.ncxPath[0] = '\0';
    if (haveCoverId && h == coverIdHash && !s_.coverPath[0]) {
      const CoverType t = coverTypeOf(type, href);
      if (t != CoverType::None && resolveHref(base_, href, s_.coverPath)) info_.coverType = t;
      else s_.coverPath[0] = '\0';
    }
    char path[kMaxPath];
    bool resolved = false, valid = false;
    for (uint16_t i = 0; i < spineCount; ++i) {
      if ((s_.found[i / 8] >> (i % 8)) & 1) continue;  // já resolvido
      if (s_.spine[i] != h) continue;
      if (!resolved) {
        valid = resolveHref(base_, href, path);
        resolved = true;
      }
      if (!valid) continue;  // href inválido/fora da raiz: o item cai na compactação
      s_.spine[i] = fnv1a(path);
      s_.found[i / 8] = static_cast<uint8_t>(s_.found[i / 8] | (1u << (i % 8)));
    }
  }
  void endElement(const char*) override {
    if (!capture_) return;
    if (capture_ == &title_) gotTitle_ = true;
    if (capture_ == &author_) gotAuthor_ = true;
    if (capture_ == &lang_) gotLang_ = true;
    capture_ = nullptr;
  }
  void text(const char* d, size_t n) override {
    if (capture_) capture_->add(d, n);
  }

  uint16_t spineCount = 0;
  bool sawSpine = false, truncated = false;
  bool haveCoverId = false, haveTocId = false;
  uint32_t coverIdHash = 0, tocIdHash = 0;

 private:
  int pass_;
  IndexScratch& s_;
  BookInfo& info_;
  const char* base_;
  TextAcc title_, author_, lang_;
  TextAcc* capture_ = nullptr;
  bool gotTitle_ = false, gotAuthor_ = false, gotLang_ = false;
};

// Hash do #fragmento de um href (%XX decodificado), como o conversor calcula do id; 0 sem fragmento.
uint32_t fragmentHash(const char* href) {
  const char* f = std::strchr(href, '#');
  if (!f || !f[1]) return 0;
  ++f;
  char buf[kMaxPath];
  size_t n = 0;
  for (size_t i = 0; f[i] && n + 1 < sizeof(buf); ++i) {
    char c = f[i];
    if (c == '%' && f[i + 1] && f[i + 2] && hexVal(f[i + 1]) >= 0 && hexVal(f[i + 2]) >= 0) {
      c = static_cast<char>(hexVal(f[i + 1]) * 16 + hexVal(f[i + 2]));
      i += 2;
    }
    buf[n++] = c;
  }
  return anchorHash(buf, n);
}

// Grava as entradas do sumário no fim do índice.
struct TocWriter {
  store::File& idx;
  const IndexScratch& s;
  uint16_t spineCount;
  uint32_t pos;  // próxima posição de escrita
  uint32_t bytes = 0;
  uint16_t count = 0;
  bool truncated = false, io = false;
  void add(const char* href, const char* baseDir, uint8_t level, const char* title) {
    char path[kMaxPath];
    if (!title[0] || !resolveHref(baseDir, href, path)) return;
    const uint32_t h = fnv1a(path);
    uint16_t spine = 0;
    while (spine < spineCount && s.spine[spine] != h) ++spine;
    if (spine == spineCount) return;  // link para fora do spine (inexistente): ignorado
    if (count >= kMaxToc) {
      truncated = true;
      return;
    }
    uint8_t rec[kTocRecHead + kMaxTocTitle];
    const size_t tl = std::strlen(title);
    put16(rec, spine);
    rec[2] = level;
    rec[3] = static_cast<uint8_t>(tl);
    put32(rec + 4, fragmentHash(href));
    std::memcpy(rec + kTocRecHead, title, tl);
    if (!writeAt(idx, pos, rec, kTocRecHead + tl)) {
      io = true;
      return;
    }
    pos += static_cast<uint32_t>(kTocRecHead + tl);
    bytes += static_cast<uint32_t>(kTocRecHead + tl);
    ++count;
  }
};

// EPUB 3: <nav epub:type="toc"> com <ol><li><a href>…</a>; nível = profundidade do <ol>.
class NavHandler : public xml::Handler {
 public:
  NavHandler(TocWriter& w, const char* baseDir, char* hrefBuf)
      : w_(w), base_(baseDir), href_(hrefBuf), label_(labelBuf_, sizeof(labelBuf_)) {
    labelBuf_[0] = '\0';
  }
  void startElement(const char* name, const xml::Attr* a, size_t n) override {
    const char* local = xml::localName(name);
    if (ieq(local, "nav")) {
      const char* type = attrValue(a, n, "type");
      if (inNav_) ++navDepth_;
      else if (type && hasToken(type, "toc")) {
        inNav_ = true;
        navDepth_ = 1;
      }
      return;
    }
    if (!inNav_) return;
    if (ieq(local, "ol")) ++ol_;
    else if (ieq(local, "a")) {
      const char* href = attrValue(a, n, "href");
      inA_ = href != nullptr;
      if (inA_) {
        std::strncpy(href_, href, kMaxPath - 1);
        href_[kMaxPath - 1] = '\0';
        label_ = TextAcc(labelBuf_, sizeof(labelBuf_));
        labelBuf_[0] = '\0';
      }
    }
  }
  void endElement(const char* name) override {
    const char* local = xml::localName(name);
    if (ieq(local, "nav") && inNav_) {
      if (--navDepth_ == 0) inNav_ = false;
      return;
    }
    if (!inNav_) return;
    if (ieq(local, "ol") && ol_ > 0) --ol_;
    else if (ieq(local, "a") && inA_) {
      inA_ = false;
      w_.add(href_, base_, static_cast<uint8_t>(ol_ > 0 ? ol_ - 1 : 0), labelBuf_);
    }
  }
  void text(const char* d, size_t n) override {
    if (inA_) label_.add(d, n);
  }

 private:
  TocWriter& w_;
  const char* base_;
  bool inNav_ = false, inA_ = false;
  uint16_t navDepth_ = 0;
  uint8_t ol_ = 0;
  char* href_;  // IndexScratch::tocHref (fora da pilha)
  char labelBuf_[kMaxTocTitle];
  TextAcc label_;
};

// EPUB 2: <navPoint><navLabel><text>…</text></navLabel><content src/>; nível = profundidade do navPoint.
class NcxHandler : public xml::Handler {
 public:
  NcxHandler(TocWriter& w, const char* baseDir, char* hrefBuf)
      : w_(w), base_(baseDir), href_(hrefBuf), label_(labelBuf_, sizeof(labelBuf_)) {
    labelBuf_[0] = '\0';
  }
  void startElement(const char* name, const xml::Attr* a, size_t n) override {
    const char* local = xml::localName(name);
    if (ieq(local, "navPoint")) {
      if (depth_ < 255) ++depth_;
      pending_ = false;
      haveHref_ = haveLabel_ = false;
      label_ = TextAcc(labelBuf_, sizeof(labelBuf_));
      labelBuf_[0] = '\0';
    } else if (depth_ && ieq(local, "navLabel")) {
      inLabel_ = true;
    } else if (depth_ && inLabel_ && ieq(local, "text")) {
      inText_ = true;
    } else if (depth_ && ieq(local, "content")) {
      const char* src = attrValue(a, n, "src");
      if (src && !haveHref_) {
        std::strncpy(href_, src, kMaxPath - 1);
        href_[kMaxPath - 1] = '\0';
        haveHref_ = true;
        emitIfReady();
      }
    }
  }
  void endElement(const char* name) override {
    const char* local = xml::localName(name);
    if (ieq(local, "navPoint")) {
      if (depth_) --depth_;
      haveHref_ = haveLabel_ = false;
    } else if (ieq(local, "text") && inText_) {
      inText_ = false;
      haveLabel_ = labelBuf_[0] != '\0';
      emitIfReady();
    } else if (ieq(local, "navLabel")) {
      inLabel_ = false;
    }
  }
  void text(const char* d, size_t n) override {
    if (inText_) label_.add(d, n);
  }

 private:
  void emitIfReady() {
    if (!haveHref_ || !haveLabel_ || pending_) return;
    pending_ = true;  // uma entrada por navPoint
    w_.add(href_, base_, static_cast<uint8_t>(depth_ - 1), labelBuf_);
  }
  TocWriter& w_;
  const char* base_;
  uint8_t depth_ = 0;
  bool inLabel_ = false, inText_ = false, haveHref_ = false, haveLabel_ = false, pending_ = false;
  char* href_;  // IndexScratch::tocHref (fora da pilha)
  char labelBuf_[kMaxTocTitle];
  TextAcc label_;
};

// Uma passada no diretório central: casa caminhos do spine, capa, nav e NCX pelos hashes.
struct ScanCtx {
  store::File& idx;
  IndexScratch& s;
  uint16_t spineCount;
  uint32_t coverHash, navHash, ncxHash;
  bool wantCover, wantNav, wantNcx;
  zip::Entry cover, nav, ncx;
  bool haveCover = false, haveNav = false, haveNcx = false;
  uint32_t total = 0;
  bool io = false;
};
bool scanVisit(const char* name, size_t len, const zip::Entry& e, void* p) {
  auto* c = static_cast<ScanCtx*>(p);
  const uint32_t h = fnv1a(name, len);
  for (uint16_t i = 0; i < c->spineCount; ++i) {
    if (c->s.spine[i] != h || ((c->s.found[i / 8] >> (i % 8)) & 1)) continue;  // nome repetido: vale o 1º
    uint8_t rec[kSpineRecord];
    putEntry(rec, e, kPresent);
    put32(rec + 20, h);
    if (!writeAt(c->idx, kSpineStart + i * kSpineRecord, rec, sizeof(rec))) {
      c->io = true;
      return false;
    }
    c->s.found[i / 8] = static_cast<uint8_t>(c->s.found[i / 8] | (1u << (i % 8)));
    // Tamanhos declarados (EPUB hostil) podem somar mais de 4 GiB: satura em vez de dar a volta.
    c->total = e.uncompressedSize > 0xFFFFFFFFu - c->total ? 0xFFFFFFFFu : c->total + e.uncompressedSize;
  }
  if (c->wantCover && !c->haveCover && h == c->coverHash) {
    c->cover = e;
    c->haveCover = true;
  }
  if (c->wantNav && !c->haveNav && h == c->navHash) {
    c->nav = e;
    c->haveNav = true;
  }
  if (c->wantNcx && !c->haveNcx && h == c->ncxHash) {
    c->ncx = e;
    c->haveNcx = true;
  }
  return true;
}

IndexResult fail(Status st, Problem p) { return IndexResult{st, p, 0}; }
Problem problemOf(zip::ExtractStatus st, Problem otherwise) {
  if (st == zip::ExtractStatus::Encrypted) return Problem::Encrypted;
  if (st == zip::ExtractStatus::IoError) return Problem::Io;
  return otherwise;
}
bool usable(zip::ExtractStatus st) {
  return st == zip::ExtractStatus::Ok || st == zip::ExtractStatus::CrcMismatch || st == zip::ExtractStatus::Truncated;
}
}  // namespace

// --------------------------------------------------------------------------------------------------------
IndexResult indexBook(store::File& epub, store::File& idx, Workspace& ws, const inflate::Window& win, BookInfo& info) {
  info = BookInfo{};
  IndexScratch& s = ws.index;
  s.opfPath[0] = s.navPath[0] = s.ncxPath[0] = s.coverPath[0] = '\0';
  std::memset(s.found, 0, sizeof(s.found));
  uint16_t warnings = 0;

  Status st = ws.zip.open(epub);
  if (st != Status::Ok) return fail(st == Status::IoError ? Status::IoError : Status::Corrupt, st == Status::IoError ? Problem::Io : Problem::NotZip);

  // DRM (RF-20): encryption.xml cifrando conteúdo.
  zip::Entry e;
  st = ws.zip.find("META-INF/encryption.xml", e);
  if (st == Status::Ok) {
    EncryptionHandler eh;
    const zip::ExtractStatus x = parseEntry(epub, ws, win, e, eh);
    if (eh.drm) return fail(Status::Unsupported, Problem::Drm);
    if (x == zip::ExtractStatus::IoError) return fail(Status::IoError, Problem::Io);
  } else if (st != Status::NotFound) {
    return fail(st, st == Status::IoError ? Problem::Io : Problem::NotZip);
  }

  // container.xml -> caminho do OPF.
  st = ws.zip.find("META-INF/container.xml", e);
  if (st != Status::Ok) return fail(st, st == Status::NotFound ? Problem::NoContainer : st == Status::IoError ? Problem::Io : Problem::NotZip);
  {
    ContainerHandler ch(s.opfPath);
    const zip::ExtractStatus x = parseEntry(epub, ws, win, e, ch);
    if (!usable(x)) return fail(Status::Corrupt, problemOf(x, Problem::NoContainer));
    if (!s.opfPath[0]) return fail(Status::Corrupt, Problem::NoContainer);
  }

  // OPF, 1ª passada: metadados, nav/capa (EPUB 3), spine.
  zip::Entry opf;
  st = ws.zip.find(s.opfPath, opf);
  if (st != Status::Ok) return fail(st, st == Status::NotFound ? Problem::NoPackage : st == Status::IoError ? Problem::Io : Problem::NotZip);
  char* base = s.dirPath;
  dirOf(s.opfPath, base);
  OpfHandler p1(1, s, info, base);
  zip::ExtractStatus x = parseEntry(epub, ws, win, opf, p1);
  if (!usable(x)) return fail(Status::Corrupt, problemOf(x, Problem::NoPackage));
  if (!p1.sawSpine || p1.spineCount == 0) return fail(Status::Corrupt, Problem::NoSpine);
  if (p1.truncated) warnings |= kWarnSpineTruncated;

  // 2ª passada: resolve idref -> caminho; NCX e capa EPUB 2.
  OpfHandler p2(2, s, info, base);
  p2.spineCount = p1.spineCount;
  p2.haveCoverId = p1.haveCoverId;
  p2.coverIdHash = p1.coverIdHash;
  p2.haveTocId = p1.haveTocId;
  p2.tocIdHash = p1.tocIdHash;
  x = parseEntry(epub, ws, win, opf, p2);
  if (!usable(x)) return fail(Status::Corrupt, problemOf(x, Problem::NoPackage));
  uint16_t n = 0;
  for (uint16_t i = 0; i < p1.spineCount; ++i) {  // compacta: fora os itens sem caminho válido
    if ((s.found[i / 8] >> (i % 8)) & 1) s.spine[n++] = s.spine[i];
  }
  if (n < p1.spineCount) warnings |= kWarnSpineDropped;
  if (n == 0) return fail(Status::Corrupt, Problem::NoSpine);
  std::memset(s.found, 0, sizeof(s.found));
  info.spineCount = n;

  // Metadados e spine provisório no índice.
  uint8_t zero[kSpineRecord] = {};
  uint8_t header[kHeaderBytes] = {};
  if (!writeAt(idx, 0, header, sizeof(header)) ||
      idx.write(reinterpret_cast<const uint8_t*>(info.title), kMaxTitle) != static_cast<int32_t>(kMaxTitle) ||
      idx.write(reinterpret_cast<const uint8_t*>(info.author), kMaxAuthor) != static_cast<int32_t>(kMaxAuthor) ||
      idx.write(reinterpret_cast<const uint8_t*>(info.language), kMaxLanguage) != static_cast<int32_t>(kMaxLanguage))
    return fail(Status::IoError, Problem::Io);
  for (uint16_t i = 0; i < n; ++i)
    if (idx.write(zero, sizeof(zero)) != static_cast<int32_t>(sizeof(zero))) return fail(Status::IoError, Problem::Io);

  // Uma passada no diretório central.
  ScanCtx c{idx, s, n, fnv1a(s.coverPath), fnv1a(s.navPath), fnv1a(s.ncxPath), s.coverPath[0] != '\0',
            s.navPath[0] != '\0', s.ncxPath[0] != '\0', {}, {}, {}};
  st = ws.zip.scan(scanVisit, &c);
  if (c.io) return fail(Status::IoError, Problem::Io);
  if (st != Status::Ok) return fail(st, st == Status::IoError ? Problem::Io : Problem::NotZip);
  for (uint16_t i = 0; i < n; ++i)
    if (!((s.found[i / 8] >> (i % 8)) & 1)) warnings |= kWarnSpineMissing;
  info.totalUncompressed = c.total;
  if (c.haveCover && info.coverType != CoverType::None) info.cover = c.cover;
  else info.coverType = CoverType::None;

  // Sumário: nav (EPUB 3) tem preferência; sem entradas válidas, tenta o NCX; senão, nenhum (RF-17: spine).
  TocWriter tw{idx, s, n, kSpineStart + n * kSpineRecord};
  if (c.haveNav) {
    dirOf(s.navPath, s.dirPath);  // o diretório do OPF não é mais usado daqui em diante
    NavHandler nh(tw, s.dirPath, s.tocHref);
    parseEntry(epub, ws, win, c.nav, nh);
    if (tw.count) info.tocSource = TocSource::Nav;
  }
  if (!tw.count && !tw.io && c.haveNcx) {
    dirOf(s.ncxPath, s.dirPath);
    NcxHandler xh(tw, s.dirPath, s.tocHref);
    parseEntry(epub, ws, win, c.ncx, xh);
    if (tw.count) info.tocSource = TocSource::Ncx;
  }
  if (tw.io) return fail(Status::IoError, Problem::Io);
  if (!tw.count) warnings |= kWarnTocUnavailable;
  if (tw.truncated) warnings |= kWarnTocTruncated;
  info.tocCount = tw.count;

  // Cabeçalho definitivo.
  std::memcpy(header, "CYDI", 4);
  header[4] = kIndexVersion;
  header[5] = static_cast<uint8_t>(info.tocSource);
  put16(header + 6, info.spineCount);
  put16(header + 8, info.tocCount);
  header[10] = static_cast<uint8_t>(info.coverType);
  put32(header + 12, info.totalUncompressed);
  putEntry(header + 16, info.cover, 0);
  put32(header + 36, tw.bytes);
  put32(header + 40, tw.pos);
  if (!writeAt(idx, 0, header, sizeof(header)) || !idx.flush()) return fail(Status::IoError, Problem::Io);
  return IndexResult{Status::Ok, Problem::None, warnings};
}

// --------------------------------------------------------------------------------------------------------
Status BookIndex::open(store::File& idx, BookInfo& info) {
  f_ = &idx;
  spineCount_ = tocCount_ = 0;
  info = BookInfo{};
  uint8_t h[kHeaderBytes];
  if (idx.size() < kSpineStart || !readAt(idx, 0, h, sizeof(h))) return Status::Corrupt;
  if (std::memcmp(h, "CYDI", 4) != 0 || h[4] != kIndexVersion) return Status::Corrupt;
  const uint16_t spine = get16(h + 6), toc = get16(h + 8);
  const uint32_t tocBytes = get32(h + 36), total = get32(h + 40);
  if (spine == 0 || spine > kMaxSpine || toc > kMaxToc || h[5] > static_cast<uint8_t>(TocSource::Ncx) ||
      h[10] > static_cast<uint8_t>(CoverType::Other))
    return Status::Corrupt;
  if (total != idx.size() || total != kSpineStart + spine * kSpineRecord + tocBytes) return Status::Corrupt;
  if (!readAt(idx, kHeaderBytes, reinterpret_cast<uint8_t*>(info.title), kMaxTitle) ||
      !readAt(idx, kHeaderBytes + kMaxTitle, reinterpret_cast<uint8_t*>(info.author), kMaxAuthor) ||
      !readAt(idx, kHeaderBytes + kMaxTitle + kMaxAuthor, reinterpret_cast<uint8_t*>(info.language), kMaxLanguage))
    return Status::Corrupt;
  info.title[kMaxTitle - 1] = info.author[kMaxAuthor - 1] = info.language[kMaxLanguage - 1] = '\0';
  info.spineCount = spine;
  info.tocCount = toc;
  info.tocSource = static_cast<TocSource>(h[5]);
  info.coverType = static_cast<CoverType>(h[10]);
  info.totalUncompressed = get32(h + 12);
  info.cover = getEntry(h + 16);
  spineCount_ = spine;
  tocCount_ = toc;
  return Status::Ok;
}

Status BookIndex::spineItem(uint16_t i, SpineItem& out) {
  if (!f_ || i >= spineCount_) return Status::NotFound;
  uint8_t rec[kSpineRecord];
  if (!readAt(*f_, kSpineStart + i * kSpineRecord, rec, sizeof(rec))) return Status::IoError;
  out.entry = getEntry(rec);
  out.present = (out.entry.flags & kPresent) != 0;
  out.entry.flags = static_cast<uint16_t>(out.entry.flags & ~kPresent);
  out.hrefHash = get32(rec + 20);
  return Status::Ok;
}

Status BookIndex::forEachToc(bool (*visit)(const TocEntry&, void*), void* ctx) {
  if (!f_) return Status::NotFound;
  uint32_t pos = kSpineStart + spineCount_ * kSpineRecord;
  for (uint16_t k = 0; k < tocCount_; ++k) {
    uint8_t h[kTocRecHead];
    if (!readAt(*f_, pos, h, sizeof(h))) return Status::Corrupt;
    TocEntry t;
    t.spineIndex = get16(h);
    t.level = h[2];
    const uint8_t n = h[3];
    t.fragment = get32(h + 4);
    if (n >= kMaxTocTitle || t.spineIndex >= spineCount_) return Status::Corrupt;
    if (!readAt(*f_, pos + kTocRecHead, reinterpret_cast<uint8_t*>(t.title), n)) return Status::Corrupt;
    t.title[n] = '\0';
    pos += kTocRecHead + n;
    if (!visit(t, ctx)) break;
  }
  return Status::Ok;
}

// --------------------------------------------------------------------------------------------------------
ChapterResult convertChapter(store::File& epub, const SpineItem& item, store::File& flowOut, Workspace& ws,
                             const inflate::Window& win, const zip::Limits& lim, bool images) {
  const zip::Entry& e = item.entry;
  if (!item.present) return {Status::NotFound, ChapterIssue::Missing, 0, 0};
  if (e.encrypted()) return {Status::Unsupported, ChapterIssue::Encrypted, 0, 0};
  if (e.method != 0 && e.method != 8) return {Status::Unsupported, ChapterIssue::UnsupportedMethod, 0, 0};
  if (e.uncompressedSize > lim.maxOutput) return {Status::Unsupported, ChapterIssue::TooLarge, 0, 0};
  ws.converter.setAnchors(ws.anchors.want, ws.anchors.off, ws.anchors.n);
  if (images) ws.converter.setImages(ws.images.refs, kMaxImages, ws.images.dir, ws.images.path);
  else ws.converter.setImages(nullptr, 0, nullptr, nullptr);
  if (!ws.converter.begin(flowOut, ws.xml, e.crc32)) return {Status::IoError, ChapterIssue::Io, 0, 0};
  const zip::ExtractResult r = zip::extract(epub, e, ws.inflater, win, ws.converter, lim);
  uint16_t extra = 0;
  switch (r.status) {
    case zip::ExtractStatus::Ok: break;
    case zip::ExtractStatus::CrcMismatch: extra = kFlagCrcMismatch; break;
    case zip::ExtractStatus::Truncated: extra = kFlagTruncated; break;
    case zip::ExtractStatus::Corrupt:
      if (r.produced == 0) return {Status::Corrupt, ChapterIssue::Corrupt, 0, 0};
      extra = kFlagSourceCorrupt;
      break;
    case zip::ExtractStatus::IoError:
    case zip::ExtractStatus::Stopped: return {Status::IoError, ChapterIssue::Io, 0, 0};
    case zip::ExtractStatus::TooLarge: return {Status::Unsupported, ChapterIssue::TooLarge, 0, 0};
    case zip::ExtractStatus::Unsupported: return {Status::Unsupported, ChapterIssue::UnsupportedMethod, 0, 0};
    case zip::ExtractStatus::Encrypted: return {Status::Unsupported, ChapterIssue::Encrypted, 0, 0};
  }
  if (ws.converter.finish(extra) != Status::Ok) return {Status::IoError, ChapterIssue::Io, 0, 0};
  return {Status::Ok, ChapterIssue::None, ws.converter.flags(),
          static_cast<uint32_t>(kFlowHeaderSize + ws.converter.bodySize())};
}

Status extractCover(store::File& epub, const BookInfo& info, Workspace& ws, const inflate::Window& win,
                    inflate::Sink& out) {
  if (info.coverType == CoverType::None) return Status::NotFound;
  zip::Limits lim;
  lim.maxOutput = kCoverLimit;
  const zip::ExtractResult r = zip::extract(epub, info.cover, ws.inflater, win, out, lim);
  switch (r.status) {
    case zip::ExtractStatus::Ok: return Status::Ok;
    case zip::ExtractStatus::IoError: return Status::IoError;
    case zip::ExtractStatus::TooLarge:
    case zip::ExtractStatus::Unsupported:
    case zip::ExtractStatus::Encrypted: return Status::Unsupported;
    default: return Status::Corrupt;
  }
}
}  // namespace cyd::epub
