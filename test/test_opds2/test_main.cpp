// Testes do OPDS 2.0 (JSON) em lib/opds (issue #45): tokenizador JSON incremental e o Opds2Parser, que
// preenche a mesma opds::Page do FeedParser. Fixtures em test/fixtures/opds2 (ver o README de lá).
#include <unity.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#include "net/Http.h"
#include "opds/Feed.h"
#include "opds/FeedParser.h"
#include "opds/JsonScanner.h"
#include "opds/Opds2Parser.h"

using namespace cyd;
using namespace cyd::opds;
using detail::JsonScanner;
using detail::JsonValue;

// Conta as alocações do programa: o parser não pode alocar nada enquanto lê.
static size_t g_news = 0;
void* operator new(size_t n) {
  ++g_news;
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

namespace {

const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

bool tryRead(const std::string& path, std::string& out) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  out.clear();
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return true;
}

std::string fixture(const char* rel) {
  std::string out;
  if (tryRead(std::string("test/fixtures/opds2/") + rel, out)) return out;
  std::string here = __FILE__;
  size_t cut = here.find_last_of("/\\");
  if (cut != std::string::npos && tryRead(here.substr(0, cut) + "/../fixtures/opds2/" + rel, out)) return out;
  TEST_FAIL_MESSAGE(rel);
  return out;
}

Page page;  // ~7 KB: estática, como no firmware
FeedParser atom(page);
Opds2Parser parser(atom);

// Alimenta em pedaços de `step`; devolve o resultado de finish() (ou o primeiro erro de feed).
Status parse(const std::string& doc, size_t step) {
  parser.reset();
  for (size_t i = 0; i < doc.size(); i += step) {
    const Status st = parser.feed(u8(doc) + i, doc.size() - i < step ? doc.size() - i : step);
    if (st == Status::End) break;
    if (st != Status::Ok) return st;
  }
  return parser.finish();
}

std::string s(Text t) { return std::string(page.str(t), t.len); }

bool isValidUtf8(const char* p, size_t n) {
  size_t i = 0;
  while (i < n) {
    const auto c = static_cast<unsigned char>(p[i]);
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!len || i + len > n) return false;
    for (size_t k = 1; k < len; ++k)
      if ((static_cast<unsigned char>(p[i + k]) & 0xC0) != 0x80) return false;
    i += len;
  }
  return true;
}

// Todos os textos da página são UTF-8 válido, NUL-terminados e cabem nos tetos de Feed.h.
void checkPageSane(const Page& pg) {
  TEST_ASSERT_TRUE(pg.count <= kMaxEntries);
  TEST_ASSERT_TRUE(pg.arenaUsed() <= kArenaBytes);
  auto chk = [&](Text t, size_t max) {
    TEST_ASSERT_TRUE(t.off + t.len < kArenaBytes);
    TEST_ASSERT_TRUE(t.len < max);
    TEST_ASSERT_EQUAL_UINT(t.len, std::strlen(pg.str(t)));
    TEST_ASSERT_TRUE(isValidUtf8(pg.str(t), t.len));
  };
  chk(pg.title, kMaxFeedTitle);
  chk(pg.nextHref, kMaxHref);
  chk(pg.searchHref, kMaxHref);
  for (uint8_t i = 0; i < pg.count; ++i) {
    const Entry& e = pg.entries[i];
    chk(e.title, kMaxTitle);
    chk(e.author, kMaxAuthor);
    chk(e.summary, kMaxSummary);
    chk(e.language, kMaxLanguage);
    chk(e.navHref, kMaxHref);
    chk(e.acq.href, kMaxHref);
  }
}

// A página inteira em texto (para comparar resultados entre cortes diferentes da entrada).
std::string dump(const Page& pg) {
  std::string out = "T=" + std::string(pg.str(pg.title)) + "|N=" + pg.str(pg.nextHref) + "|S=" + pg.str(pg.searchHref) +
                    "|k=" + std::to_string(static_cast<int>(pg.searchKind)) + "|c=" + std::to_string(pg.count) +
                    "|d=" + std::to_string(pg.dropped) + "|nd=" + std::to_string(pg.noDownload) +
                    "|full=" + std::to_string(pg.arenaFull) + "|used=" + std::to_string(pg.arenaUsed()) + "\n";
  for (uint8_t i = 0; i < pg.count; ++i) {
    const Entry& e = pg.entries[i];
    out += std::string(pg.str(e.title)) + "|" + pg.str(e.author) + "|" + pg.str(e.summary) + "|" + pg.str(e.language) +
           "|" + pg.str(e.navHref) + "|" + pg.str(e.acq.href) + "|" + std::to_string(e.acq.rank) + "|" +
           std::to_string(static_cast<int>(e.acq.format)) + "|" + std::to_string(static_cast<int>(e.acq.variant)) + "|" +
           std::to_string(e.acq.length) + "\n";
  }
  return out;
}

// Transcreve os eventos numa linha: {k: [ "texto" #12 lit } ]. Pedaços de dado consecutivos são juntados,
// então a transcrição não depende de onde a entrada foi cortada.
class Recorder : public detail::JsonHandler {
 public:
  std::string out;
  void begin(const char* key, JsonValue v) override {
    if (key) out += std::string(key) + ":";
    static const char* const kOpen[] = {"{", "[", "\"", "#", "lit"};
    out += kOpen[static_cast<int>(v)];
    open_[depth_++] = v;
  }
  void data(const char* d, size_t n) override { out.append(d, n); }
  void end() override {
    static const char* const kClose[] = {"}", "]", "\"", "", ""};
    out += kClose[static_cast<int>(open_[--depth_])];
    out += ' ';
  }

