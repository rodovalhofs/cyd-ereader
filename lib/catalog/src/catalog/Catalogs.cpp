#include "catalog/Catalogs.h"

#include <cstring>

#include "net/Http.h"
#include "net/Url.h"
#include "store/AtomicWrite.h"

namespace cyd::catalog {
namespace {

bool isWs(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

void trim(const char*& s, size_t& n) {
  while (n && isWs(*s)) { ++s; --n; }
  while (n && isWs(s[n - 1])) --n;
}

// Corta em até max bytes sem partir um caractere UTF-8.
size_t utf8Prefix(const char* s, size_t n, size_t max) {
  if (n <= max) return n;
  size_t k = max;
  while (k > 0 && (static_cast<uint8_t>(s[k]) & 0xC0) == 0x80) --k;
  return k;
}

// Arquivos padrão antigos: se o cartão ainda tiver um deles intacto, é trocado pelo atual.
// Até a 1.0.0-rc.1:
const char kPrevDefaultText[] =
    "# Catálogos OPDS do cyd-ereader (docs/opds.md).\n"
    "# Uma linha por catálogo:  Nome | URL do feed | modelo de busca (opcional, com {searchTerms})\n"
    "# Linhas começando com # são comentários. Apague este arquivo para voltar aos padrões.\n"
    "Gutenberg — português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | "
    "https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}\n"
    "Gutenberg — tudo | https://www.gutenberg.org/ebooks.opds/ | "
    "https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}\n"
    "# Exemplo de calibre no PC da rede local (troque o IP e tire o #):\n"
    "# Calibre | http://192.168.0.10:8080/opds\n";

#define CYD_CATALOGS_HEAD                                                                         \
  "# Catálogos OPDS do cyd-ereader (docs/opds.md).\n"                                             \
  "# Uma linha por catálogo:  Nome | URL do feed | modelo de busca (opcional, com {searchTerms})\n" \
  "# Linhas começando com # são comentários. Apague este arquivo para voltar aos padrões.\n"      \
  "Gutenberg português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | "              \
  "https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}\n"                    \
  "Gutenberg completo | https://www.gutenberg.org/ebooks.opds/ | "                                \
  "https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}\n"                           \
  "Livros em espanhol | https://www.textos.info/catalogo.atom | "                                 \
  "https://www.textos.info/busqueda.atom?query={searchTerms}\n"                                   \
  "Livros em francês | https://www.ebooksgratuits.com/opds/ | "                                   \
  "https://www.ebooksgratuits.com/opds/feed.php?mode=search&query={searchTerms}\n"
#define CYD_CATALOGS_TAIL                                                 \
  "# Exemplo de calibre no PC da rede local (troque o IP e tire o #):\n" \
  "# Calibre | http://192.168.0.10:8080/opds\n"

// 1.0.0 (sem o Ebooks-BNR):
const char kV100DefaultText[] = CYD_CATALOGS_HEAD CYD_CATALOGS_TAIL;

const char kDefaultText[] = CYD_CATALOGS_HEAD
    "Ebooks-BNR | https://www.ebooks-bnr.com/opds/index.php | "
    "https://www.ebooks-bnr.com/opds/index.php?page=9&query={searchTerms}\n" CYD_CATALOGS_TAIL;

// Uma linha (sem o \n). Linhas sem "|" são ignoradas em silêncio; com "|" e inválidas contam em skipped.
void parseLine(const char* line, size_t n, CatalogList& out) {
  if (n >= 3 && std::memcmp(line, "\xEF\xBB\xBF", 3) == 0) {  // BOM UTF-8 (só aparece na 1ª linha)
    line += 3;
    n -= 3;
  }
  trim(line, n);
  if (!n || line[0] == '#' || line[0] == ';') return;
  const char* bar = static_cast<const char*>(std::memchr(line, '|', n));
  if (!bar) return;  // texto solto ou "chave=valor" (reservado)
  const char* name = line;
  size_t nameLen = static_cast<size_t>(bar - line);
  const char* url = bar + 1;
  size_t rest = n - nameLen - 1;
  const char* bar2 = static_cast<const char*>(std::memchr(url, '|', rest));
  size_t urlLen = bar2 ? static_cast<size_t>(bar2 - url) : rest;
  const char* search = bar2 ? bar2 + 1 : "";
  size_t searchLen = bar2 ? rest - urlLen - 1 : 0;
  trim(name, nameLen);
  trim(url, urlLen);
  trim(search, searchLen);
  if (!out.add(name, nameLen, url, urlLen, search, searchLen)) out.markSkipped();
}

}  // namespace

void CatalogList::clear() {
  count_ = 0;
  skipped_ = 0;
  defaults_ = false;
  arena_[0] = '\0';
  used_ = 1;
}

const char* CatalogList::put(const char* s, size_t n) {
  if (used_ + n + 1 > kArenaBytes) return nullptr;
  char* dst = arena_ + used_;
  std::memcpy(dst, s, n);
  dst[n] = '\0';
  used_ = static_cast<uint16_t>(used_ + n + 1);
  return dst;
}

bool CatalogList::add(const char* name, size_t nameLen, const char* url, size_t urlLen, const char* search,
                      size_t searchLen) {
  if (count_ >= kMaxCatalogs || nameLen == 0 || urlLen == 0 || urlLen >= net::kMaxUrl) return false;
  char buf[net::kMaxUrl];
  std::memcpy(buf, url, urlLen);
  buf[urlLen] = '\0';
  net::Url u;
  if (net::parseUrl(buf, u) != Status::Ok) return false;
  // Normaliza (sem fragmento; espaços e acentos em %HH): a URL guardada vai direto na requisição.
  char norm[net::kMaxUrl];
  if (net::resolveUrl(buf, "", norm, sizeof norm) != Status::Ok) return false;
  url = norm;
  urlLen = std::strlen(norm);
  // Modelo de busca: precisa de {searchTerms}; senão é ignorado (o catálogo fica).
  bool hasSearch = false;
  if (searchLen && searchLen < net::kMaxUrl)
    for (size_t i = 0; i + 13 <= searchLen && !hasSearch; ++i) hasSearch = std::memcmp(search + i, "{searchTerms}", 13) == 0;
  if (!hasSearch) searchLen = 0;
  nameLen = utf8Prefix(name, nameLen, kMaxName - 1);

  const uint16_t mark = used_;
  const char* n = put(name, nameLen);
  const char* l = n ? put(url, urlLen) : nullptr;
  const char* s = l ? (searchLen ? put(search, searchLen) : arena_) : nullptr;
  if (!s) {
    used_ = mark;
    return false;
  }
  items_[count_++] = Item{static_cast<uint16_t>(n - arena_), static_cast<uint16_t>(l - arena_),
                          static_cast<uint16_t>(s - arena_)};
  return true;
}

Catalog CatalogList::at(uint8_t i) const {
  if (i >= count_) return Catalog{"", "", ""};
  return Catalog{arena_ + items_[i].name, arena_ + items_[i].url, arena_ + items_[i].search};
}

void CatalogList::loadDefaults() {
  clear();
  parseCatalogs(kDefaultText, sizeof kDefaultText - 1, *this);
  defaults_ = true;
}

void parseCatalogs(const char* text, size_t len, CatalogList& out) {
  size_t start = 0;
  for (size_t i = 0; i <= len; ++i) {
    if (i < len && text[i] != '\n') continue;
    const size_t n = i - start;
    if (n >= kMaxLine) out.markSkipped();
    else parseLine(text + start, n, out);
    start = i + 1;
  }
}

Status loadCatalogs(store::FileSystem& fs, CatalogList& out) {
  out.clear();
  auto f = fs.open(kCatalogsPath, store::OpenMode::Read);
  if (!f) {
    out.loadDefaults();
    return Status::NotFound;
  }
  char line[kMaxLine];
  size_t len = 0;
  bool tooLong = false;
  uint8_t buf[256];
  for (;;) {
    const int32_t r = f->read(buf, sizeof buf);
    if (r < 0) {
      out.loadDefaults();
      return Status::IoError;
    }
    for (int32_t i = 0; i <= r; ++i) {
      const bool eof = r == 0 && i == 0;
      if (i == r && !eof) break;
      if (eof || buf[i] == '\n') {
        if (tooLong) out.markSkipped();
        else parseLine(line, len, out);
        len = 0;
        tooLong = false;
        continue;
      }
      if (len < sizeof line) line[len++] = static_cast<char>(buf[i]);
      else tooLong = true;
    }
    if (r == 0) break;
  }
  if (out.count() == 0) {
    const uint16_t skipped = out.skipped();
    out.loadDefaults();
    for (uint16_t i = 0; i < skipped; ++i) out.markSkipped();
    return Status::Empty;
  }
  return Status::Ok;
}

const char* defaultCatalogsText() { return kDefaultText; }

// true se o arquivo do cartão é um padrão antigo sem nenhuma edição.
static bool isPrevDefault(store::FileSystem& fs) {
  auto f = fs.open(kCatalogsPath, store::OpenMode::Read);
  if (!f) return false;
  static_assert(sizeof kPrevDefaultText <= sizeof kV100DefaultText, "o buffer mede o maior padrão antigo");
  static_assert(sizeof kV100DefaultText <= kMaxLine * 2, "buffer na pilha");
  char buf[sizeof kV100DefaultText + 1];
  size_t got = 0;
  for (int32_t r; got < sizeof buf && (r = f->read(reinterpret_cast<uint8_t*>(buf) + got, sizeof buf - got)) > 0;)
    got += static_cast<size_t>(r);
  struct Old {
    const char* text;
    size_t len;
  };
  static constexpr Old kOld[] = {{kPrevDefaultText, sizeof kPrevDefaultText - 1},
                                 {kV100DefaultText, sizeof kV100DefaultText - 1}};
  for (const Old& o : kOld)
    if (got == o.len && std::memcmp(buf, o.text, got) == 0) return true;
  return false;
}

Status writeDefaultCatalogs(store::FileSystem& fs) {
  if (fs.exists(kCatalogsPath) && !isPrevDefault(fs)) return Status::End;
  if (!fs.exists("/.cyd") && !fs.mkdirs("/.cyd")) return Status::IoError;
  return store::writeAtomically(fs, kCatalogsPath, reinterpret_cast<const uint8_t*>(kDefaultText), sizeof kDefaultText - 1) ==
                 Status::Ok
             ? Status::Ok
             : Status::IoError;
}

}  // namespace cyd::catalog