 private:
  JsonValue open_[64] = {};
  int depth_ = 0;
};

// Tokeniza em pedaços de `step`; devolve o status final (End vira o de finish()).
Status scan(const std::string& doc, size_t step, std::string* events = nullptr) {
  JsonScanner js;
  Recorder r;
  Status st = Status::Ok;
  for (size_t i = 0; i < doc.size() && st == Status::Ok; i += step)
    st = js.feed(u8(doc) + i, doc.size() - i < step ? doc.size() - i : step, r);
  if (st == Status::Ok || st == Status::End) st = js.finish(r);
  if (events) *events = r.out;
  return st;
}

}  // namespace

// ------------------------------------------------------------------------------- tokenizador

void test_json_events_for_every_value_kind() {
  std::string ev;
  TEST_ASSERT_EQUAL(Status::Ok, scan(" {\"a\": [1, -2.5e+3, true, false, null, \"x\"], \"b\": {}, \"c\": []} ", 1, &ev));
  TEST_ASSERT_EQUAL_STRING("{a:[#1 #-2.5e+3 lit lit lit \"x\" ] b:{} c:[] } ", ev.c_str());
}

// Escapes e \uXXXX viram UTF-8, inclusive dentro das chaves; surrogate solto vira U+FFFD.
void test_json_escapes_and_surrogates() {
  const std::string doc =
      "[\"\\\" \\\\ \\/ \\t|\\u00e9\\u00C9|\\ud83d\\udcda|\\ud83dx|\\udcda|\\ud83d\\n|\\ud83d\\ud83d\\udcda|\\ud83d\"]";
  for (size_t step : {size_t(1), size_t(2), size_t(7), doc.size()}) {
    std::string ev;
    TEST_ASSERT_EQUAL(Status::Ok, scan(doc, step, &ev));
    TEST_ASSERT_EQUAL_STRING(
        "[\"\" \\ / \t|\xC3\xA9\xC3\x89|\xF0\x9F\x93\x9A|\xEF\xBF\xBDx|\xEF\xBF\xBD|\xEF\xBF\xBD\n|"
        "\xEF\xBF\xBD\xF0\x9F\x93\x9A|\xEF\xBF\xBD\" ] ",
        ev.c_str());
  }
  std::string ev;
  TEST_ASSERT_EQUAL(Status::Ok, scan("{\"\\u0074itle\": \"\\u00e3\"}", 1, &ev));
  TEST_ASSERT_EQUAL_STRING("{title:\"\xC3\xA3\" } ", ev.c_str());
}

// Chave enorme: fica nos kMaxKey primeiros bytes, sem cortar um caractere ao meio.
void test_json_long_key_is_cut_on_utf8_boundary() {
  std::string key = "a";
  for (int i = 0; i < 40; ++i) key += "\xC3\xA9";  // 'é': a fronteira cai no meio de um
  std::string ev;
  TEST_ASSERT_EQUAL(Status::Ok, scan("{\"" + key + "\": 1}", 3, &ev));
  TEST_ASSERT_EQUAL_STRING(("{" + key.substr(0, 31) + ":#1 } ").c_str(), ev.c_str());
  TEST_ASSERT_EQUAL_UINT(32, JsonScanner::kMaxKey);
}

void test_json_malformed_documents_are_corrupt() {
  for (const char* bad : {"{\"a\":1,}", "[1,]", "{\"a\" 1}", "{a:1}", "[01]", "[1.]", "[-]", "[1e]", "[.5]", "[tru]",
                          "[nul1]", "[\"\\x\"]", "[\"\\u12G4\"]", "[\"a\nb\"]", "{\"a\":1]", "[1}", "[1 2]", "{\"a\":}",
                          "}", "x", "[\"a\" \"b\"]", "{,}"}) {
    for (size_t step : {size_t(1), size_t(100)}) TEST_ASSERT_EQUAL_MESSAGE(Status::Corrupt, scan(bad, step), bad);
  }
}

void test_json_status_at_the_edges() {
  TEST_ASSERT_EQUAL(Status::Empty, scan("", 1));
  TEST_ASSERT_EQUAL(Status::Empty, scan(" \r\n\t ", 2));
  TEST_ASSERT_EQUAL(Status::Truncated, scan("{\"a\": [1, 2", 1));
  TEST_ASSERT_EQUAL(Status::Truncated, scan("{\"a\": \"meio", 4));
  TEST_ASSERT_EQUAL(Status::Truncated, scan("[\"\\u00", 1));
  std::string ev;
  TEST_ASSERT_EQUAL(Status::Ok, scan("\xEF\xBB\xBF {\"a\":true}", 1, &ev));  // BOM UTF-8
  TEST_ASSERT_EQUAL_STRING("{a:lit } ", ev.c_str());
  TEST_ASSERT_EQUAL(Status::Ok, scan("-12.5e3", 2, &ev));  // número solto na raiz: termina no finish()
  TEST_ASSERT_EQUAL_STRING("#-12.5e3 ", ev.c_str());
  // Depois do valor raiz o resto é ignorado (como o XmlScanner depois da raiz).
  JsonScanner js;
  Recorder r;
  const std::string two = "{} lixo {";
  TEST_ASSERT_EQUAL(Status::End, js.feed(u8(two), two.size(), r));
  TEST_ASSERT_EQUAL(Status::End, js.feed(u8(two), 1, r));
  TEST_ASSERT_EQUAL(Status::Ok, js.finish(r));
}

// Pilha limitada: kMaxDepth níveis passam, um a mais é Corrupt (nunca estoura).
void test_json_depth_limit() {
  const std::string ok = std::string(JsonScanner::kMaxDepth, '[') + std::string(JsonScanner::kMaxDepth, ']');
  TEST_ASSERT_EQUAL(Status::Ok, scan(ok, 1));
  const std::string deep = std::string(JsonScanner::kMaxDepth + 1, '[') + std::string(JsonScanner::kMaxDepth + 1, ']');
  TEST_ASSERT_EQUAL(Status::Corrupt, scan(deep, 1));
  TEST_ASSERT_EQUAL(Status::Corrupt, scan(std::string(100000, '['), 4096));
}

// ------------------------------------------------------------------- exemplos da especificação

void test_spec_navigation_feed() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("spec/navigation.json"), 4096));
  TEST_ASSERT_EQUAL_STRING("Example for navigation", page.str(page.title));
  TEST_ASSERT_TRUE(page.kind() == FeedKind::Navigation);
  TEST_ASSERT_EQUAL_UINT8(2, page.count);
  TEST_ASSERT_EQUAL_STRING("New Publications", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("/new", page.str(page.entries[0].navHref));
  TEST_ASSERT_TRUE(page.entries[0].kind() == EntryKind::Navigation);
  TEST_ASSERT_EQUAL_STRING("Popular Publications", page.str(page.entries[1].title));
  TEST_ASSERT_EQUAL_STRING("/popular", page.str(page.entries[1].navHref));
  TEST_ASSERT_TRUE(page.nextHref.empty());
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::None);
  TEST_ASSERT_EQUAL_UINT16(0, page.noDownload);
}

// rel "download" (o "open-access" da OPDS 2.0 atual) com EPUB: livro.
void test_spec_publications_feed() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("spec/publications.json"), 4096));
  TEST_ASSERT_EQUAL_STRING("Example listing publications", page.str(page.title));
  TEST_ASSERT_TRUE(page.kind() == FeedKind::Acquisition);
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  const Entry& e = page.entries[0];
  TEST_ASSERT_EQUAL_STRING("Moby-Dick", page.str(e.title));
  TEST_ASSERT_EQUAL_STRING("Herman Melville", page.str(e.author));
  TEST_ASSERT_EQUAL_STRING("en", page.str(e.language));
  TEST_ASSERT_TRUE(e.kind() == EntryKind::Book);
  TEST_ASSERT_TRUE(e.acq.format == Format::Epub);
  TEST_ASSERT_EQUAL_STRING("http://example.org/file.epub", page.str(e.acq.href));
  TEST_ASSERT_TRUE(e.navHref.empty());  // self (opds-publication+json) não é navegação
  TEST_ASSERT_EQUAL_INT(0, page.bestBook());
}

// Grupos contribuem com as listas de dentro; título e links do grupo não viram entrada.
void test_spec_groups() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("spec/groups_navigation.json"), 4096));
  TEST_ASSERT_EQUAL_STRING("Example for groups", page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(4, page.count);
  TEST_ASSERT_EQUAL_STRING("New Publications", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("/audiobooks", page.str(page.entries[3].navHref));
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("spec/groups_mixed.json"), 4096));
  TEST_ASSERT_EQUAL_UINT8(3, page.count);
  TEST_ASSERT_TRUE(page.entries[1].kind() == EntryKind::Navigation);
  TEST_ASSERT_TRUE(page.entries[2].kind() == EntryKind::Book);
  TEST_ASSERT_EQUAL_STRING("Moby-Dick", page.str(page.entries[2].title));
}

// Paginação com rel em lista, busca com várias variáveis, facetas ignoradas, compra (com e sem
// indirectAcquisition) pulada e contada, autor como objeto com links, descrição com acentos.
void test_spec_pagination_search_and_acquisition() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("spec/composed.json"), 4096));
  TEST_ASSERT_EQUAL_STRING("Paginated feed", page.str(page.title));
  TEST_ASSERT_EQUAL_STRING("https://example.com/?page=3", page.str(page.nextHref));
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::Template);
  TEST_ASSERT_EQUAL_STRING("search?query={searchTerms}", page.str(page.searchHref));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_UINT16(1, page.noDownload);  // Moby-Dick só tem "buy"
  const Entry& e = page.entries[0];
  TEST_ASSERT_EQUAL_STRING("A Journey into the Center of the Earth", page.str(e.title));
  TEST_ASSERT_EQUAL_STRING("Jules Verne", page.str(e.author));  // o tradutor não é autor
  TEST_ASSERT_EQUAL_STRING("en", page.str(e.language));
  TEST_ASSERT_EQUAL_STRING("http://example.org/journey.epub", page.str(e.acq.href));
  TEST_ASSERT_EQUAL_UINT(394, e.summary.len);  // inteira (cabe em kMaxSummary)
  TEST_ASSERT_EQUAL_INT(0, s(e.summary).find("The story involves German professor"));
  TEST_ASSERT_TRUE(s(e.summary).find("Snæfellsjökull") != std::string::npos);
  // Modelo no estilo OpenSearch (fora da especificação, mas o Atom aceita): fica como veio.
  TEST_ASSERT_EQUAL(Status::Ok, parse(R"({"metadata":{"title":"S"},"links":[{"rel":"search","href":"s?q={searchTerms}",)"
                                      R"("type":"application/opds+json","templated":true}],"publications":[]})", 5));
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::Template);
  TEST_ASSERT_EQUAL_STRING("s?q={searchTerms}", page.str(page.searchHref));
}

// ------------------------------------------------- amostras reais (cortadas), baixadas em 13/12/2026

// Raiz do Internet Archive: 2 navegações; os grupos só têm PDF, áudio e amostra em HTML.
void test_internet_archive_root() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("real/ia_root.json"), 1460));
  TEST_ASSERT_EQUAL_STRING("Archive.org", page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(2, page.count);
  TEST_ASSERT_EQUAL_STRING("eBooks", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("https://archive.org/services/opds/catalog?type=navigation&nav_key=page_ebooks",
                           page.str(page.entries[0].navHref));
  TEST_ASSERT_EQUAL_STRING("Audiobooks", page.str(page.entries[1].title));
  TEST_ASSERT_EQUAL_UINT16(4, page.noDownload);
  TEST_ASSERT_EQUAL_UINT16(0, page.dropped);
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::Template);
  TEST_ASSERT_EQUAL_STRING("https://archive.org/services/opds/catalog?query={searchTerms}&type=search",
                           page.str(page.searchHref));
  TEST_ASSERT_TRUE(page.nextHref.empty());
  TEST_ASSERT_TRUE(page.arenaUsed() < 300);  // o que foi pulado não ocupa a arena
}

// Busca no IA: empréstimo (com e sem indirectAcquisition), PDF e áudio; nenhuma com EPUB/TXT direto.
void test_internet_archive_searches() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("real/ia_search_alice.json"), 1460));
  TEST_ASSERT_EQUAL_STRING("Results for query '21201'", page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(0, page.count);
  TEST_ASSERT_EQUAL_UINT16(5, page.noDownload);
  TEST_ASSERT_EQUAL_STRING("https://archive.org/services/opds/catalog?type=search&query=alice&page=2",
                           page.str(page.nextHref));
  TEST_ASSERT_EQUAL_UINT(1, page.arenaUsed() - page.title.len - page.nextHref.len - page.searchHref.len - 3);
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("real/ia_search_machado.json"), 1460));
  TEST_ASSERT_EQUAL_UINT8(0, page.count);
  TEST_ASSERT_EQUAL_UINT16(4, page.noDownload);
  TEST_ASSERT_EQUAL_STRING("https://archive.org/services/opds/catalog?type=search&query=machado+de+assis&page=2",
                           page.str(page.nextHref));
}

// Raiz do Open Library: navegação com rel próprio do OL (vale como navegação), grupos de navegação e de
// publicações sem aquisição (o EPUB fica no documento de cada publicação).
void test_open_library_root_and_publication_document() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("real/ol_root.json"), 1460));
  TEST_ASSERT_EQUAL_STRING("Open Library", page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(6, page.count);
  TEST_ASSERT_EQUAL_STRING("Crime and thrillers", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("Crime", page.str(page.entries[3].title));
  TEST_ASSERT_EQUAL_STRING("https://openlibrary.org/opds/search?sort=trending&interest=thrillers",
                           page.str(page.entries[5].navHref));
  for (uint8_t i = 0; i < page.count; ++i) TEST_ASSERT_TRUE(page.entries[i].kind() == EntryKind::Navigation);
  TEST_ASSERT_EQUAL_UINT16(2, page.noDownload);
  TEST_ASSERT_EQUAL_STRING("https://openlibrary.org/opds/?page=2", page.str(page.nextHref));
  TEST_ASSERT_EQUAL_STRING("https://openlibrary.org/opds/search?query={searchTerms}", page.str(page.searchHref));
  // O documento de uma publicação (application/opds-publication+json) não é feed.
  TEST_ASSERT_EQUAL(Status::Unsupported, parse(fixture("real/ol_publication.json"), 512));
  TEST_ASSERT_EQUAL_UINT8(0, page.count);
}

// ------------------------------------------------------------------------ casos sintéticos

void test_acquisition_rules() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("crafted/acquisition_rules.json"), 4096));
  TEST_ASSERT_EQUAL_STRING("/regras?p=2", page.str(page.nextHref));  // rel ["last", "next"]
  TEST_ASSERT_EQUAL_STRING("/busca?lang=pt&query={searchTerms}", page.str(page.searchHref));  // {&query,page}
  TEST_ASSERT_EQUAL_UINT8(7, page.count);
  // borrow (2), sample, preview, buy, subscribe, PDF, áudio, DRM (2), sem tipo, alternate, href longo,
  // sem links, indirectAcquisition como string.
  TEST_ASSERT_EQUAL_UINT16(15, page.noDownload);
  const char* const hrefs[] = {"/1.epub", "/2.txt", "/3.epub", "/4.epub.noimages", "/5.epub", "/6.epub", "/7.epub"};
  const Format fmts[] = {Format::Epub, Format::Txt, Format::Epub, Format::Epub, Format::Epub, Format::Epub, Format::Epub};
  for (uint8_t i = 0; i < 7; ++i) {
    TEST_ASSERT_EQUAL_STRING(hrefs[i], page.str(page.entries[i].acq.href));
    TEST_ASSERT_TRUE(page.entries[i].acq.format == fmts[i]);
  }
  TEST_ASSERT_EQUAL_UINT32(1234, page.entries[0].acq.length);  // "size"
  TEST_ASSERT_TRUE(page.entries[3].acq.variant == Variant::NoImages);
  TEST_ASSERT_EQUAL_UINT32(500, page.entries[3].acq.length);
  TEST_ASSERT_EQUAL_STRING("links antes do metadata", page.str(page.entries[6].title));
  TEST_ASSERT_EQUAL_INT(3, page.bestBook());
  checkPageSane(page);
}

void test_missing_fields() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("crafted/missing_fields.json"), 7));
  TEST_ASSERT_TRUE(page.title.empty());
  TEST_ASSERT_EQUAL_UINT8(7, page.count);
  TEST_ASSERT_TRUE(page.entries[0].title.empty());
  TEST_ASSERT_TRUE(page.entries[0].kind() == EntryKind::Navigation);
  for (uint8_t i = 1; i < 5; ++i) TEST_ASSERT_TRUE(page.entries[i].kind() == EntryKind::Other);  // sem href/tipo, HTML
  TEST_ASSERT_EQUAL_STRING("Sem tipo", page.str(page.entries[3].title));
  TEST_ASSERT_TRUE(page.entries[5].title.empty());
  TEST_ASSERT_EQUAL_STRING("/sem-metadata.epub", page.str(page.entries[5].acq.href));
  TEST_ASSERT_TRUE(page.entries[6].acq.format == Format::Txt);
  TEST_ASSERT_EQUAL_UINT16(4, page.noDownload);
  checkPageSane(page);
}

void test_unexpected_types_are_ignored() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("crafted/unexpected_types.json"), 5));
  TEST_ASSERT_TRUE(page.title.empty());  // "title": 42
  TEST_ASSERT_TRUE(page.nextHref.empty());
  TEST_ASSERT_EQUAL_UINT8(4, page.count);
  TEST_ASSERT_TRUE(page.entries[0].kind() == EntryKind::Other);  // título e href que não são string
  TEST_ASSERT_EQUAL_STRING("/mapa", page.str(page.entries[1].navHref));
  TEST_ASSERT_EQUAL_STRING("Chaves repetidas", page.str(page.entries[2].title));  // o 1º título fica
  TEST_ASSERT_EQUAL_STRING("/b", page.str(page.entries[2].navHref));               // o último href vale
  const Entry& b = page.entries[3];
  TEST_ASSERT_EQUAL_STRING("Lang map title", page.str(b.title));
  TEST_ASSERT_EQUAL_STRING("Lang Name, Segundo Autor", page.str(b.author));
  TEST_ASSERT_EQUAL_STRING("pt-BR", page.str(b.language));
  TEST_ASSERT_TRUE(b.summary.empty());
  TEST_ASSERT_EQUAL_STRING("/ok.epub", page.str(b.acq.href));
  TEST_ASSERT_EQUAL_UINT32(0, b.acq.length);  // "size": "123" não é número
  TEST_ASSERT_EQUAL_UINT16(1, page.noDownload);
  checkPageSane(page);
}

void test_unicode_escapes_bom_and_invalid_bytes() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("crafted/unicode.json"), 3));
  TEST_ASSERT_EQUAL_STRING("Catálogo \"Unicode\" \xF0\x9F\x93\x9A", page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(4, page.count);
  const Entry& a = page.entries[0];
  TEST_ASSERT_EQUAL_STRING("Memórias Póstumas de Brás Cubas", page.str(a.title));
  TEST_ASSERT_EQUAL_STRING("Linha 1 Linha 2 & negrito <3 \xE2\x80\x94 fim", page.str(a.summary));
  TEST_ASSERT_EQUAL_STRING("/mémoires.epub", page.str(a.acq.href));
  TEST_ASSERT_EQUAL_STRING("中文书名 📚 ação", page.str(page.entries[1].title));  // chave "title"
  TEST_ASSERT_EQUAL_STRING("Lǎo Zǐ", page.str(page.entries[1].author));
  TEST_ASSERT_EQUAL_STRING(
      "Surrogates: \xEF\xBF\xBD alto solto, \xEF\xBF\xBD baixo solto, par \xF0\x9F\x93\x9A, alto antes de escape "
      "\xEF\xBF\xBD .",
      page.str(page.entries[2].title));
  TEST_ASSERT_EQUAL_STRING("Bytes inválidos: \xEF\xBF\xBD \xEF\xBF\xBD( \xEF\xBF\xBD fim", page.str(page.entries[3].title));
  checkPageSane(page);
}

// Strings bem maiores que os tetos: cortadas com "…" em fronteira de UTF-8; hrefs grandes demais descartados.
void test_huge_strings_follow_the_atom_rules() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("crafted/huge_strings.json"), 1000));
  checkPageSane(page);
  auto ellipsis = [](Text t) { return t.len >= 3 && std::memcmp(page.str(t) + t.len - 3, "\xE2\x80\xA6", 3) == 0; };
  TEST_ASSERT_TRUE(ellipsis(page.title));
  TEST_ASSERT_TRUE(page.title.len > kMaxFeedTitle - 6);
  TEST_ASSERT_TRUE(page.nextHref.empty());  // 403 B > kMaxHref
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::None);
  TEST_ASSERT_EQUAL_UINT8(2, page.count);
  const Entry& a = page.entries[0];
  TEST_ASSERT_TRUE(ellipsis(a.title) && a.title.len > kMaxTitle - 6);
  TEST_ASSERT_TRUE(ellipsis(a.author) && a.author.len > kMaxAuthor - 6);
  TEST_ASSERT_TRUE(ellipsis(a.summary) && a.summary.len > kMaxSummary - 6);
  TEST_ASSERT_EQUAL_INT(0, s(a.summary).find("Resumo com HTML & acentos ção."));
  TEST_ASSERT_EQUAL_UINT(306, a.acq.href.len);
  TEST_ASSERT_EQUAL_STRING("Depois dos gigantes", page.str(page.entries[1].title));
  TEST_ASSERT_EQUAL_UINT16(1, page.noDownload);  // o href de 2 KB não serve
}

void test_nesting_truncation_and_errors_keep_complete_entries() {
  TEST_ASSERT_EQUAL(Status::Ok, parse(fixture("crafted/deep_nesting.json"), 16));
  TEST_ASSERT_EQUAL_UINT8(3, page.count);
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(fixture("crafted/too_deep.json"), 16));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_STRING("Antes", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL(Status::Truncated, parse(fixture("crafted/truncated.json"), 16));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_STRING("Inteira", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_UINT(27, page.arenaUsed());  // a 2ª, pela metade, foi desfeita
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(fixture("crafted/malformed.json"), 16));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_UINT16(1, page.noDownload);
  // Raiz que não é feed.
  for (const char* doc : {"[]", "\"texto\"", "42", "{}", "{\"metadata\":{\"title\":\"sem listas\"}}"})
    TEST_ASSERT_EQUAL_MESSAGE(Status::Unsupported, parse(doc, 1), doc);
  TEST_ASSERT_EQUAL(Status::Empty, parse(" \n", 1));
  TEST_ASSERT_EQUAL(Status::Corrupt, parse("<feed/>", 1));
}

// ------------------------------------------------------------------------ prova exaustiva

// Partições da entrada: pedaços de 1, 2, 3, ... N bytes (N = tamanho do documento) e 64 partições
// aleatórias (semente fixa) com pedaços de tamanhos variados. Página, status e eventos do tokenizador
// precisam sair idênticos aos da leitura de uma vez só.
void checkEverySplit(const char* name, Status expected) {
  const std::string doc = fixture(name);
  TEST_ASSERT_EQUAL_MESSAGE(expected, parse(doc, doc.size() ? doc.size() : 1), name);
  checkPageSane(page);
  const std::string ref = dump(page);
  std::string refEvents;
  const Status refScan = scan(doc, doc.size() ? doc.size() : 1, &refEvents);
  auto same = [&](Status st, const char* how, size_t k) {
    if (st == expected && dump(page) == ref) return;
    char msg[160];
    std::snprintf(msg, sizeof msg, "%s: resultado diferente (%s %u)", name, how, unsigned(k));
    TEST_FAIL_MESSAGE(msg);
  };
  for (size_t step = 1; step <= doc.size(); ++step) {
    same(parse(doc, step), "passo", step);
    std::string ev;
    if (scan(doc, step, &ev) != refScan || ev != refEvents) same(Status::Unsupported, "eventos, passo", step);
  }
  uint32_t seed = 45;  // issue #45
  auto rnd = [&]() { return (seed = seed * 1664525u + 1013904223u) >> 8; };
  for (int round = 0; round < 64; ++round) {
    parser.reset();
    Status st = Status::Ok;
    for (size_t i = 0; i < doc.size() && st == Status::Ok;) {
      const size_t max = (rnd() % 4 == 0) ? doc.size() : 97;
      const size_t k = 1 + rnd() % max;
      const size_t n = doc.size() - i < k ? doc.size() - i : k;
      st = parser.feed(u8(doc) + i, n);
      i += n;
    }
    if (st == Status::Ok || st == Status::End) st = parser.finish();
    same(st, "aleatorio", static_cast<size_t>(round));
  }
}

void test_every_fixture_gives_the_same_result_for_any_split() {
  const struct {
    const char* name;
    Status st;
  } all[] = {
      {"spec/navigation.json", Status::Ok},           {"spec/publications.json", Status::Ok},
      {"spec/groups_navigation.json", Status::Ok},    {"spec/groups_mixed.json", Status::Ok},
      {"spec/composed.json", Status::Ok},             {"real/ia_root.json", Status::Ok},
      {"real/ia_search_alice.json", Status::Ok},      {"real/ia_search_machado.json", Status::Ok},
      {"real/ol_root.json", Status::Ok},              {"real/ol_publication.json", Status::Unsupported},
      {"crafted/acquisition_rules.json", Status::Ok}, {"crafted/missing_fields.json", Status::Ok},
      {"crafted/unexpected_types.json", Status::Ok},  {"crafted/unicode.json", Status::Ok},
      {"crafted/huge_strings.json", Status::Ok},      {"crafted/deep_nesting.json", Status::Ok},
      {"crafted/too_deep.json", Status::Corrupt},     {"crafted/truncated.json", Status::Truncated},
      {"crafted/malformed.json", Status::Corrupt},
  };
  for (const auto& f : all) checkEverySplit(f.name, f.st);
}

// ------------------------------------------------------------------------------- memória

// Feed de `pubs` publicações gerado aos pedaços num buffer da pilha: o documento inteiro nunca existe.
Status feedGenerated(uint32_t pubs, const char* type) {
  parser.reset();
  char buf[256];
  auto put = [&](const char* d, size_t n) { return parser.feed(reinterpret_cast<const uint8_t*>(d), n); };
  const char head[] = "{\"metadata\":{\"title\":\"Gerado\"},\"publications\":[";
  Status st = put(head, sizeof head - 1);
  for (uint32_t i = 0; i < pubs && st == Status::Ok; ++i) {
    const int n = std::snprintf(buf, sizeof buf,
                                "%s{\"metadata\":{\"title\":\"Livro %lu\",\"author\":[\"A\",{\"name\":\"B\"}]},\"links\":"
                                "[{\"rel\":\"download\",\"href\":\"/l/%lu\",\"type\":\"%s\"}]}",
                                i ? "," : "", static_cast<unsigned long>(i), static_cast<unsigned long>(i), type);
    st = put(buf, static_cast<size_t>(n));
  }
  if (st == Status::Ok) st = put("]}", 2);
  return st == Status::End ? parser.finish() : st;
}

void test_memory_is_fixed_and_nothing_grows_with_the_input() {
  char msg[200];
  std::snprintf(msg, sizeof msg, "sizeof: JsonScanner=%u Opds2Parser=%u FeedParser=%u Page=%u (nativo, 64 bits)",
                unsigned(sizeof(JsonScanner)), unsigned(sizeof(Opds2Parser)), unsigned(sizeof(FeedParser)),
                unsigned(sizeof(Page)));
  TEST_MESSAGE(msg);
  TEST_ASSERT_TRUE(sizeof(JsonScanner) <= 56);
  TEST_ASSERT_TRUE(sizeof(Opds2Parser) <= 700);

  const std::string a = "{\"metadata\":{\"title\":\"", b = "\",\"x\":\"", c = "\"},\"navigation\":[]}";
  static char chunk[4096];
  std::memset(chunk, 'x', sizeof chunk);
  const size_t before = g_news;  // daqui em diante, só o parser trabalha
  // 100.000 publicações (~13 MB) sem download: nenhuma alocação, nada na arena, contador saturado.
  TEST_ASSERT_EQUAL(Status::Ok, feedGenerated(100000, "application/pdf"));
  TEST_ASSERT_EQUAL_UINT8(0, page.count);
  TEST_ASSERT_EQUAL_UINT16(0xFFFF, page.noDownload);
  TEST_ASSERT_EQUAL_UINT(8, page.arenaUsed());  // só "Gerado"
  // 100.000 com EPUB: 32 na página, o resto contado (saturado) e a arena dentro do teto.
  TEST_ASSERT_EQUAL(Status::Ok, feedGenerated(100000, "application/epub+zip"));
  TEST_ASSERT_EQUAL_UINT8(kMaxEntries, page.count);
  TEST_ASSERT_EQUAL_UINT16(0xFFFF, page.dropped);
  TEST_ASSERT_EQUAL_STRING("Livro 31", page.str(page.entries[31].title));
  TEST_ASSERT_EQUAL_STRING("A, B", page.str(page.entries[31].author));
  checkPageSane(page);
  // Uma string de 8 MB num campo que interessa e outra num que não interessa.
  parser.reset();
  TEST_ASSERT_EQUAL(Status::Ok, parser.feed(u8(a), a.size()));
  for (int i = 0; i < 2048; ++i) TEST_ASSERT_EQUAL(Status::Ok, parser.feed(reinterpret_cast<uint8_t*>(chunk), sizeof chunk));
  TEST_ASSERT_EQUAL(Status::Ok, parser.feed(u8(b), b.size()));
  for (int i = 0; i < 2048; ++i) TEST_ASSERT_EQUAL(Status::Ok, parser.feed(reinterpret_cast<uint8_t*>(chunk), sizeof chunk));
  TEST_ASSERT_EQUAL(Status::End, parser.feed(u8(c), c.size()));
  TEST_ASSERT_EQUAL(Status::Ok, parser.finish());
  TEST_ASSERT_EQUAL_UINT(kMaxFeedTitle - 1, page.title.len);
  TEST_ASSERT_EQUAL_UINT(before, g_news);  // nenhuma alocação em tudo isso
}

// -------------------------------------------------------------------- escolha do parser

void test_detect_feed_format() {
  auto d = [](const char* ct, const char* body) {
    return detectFeedFormat(ct, reinterpret_cast<const uint8_t*>(body), std::strlen(body));
  };
  TEST_ASSERT_TRUE(d("application/opds+json", "") == FeedFormat::Opds2);
  TEST_ASSERT_TRUE(d("application/json", "<feed") == FeedFormat::Opds2);  // o Content-Type JSON decide
  TEST_ASSERT_TRUE(d("application/atom+xml", " \r\n\t<feed") == FeedFormat::Atom);
  TEST_ASSERT_TRUE(d("", "\n  {\"metadata\"") == FeedFormat::Opds2);
  TEST_ASSERT_TRUE(d("text/plain", "{") == FeedFormat::Opds2);
  TEST_ASSERT_TRUE(d("application/atom+xml", "\xEF\xBB\xBF<?xml") == FeedFormat::Atom);
  TEST_ASSERT_TRUE(d("", " \n ") == FeedFormat::Unknown);
  TEST_ASSERT_TRUE(d("", "") == FeedFormat::Unknown);
}

Status fetchRaw(const std::string& raw, FeedSink& sink, size_t step) {
  net::HttpResponseParser http;
  Status st = Status::Ok;
  for (size_t i = 0; i < raw.size() && st == Status::Ok; i += step)
    st = http.feed(u8(raw) + i, raw.size() - i < step ? raw.size() - i : step, sink);
  if (st == Status::Ok) st = http.finish(sink);
  return st;
}

// O FeedSink troca de parser sozinho: pelo Content-Type ou pelo primeiro caractere do corpo.
void test_feed_sink_switches_parser_by_format() {
  const std::string ia = fixture("real/ia_root.json");
  const std::string withType = "HTTP/1.1 200 OK\r\nContent-Type: application/opds+json\r\nContent-Length: " +
                               std::to_string(ia.size()) + "\r\n\r\n" + ia;
  const std::string sniffed = "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n \r\n" + ia;
  const std::string bom = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n\r\n\n\xEF\xBB\xBF" + ia;
  for (const std::string* raw : {&withType, &sniffed, &bom})
    for (size_t step : {size_t(1), size_t(100), raw->size()}) {
      FeedSink sink(atom, &parser);
      TEST_ASSERT_EQUAL(Status::End, fetchRaw(*raw, sink, step));
      TEST_ASSERT_EQUAL(Status::Ok, sink.finish());
      TEST_ASSERT_EQUAL_STRING("Archive.org", page.str(page.title));
      TEST_ASSERT_EQUAL_UINT8(2, page.count);
      TEST_ASSERT_EQUAL_UINT16(4, page.noDownload);
    }
  // O mesmo sink, de novo com Atom: volta ao FeedParser.
  const std::string atomRaw = "HTTP/1.1 200 OK\r\nContent-Type: application/atom+xml\r\n\r\n<feed><title>Atom</title></feed>";
  FeedSink sink(atom, &parser);
  TEST_ASSERT_EQUAL(Status::End, fetchRaw(atomRaw, sink, 3));
  TEST_ASSERT_EQUAL(Status::Ok, sink.finish());
  TEST_ASSERT_EQUAL_STRING("Atom", page.str(page.title));
  // JSON truncado pela conexão: as entradas completas ficam, o erro é Incomplete.
  const std::string cut = "HTTP/1.1 200 OK\r\nContent-Type: application/opds+json\r\n\r\n" + fixture("crafted/truncated.json");
  FeedSink s2(atom, &parser);
  TEST_ASSERT_EQUAL(Status::End, fetchRaw(cut, s2, 50));
  TEST_ASSERT_EQUAL(Status::Truncated, s2.finish());
  TEST_ASSERT_TRUE(s2.error() == net::NetError::Incomplete);
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  // Sem o Opds2Parser (como antes): JSON é conteúdo inesperado, pelo tipo ou pelo corpo.
  for (const std::string* raw : {&withType, &sniffed}) {
    FeedSink s3(atom);
    TEST_ASSERT_EQUAL(Status::Unsupported, fetchRaw(*raw, s3, 64));
    TEST_ASSERT_TRUE(s3.error() == net::NetError::UnexpectedContent);
  }
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_json_events_for_every_value_kind);
  RUN_TEST(test_json_escapes_and_surrogates);
  RUN_TEST(test_json_long_key_is_cut_on_utf8_boundary);
  RUN_TEST(test_json_malformed_documents_are_corrupt);
  RUN_TEST(test_json_status_at_the_edges);
  RUN_TEST(test_json_depth_limit);
  RUN_TEST(test_spec_navigation_feed);
  RUN_TEST(test_spec_publications_feed);
  RUN_TEST(test_spec_groups);
  RUN_TEST(test_spec_pagination_search_and_acquisition);
  RUN_TEST(test_internet_archive_root);
  RUN_TEST(test_internet_archive_searches);
  RUN_TEST(test_open_library_root_and_publication_document);
  RUN_TEST(test_acquisition_rules);
  RUN_TEST(test_missing_fields);
  RUN_TEST(test_unexpected_types_are_ignored);
  RUN_TEST(test_unicode_escapes_bom_and_invalid_bytes);
  RUN_TEST(test_huge_strings_follow_the_atom_rules);
  RUN_TEST(test_nesting_truncation_and_errors_keep_complete_entries);
  RUN_TEST(test_every_fixture_gives_the_same_result_for_any_split);
  RUN_TEST(test_memory_is_fixed_and_nothing_grows_with_the_input);
  RUN_TEST(test_detect_feed_format);
  RUN_TEST(test_feed_sink_switches_parser_by_format);
  return UNITY_END();
}
