// Testes de lib/opds (Fase 3, ADR-0009 §7): parser OPDS 1.x em streaming e busca OpenSearch.
// Fixtures sintéticas com a estrutura dos feeds do Gutenberg (test/fixtures/opds/gutenberg_like, geradas por
// gen_gutenberg_like.py; nada copiado do site) e feeds montados à mão ou gerados aqui (hostis: truncados, atributos enormes, aninhamento fundo, UTF-8 inválido, milhares de
// entradas).
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "net/Http.h"
#include "opds/Feed.h"
#include "opds/FeedParser.h"
#include "opds/OpenSearch.h"

using namespace cyd;
using namespace cyd::opds;

namespace {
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
  if (tryRead(std::string("test/fixtures/opds/") + rel, out)) return out;
  std::string here = __FILE__;
  size_t cut = here.find_last_of("/\\");
  if (cut != std::string::npos && tryRead(here.substr(0, cut) + "/../fixtures/opds/" + rel, out)) return out;
  TEST_FAIL_MESSAGE("fixture nao encontrada");
  return out;
}

const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

Page page;  // ~7 KB: estática, como no firmware

// Alimenta em pedaços de `step`; devolve o resultado de finish() (ou o primeiro erro de feed).
Status parse(FeedParser& p, const std::string& doc, size_t step, const char* charset = "") {
  p.reset();
  p.setCharset(charset);
  for (size_t i = 0; i < doc.size(); i += step) {
    const size_t n = doc.size() - i < step ? doc.size() - i : step;
    const Status st = p.feed(u8(doc) + i, n);
    if (st == Status::End) break;
    if (st != Status::Ok) return st;
  }
  return p.finish();
}

std::string s(Text t) { return std::string(page.str(t), t.len); }

// Representação textual da página inteira (para comparar resultados entre tamanhos de pedaço).
std::string dump(const Page& pg) {
  std::string out = "T=" + std::string(pg.str(pg.title)) + "|N=" + pg.str(pg.nextHref) + "|S=" + pg.str(pg.searchHref) + "|k=" + std::to_string(static_cast<int>(pg.searchKind)) +
                    "|c=" + std::to_string(pg.count) + "|d=" + std::to_string(pg.dropped) + "\n";
  for (uint8_t i = 0; i < pg.count; ++i) {
    const Entry& e = pg.entries[i];
    out += std::string(pg.str(e.title)) + "|" + pg.str(e.author) + "|" + pg.str(e.summary) + "|" + pg.str(e.language) +
           "|" + pg.str(e.navHref) + "|" + pg.str(e.acq.href) + "|" + std::to_string(e.acq.rank) + "|" +
           std::to_string(e.acq.length) + "\n";
  }
  return out;
}

// Confere que o resultado é o mesmo com pedaços de 1, 3, 64, 1.000 bytes e de uma vez.
void checkSplitInvariant(const std::string& doc, Status expected) {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(expected, parse(p, doc, doc.size() ? doc.size() : 1));
  const std::string ref = dump(page);
  for (size_t step : {size_t(1), size_t(3), size_t(64), size_t(1000)}) {
    TEST_ASSERT_EQUAL(expected, parse(p, doc, step));
    TEST_ASSERT_EQUAL_STRING(ref.c_str(), dump(page).c_str());
  }
}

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

// Todos os textos da página são UTF-8 válido e cabem nos tetos.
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

std::string feedWith(const std::string& inner) {
  return "<?xml version=\"1.0\"?><feed xmlns=\"http://www.w3.org/2005/Atom\">" + inner + "</feed>";
}
}  // namespace

// ------------------------------------------------------------- fixtures no formato do Gutenberg

void test_gutenberg_root_is_navigation_with_three_entries() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("gutenberg_like/root.xml"), 4096));
  TEST_ASSERT_EQUAL_STRING("Catálogo de Exemplo", page.str(page.title));
  TEST_ASSERT_TRUE(page.kind() == FeedKind::Navigation);
  TEST_ASSERT_EQUAL_UINT8(3, page.count);
  TEST_ASSERT_EQUAL_STRING("Popular", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("Latest", page.str(page.entries[1].title));
  TEST_ASSERT_EQUAL_STRING("Random", page.str(page.entries[2].title));
  TEST_ASSERT_EQUAL_STRING("Os mais baixados.", page.str(page.entries[0].summary));
  TEST_ASSERT_EQUAL_STRING("/ebooks/search.opds/?sort_order=downloads", page.str(page.entries[0].navHref));
  TEST_ASSERT_TRUE(page.entries[0].kind() == EntryKind::Navigation);
  // Miniaturas em data: (base64 nos atributos) não ocupam nada.
  TEST_ASSERT_TRUE(page.arenaUsed() < 400);
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::Description);
  TEST_ASSERT_EQUAL_STRING("https://www.example.org/catalog/osd-books.xml", page.str(page.searchHref));
  TEST_ASSERT_TRUE(page.nextHref.empty());
  TEST_ASSERT_EQUAL_INT(-1, page.bestBook());
  checkPageSane(page);
}

void test_gutenberg_portuguese_search_page_1() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("gutenberg_like/search_pt_p1.xml"), 1460));
  TEST_ASSERT_EQUAL_STRING("Books: Language: Portuguese", page.str(page.title));  // espaços colapsados
  TEST_ASSERT_EQUAL_UINT8(25, page.count);
  TEST_ASSERT_EQUAL_UINT16(0, page.dropped);
  TEST_ASSERT_EQUAL_STRING("Memórias de um Sargento de Milícias (Portuguese)", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("Dom Casmurro (Portuguese)", page.str(page.entries[1].title));
  TEST_ASSERT_EQUAL_STRING("Machado de Assis", page.str(page.entries[1].summary));
  TEST_ASSERT_EQUAL_STRING("/ebooks/90002.opds", page.str(page.entries[1].navHref));
  TEST_ASSERT_EQUAL_STRING("Os Lusíadas (Portuguese)", page.str(page.entries[3].title));
  TEST_ASSERT_EQUAL_STRING("Luís de Camões", page.str(page.entries[3].summary));
  TEST_ASSERT_EQUAL_STRING("Iracema (Portuguese)", page.str(page.entries[5].title));  // tinha quebra de linha
  TEST_ASSERT_EQUAL_STRING("O Mulato (Portuguese)", page.str(page.entries[24].title));
  TEST_ASSERT_EQUAL_STRING("/ebooks/search.opds/?query=l.pt&start_index=26", page.str(page.nextHref));
  TEST_ASSERT_TRUE(page.kind() == FeedKind::Navigation);
  TEST_ASSERT_TRUE(page.arenaUsed() < kArenaBytes / 2);
  checkPageSane(page);
}

void test_gutenberg_portuguese_search_page_2_has_next() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("gutenberg_like/search_pt_p2.xml"), 512));
  TEST_ASSERT_EQUAL_UINT8(25, page.count);
  TEST_ASSERT_EQUAL_STRING("Iaiá Garcia (Portuguese)", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("Claridades do Sul (Portuguese)", page.str(page.entries[24].title));
  TEST_ASSERT_EQUAL_STRING("/ebooks/search.opds/?query=l.pt&start_index=51", page.str(page.nextHref));
  checkPageSane(page);
}

// Página do livro: duas edições (sem imagens / com imagens, esta também com TXT), cada uma com suas
// aquisições (ADR-0009 §6).
void test_gutenberg_book_page_prefers_noimages() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("gutenberg_like/book_90002.xml"), 700));
  TEST_ASSERT_EQUAL_STRING("Dom Casmurro by Machado de Assis", page.str(page.title));
  TEST_ASSERT_TRUE(page.kind() == FeedKind::Acquisition);
  TEST_ASSERT_EQUAL_UINT8(2, page.count);
  const Entry& a = page.entries[0];
  TEST_ASSERT_EQUAL_STRING("Dom Casmurro", page.str(a.title));
  TEST_ASSERT_EQUAL_STRING("Machado de Assis", page.str(a.author));
  TEST_ASSERT_EQUAL_STRING("pt", page.str(a.language));
  TEST_ASSERT_TRUE(a.kind() == EntryKind::Book);
  TEST_ASSERT_TRUE(a.acq.variant == Variant::NoImages);
  TEST_ASSERT_TRUE(a.acq.format == Format::Epub);
  TEST_ASSERT_EQUAL_STRING("https://www.example.org/ebooks/90002.epub.noimages", page.str(a.acq.href));
  TEST_ASSERT_EQUAL_UINT32(230411, a.acq.length);
  TEST_ASSERT_TRUE(a.navHref.empty());  // "related" (autor, assuntos) não é navegação da entrada
  // Resumo: XHTML sem marcação (<a> é inline: não ganha espaço; <p> e <br/> ganham), truncado com "…".
  const std::string sum = s(a.summary);
  TEST_ASSERT_EQUAL_INT(0, sum.find("Esta edição não tem imagens. Título: Dom Casmurro Nota: Ver também: "
                                    "https://example.org/dom-casmurro Créditos: Preparado para testes & nada mais. "
                                    "Segunda linha"));
  TEST_ASSERT_TRUE(sum.size() > kMaxSummary - 12 && sum.size() < kMaxSummary);
  TEST_ASSERT_EQUAL_STRING("\xE2\x80\xA6", sum.c_str() + sum.size() - 3);
  const Entry& b = page.entries[1];
  TEST_ASSERT_TRUE(b.acq.variant == Variant::Images);  // .epub.images vence .epub3.images e o TXT
  TEST_ASSERT_TRUE(b.acq.format == Format::Epub);
  TEST_ASSERT_EQUAL_STRING("https://www.example.org/ebooks/90002.epub.images", page.str(b.acq.href));
  TEST_ASSERT_EQUAL_UINT32(231007, b.acq.length);
  TEST_ASSERT_EQUAL_INT(0, page.bestBook());
  checkPageSane(page);
}

void test_real_fixtures_same_result_for_any_split() {
  checkSplitInvariant(fixture("gutenberg_like/root.xml"), Status::Ok);
  checkSplitInvariant(fixture("gutenberg_like/search_pt_p1.xml"), Status::Ok);
  checkSplitInvariant(fixture("gutenberg_like/book_90002.xml"), Status::Ok);
  checkSplitInvariant(fixture("crafted/calibre_acq.xml"), Status::Ok);
  checkSplitInvariant(fixture("crafted/entities_cdata.xml"), Status::Ok);
}

// Resposta HTTP inteira pelo HttpResponseParser + FeedSink: com Content-Length e em chunked (pedaços que
// cortam caracteres UTF-8 ao meio, extensão de chunk e trailer).
void test_feed_sink_over_http_parser() {
  const std::string bodies[] = {
      fixture("gutenberg_like/search_pt_p2.headers.txt") + fixture("gutenberg_like/search_pt_p2.xml"),
      fixture("gutenberg_like/search_pt_p2.chunked.http"),
  };
  for (const std::string& raw : bodies) {
    FeedParser p(page);
    FeedSink sink(p);
    net::HttpResponseParser http;
    Status st = Status::Ok;
    for (size_t i = 0; i < raw.size() && st == Status::Ok; i += 1000)
      st = http.feed(u8(raw) + i, raw.size() - i < 1000 ? raw.size() - i : 1000, sink);
    TEST_ASSERT_EQUAL(Status::End, st);
    TEST_ASSERT_EQUAL(Status::Ok, sink.finish());
    TEST_ASSERT_EQUAL_UINT8(25, page.count);
    TEST_ASSERT_EQUAL_STRING("Recordações do Escrivão Isaías Caminha (Portuguese)", page.str(page.entries[8].title));
    TEST_ASSERT_EQUAL_STRING("/ebooks/search.opds/?query=l.pt&start_index=51", page.str(page.nextHref));
  }
  FeedParser p(page);

  // 401 (Standard Ebooks) e HTML (portal cativo) dão erro limpo.
  for (const char* r : {"HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n",
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 5\r\n\r\n<html"}) {
    FeedSink s2(p);
    net::HttpResponseParser h2;
    TEST_ASSERT_EQUAL(Status::Unsupported, h2.feed(reinterpret_cast<const uint8_t*>(r), std::strlen(r), s2));
  }
  FeedSink s3(p);
  net::HttpResponseParser h3;
  const char* r401 = "HTTP/1.1 401 Unauthorized\r\n\r\n";
  h3.feed(reinterpret_cast<const uint8_t*>(r401), std::strlen(r401), s3);
  TEST_ASSERT_TRUE(s3.error() == net::NetError::HttpStatus);
  // ISO-8859-1 anunciado no HTTP chega ao parser.
  const std::string latin = "HTTP/1.1 200 OK\r\nContent-Type: application/atom+xml; charset=ISO-8859-1\r\n\r\n" +
                            std::string("<feed><title>Cat\xE1logo</title></feed>");
  FeedSink s4(p);
  net::HttpResponseParser h4;
  TEST_ASSERT_EQUAL(Status::Ok, h4.feed(u8(latin), latin.size(), s4));
  TEST_ASSERT_EQUAL(Status::End, h4.finish(s4));
  TEST_ASSERT_EQUAL(Status::Ok, s4.finish());
  TEST_ASSERT_EQUAL_STRING("Catálogo", page.str(page.title));
}

// ---------------------------------------------------------------------- feeds montados

void test_calibre_navigation_and_search_template() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/calibre_nav.xml"), 50));
  TEST_ASSERT_EQUAL_STRING("Biblioteca do calibre", page.str(page.title));
  TEST_ASSERT_TRUE(page.searchKind == SearchKind::Template);  // modelo direto vence o OSD
  TEST_ASSERT_EQUAL_STRING("/opds/search/{searchTerms}", page.str(page.searchHref));
  TEST_ASSERT_EQUAL_UINT8(2, page.count);
  TEST_ASSERT_EQUAL_STRING("/opds/navcatalog/4f6e6577?library_id=Livros", page.str(page.entries[0].navHref));  // sem rel
  TEST_ASSERT_EQUAL_STRING("/opds/navcatalog/4f617574686f7273?library_id=Livros", page.str(page.entries[1].navHref));
}

void test_calibre_acquisition_feed_rules() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/calibre_acq.xml"), 17));
  TEST_ASSERT_EQUAL_STRING("/opds/navcatalog/4f6e6577?offset=2&library_id=Livros", page.str(page.nextHref));
  TEST_ASSERT_EQUAL_UINT8(4, page.count);
  const Entry& a = page.entries[0];
  TEST_ASSERT_EQUAL_STRING("Memórias Póstumas de Brás Cubas", page.str(a.title));
  TEST_ASSERT_EQUAL_STRING("Machado de Assis", page.str(a.author));  // o primeiro autor
  TEST_ASSERT_EQUAL_STRING("por", page.str(a.language));
  TEST_ASSERT_EQUAL_STRING("Um defunto autor & um autor defunto.", page.str(a.summary));  // HTML escapado sem tags
  TEST_ASSERT_TRUE(a.acq.format == Format::Epub);  // EPUB vence TXT; "buy" e mobi ignorados
  TEST_ASSERT_EQUAL_STRING("/get/epub/1/Livros", page.str(a.acq.href));
  TEST_ASSERT_EQUAL_UINT32(52341, a.acq.length);
  TEST_ASSERT_TRUE(a.acq.variant == Variant::Other);
  const Entry& b = page.entries[1];
  TEST_ASSERT_EQUAL_STRING("Autora Desconhecida", page.str(b.author));  // dc:creator
  TEST_ASSERT_TRUE(b.acq.format == Format::Txt);  // open-access + text/plain
  TEST_ASSERT_EQUAL_UINT32(0, b.acq.length);      // length inválido ignorado
  const Entry& c = page.entries[2];  // sem título: fica, com título vazio
  TEST_ASSERT_TRUE(c.title.empty());
  TEST_ASSERT_TRUE(c.kind() == EntryKind::Book);
  const Entry& d = page.entries[3];  // só "borrow": nada baixável
  TEST_ASSERT_TRUE(d.kind() == EntryKind::Other);
  TEST_ASSERT_EQUAL_INT(0, page.bestBook());
  TEST_ASSERT_TRUE(page.kind() == FeedKind::Acquisition);
}

void test_entities_cdata_comments_and_quotes() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/entities_cdata.xml"), 1));
  TEST_ASSERT_EQUAL_STRING("A & B <C> \xC3\xA9\xC3\xA9 \"q\" 'a' [\xC2\xA0] &desconhecida; \xEF\xBF\xBD \xEF\xBF\xBD",
                           page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(2, page.count);
  TEST_ASSERT_EQUAL_STRING("Título <em>CDATA</em> ]] ]", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("antesdepois fim", page.str(page.entries[0].summary));
  TEST_ASSERT_EQUAL_STRING("/a?x=1&y=2", page.str(page.entries[0].navHref));
  TEST_ASSERT_EQUAL_STRING("Sem espaço", page.str(page.entries[1].title));
  TEST_ASSERT_EQUAL_STRING("/b", page.str(page.entries[1].navHref));
}

void test_doctype_entities_are_not_expanded() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/doctype_laughs.xml"), 5));
  TEST_ASSERT_EQUAL_STRING("&lol9;", page.str(page.title));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_STRING("Risos", page.str(page.entries[0].title));
}

void test_charsets_latin1_and_invalid_utf8() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/latin1.xml"), 7));  // <?xml encoding="ISO-8859-1"?>
  TEST_ASSERT_EQUAL_STRING("Catálogo em Latin-1", page.str(page.title));
  TEST_ASSERT_EQUAL_STRING("Os Lusíadas", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL_STRING("Luís de Camões", page.str(page.entries[0].author));
  // Entidades num documento Latin-1 já saem em UTF-8: não passam de novo pela conversão (virariam "Ã©").
  for (size_t step : {1u, 5u, 4096u}) {
    TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/latin1_entities.xml"), step));
    TEST_ASSERT_EQUAL_STRING("Crônicas de São Paulo", page.str(page.title));
    TEST_ASSERT_EQUAL_STRING("Memórias é café", page.str(page.entries[0].title));
    TEST_ASSERT_EQUAL_STRING("José de Alencar", page.str(page.entries[0].author));
    TEST_ASSERT_EQUAL_STRING("Romance é \xC2\xA0" "clássico", page.str(page.entries[0].summary));
  }
  // UTF-8 declarado com bytes inválidos: cada erro vira U+FFFD (como no RF-05); o emoji válido passa.
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/invalid_utf8.xml"), 1));
  TEST_ASSERT_EQUAL_STRING(
      "Lus\xEF\xBF\xBD" "adas \xEF\xBF\xBD( \xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD \xF0\x9F\x93\x9A ok",
      page.str(page.title));
  checkPageSane(page);
  // O charset do HTTP vale mais que o do <?xml?>.
  const std::string doc = "<?xml version=\"1.0\" encoding=\"utf-8\"?><feed><title>Cat\xE1logo</title></feed>";
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, doc, 4, "windows-1252"));
  TEST_ASSERT_EQUAL_STRING("Catálogo", page.str(page.title));
  // UTF-16 não é suportado.
  TEST_ASSERT_EQUAL(Status::Unsupported, parse(p, std::string("\xFF\xFE<\0f\0", 6), 1));
  TEST_ASSERT_EQUAL(Status::Unsupported, parse(p, "<?xml version=\"1.0\" encoding=\"UTF-16\"?><feed/>", 3));
}

void test_single_entry_document_and_not_opds() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok,
                    parse(p, "<entry xmlns=\"http://www.w3.org/2005/Atom\"><title>Só uma</title><link "
                             "rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/1.epub\"/></entry>",
                          9));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_STRING("Só uma", page.str(page.entries[0].title));
  TEST_ASSERT_EQUAL(Status::Unsupported, parse(p, fixture("crafted/not_opds.html"), 10));
  TEST_ASSERT_EQUAL_UINT8(0, page.count);
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(p, fixture("crafted/opds2.json"), 10));
  TEST_ASSERT_EQUAL(Status::Empty, parse(p, "", 1));
  TEST_ASSERT_EQUAL(Status::Empty, parse(p, "  \n <!-- so comentario --> ", 2));
  TEST_ASSERT_EQUAL(Status::Truncated, parse(p, "<feed><title>a</title></feed", 2));
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(p, "<feed><a =\"x\"/></feed>", 2));
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(p, "<feed></x></y></feed>", 2));  // fechamento que não casa
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(p, "<feed><entry><title>a</entry></title></feed>", 2));
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(p, std::string("\x00\x01\x02\x03\x04<feed>", 10), 3));
}

// ----------------------------------------------------------------------------------- hostis

void test_truncated_feeds_keep_complete_entries() {
  const std::string book = fixture("gutenberg_like/book_90002.xml");
  const size_t firstEnd = book.find("</entry>") + 8;
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Truncated, parse(p, book.substr(0, firstEnd + 200), 64));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);  // a segunda, pela metade, é descartada
  TEST_ASSERT_TRUE(page.entries[0].acq.variant == Variant::NoImages);
  // Cortes em todos os pontos de um feed: nunca estoura, sempre Ok/Truncated, sempre são.
  const std::string root = fixture("gutenberg_like/root.xml");
  for (size_t cut = 0; cut < root.size(); cut += 97) {
    const Status st = parse(p, root.substr(0, cut), 13);
    TEST_ASSERT_TRUE(st == Status::Truncated || st == Status::Empty);
    checkPageSane(page);
  }
}

void test_huge_attributes_are_skipped_without_buffering() {
  // 1 MB de base64 num href, 200 KB num title e um atributo desconhecido de 300 KB.
  const std::string big(1 << 20, 'A');
  const std::string doc = feedWith(
      "<entry><title>Grande</title>"
      "<link rel=\"http://opds-spec.org/image/thumbnail\" type=\"image/png\" href=\"data:image/png;base64," + big + "\"/>"
      "<link title=\"" + std::string(200000, 't') + "\" rel=\"subsection\" type=\"application/atom+xml\" href=\"/ok\" x=\"" +
      std::string(300000, 'x') + "\"/>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/" + std::string(5000, 'h') +
      ".epub\"/></entry>");
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, doc, 4096));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_STRING("/ok", page.str(page.entries[0].navHref));
  TEST_ASSERT_EQUAL_UINT8(0, page.entries[0].acq.rank);  // href de 5 KB: descartado, não truncado
  TEST_ASSERT_TRUE(page.arenaUsed() < 64);
  TEST_ASSERT_TRUE(sizeof(FeedParser) < 1200);
}

void test_deep_nesting_is_rejected_cleanly() {
  std::string deep = "<entry><title>Antes</title></entry><entry><content type=\"xhtml\">";
  for (int i = 0; i < 20000; ++i) deep += "<div>";
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Corrupt, parse(p, feedWith(deep), 1024));
  TEST_ASSERT_EQUAL_UINT8(1, page.count);
  TEST_ASSERT_EQUAL_STRING("Antes", page.str(page.entries[0].title));
  // Aninhamento razoável (40 níveis) dentro do conteúdo XHTML é aceito.
  std::string ok = "<entry><title>Fundo</title><content type=\"xhtml\">";
  for (int i = 0; i < 40; ++i) ok += "<div>";
  ok += "texto";
  for (int i = 0; i < 40; ++i) ok += "</div>";
  ok += "</content></entry>";
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, feedWith(ok), 100));
  TEST_ASSERT_EQUAL_STRING("texto", page.str(page.entries[0].summary));
}

void test_enormous_entry_count_is_capped() {
  std::string inner;
  for (int i = 0; i < 5000; ++i)
    inner += "<entry><title>Livro " + std::to_string(i) + "</title><link rel=\"subsection\" type=\"application/atom+xml\" "
             "href=\"/l/" + std::to_string(i) + "\"/></entry>";
  inner += "<link rel=\"next\" type=\"application/atom+xml\" href=\"/pagina/2\"/>";  // depois das entradas
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, feedWith(inner), 8192));
  TEST_ASSERT_EQUAL_UINT8(kMaxEntries, page.count);
  TEST_ASSERT_EQUAL_UINT16(5000 - kMaxEntries, page.dropped);
  TEST_ASSERT_EQUAL_STRING("Livro 31", page.str(page.entries[31].title));
  TEST_ASSERT_EQUAL_STRING("/pagina/2", page.str(page.nextHref));
  checkPageSane(page);
}

void test_arena_exhaustion_drops_entries_not_memory() {
  std::string inner;
  for (int i = 0; i < 30; ++i)
    inner += "<entry><title>" + std::string(400, 'T') + "</title><author><name>" + std::string(300, 'a') +
             "</name></author><summary>" + std::string(2000, 's') + "</summary></entry>";
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, feedWith(inner), 3000));
  TEST_ASSERT_TRUE(page.count > 5 && page.count < 30);
  TEST_ASSERT_EQUAL_UINT16(30 - page.count, page.dropped);
  TEST_ASSERT_TRUE(page.arenaFull);
  checkPageSane(page);
  // Tetos por campo, truncados com reticências.
  TEST_ASSERT_EQUAL_UINT(kMaxTitle - 1, page.entries[0].title.len);
  TEST_ASSERT_EQUAL_STRING("\xE2\x80\xA6", page.str(page.entries[0].title) + page.entries[0].title.len - 3);
}

// Resumos longos não tiram entradas da página: o resumo só usa a arena além da reserva para o essencial das
// entradas seguintes (cortado com "…" ou omitido); a entrada fica, com o link de download.
void test_long_summaries_never_drop_entries() {
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, fixture("crafted/long_summaries.xml"), 333));
  TEST_ASSERT_EQUAL_UINT8(25, page.count);
  TEST_ASSERT_EQUAL_UINT16(0, page.dropped);
  TEST_ASSERT_FALSE(page.arenaFull);
  TEST_ASSERT_EQUAL_STRING("/resumos?pagina=2", page.str(page.nextHref));
  for (uint8_t i = 0; i < page.count; ++i) {
    const Entry& e = page.entries[i];
    TEST_ASSERT_EQUAL_STRING(("Livro sintético " + std::to_string(i + 1)).c_str(), page.str(e.title));
    TEST_ASSERT_EQUAL_STRING(("Autora " + std::to_string(i + 1)).c_str(), page.str(e.author));
    TEST_ASSERT_EQUAL_STRING(("/ebooks/" + std::to_string(90100 + i) + ".epub.noimages").c_str(), page.str(e.acq.href));
    TEST_ASSERT_TRUE(e.summary.len < kMaxSummary);
  }
  TEST_ASSERT_TRUE(page.entries[0].summary.len > 400);  // as primeiras com o resumo inteiro
  checkPageSane(page);
}

void test_truncation_respects_utf8_boundaries() {
  std::string title;
  for (int i = 0; i < 200; ++i) title += "ã";  // 2 bytes cada
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, feedWith("<entry><title>" + title + "</title></entry>"), 33));
  checkPageSane(page);
  const std::string t = s(page.entries[0].title);
  TEST_ASSERT_EQUAL_STRING("\xE2\x80\xA6", t.c_str() + t.size() - 3);
  TEST_ASSERT_EQUAL_UINT(0, (t.size() - 3) % 2);
}

void test_link_ranking_variants() {
  const std::string doc = feedWith(
      "<entry><title>X</title>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/x.epub3.images\"/>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/x.epub.noimages?a=1\" length=\"9\"/>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/x.epub.images\"/>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"text/plain\" href=\"/x.txt\"/>"
      "</entry>"
      "<entry><title>Y</title>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"Application/EPUB+zip\" href=\"/y.epub3.images\"/>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/y.epub\"/>"
      "</entry>");
  FeedParser p(page);
  TEST_ASSERT_EQUAL(Status::Ok, parse(p, doc, 11));
  TEST_ASSERT_TRUE(page.entries[0].acq.variant == Variant::NoImages);
  TEST_ASSERT_EQUAL_STRING("/x.epub.noimages?a=1", page.str(page.entries[0].acq.href));
  TEST_ASSERT_EQUAL_UINT32(9, page.entries[0].acq.length);
  TEST_ASSERT_TRUE(page.entries[1].acq.variant == Variant::Epub3Images);  // empate: o primeiro fica
  TEST_ASSERT_EQUAL_STRING("/y.epub3.images", page.str(page.entries[1].acq.href));
  TEST_ASSERT_EQUAL_INT(0, page.bestBook());
}

// --------------------------------------------------------------------------------- OpenSearch

void test_opensearch_description_picks_opds_atom_template() {
  OpenSearchParser osd;
  const std::string doc = fixture("crafted/osd_calibre.xml");
  for (size_t i = 0; i < doc.size(); i += 5) {
    const Status st = osd.feed(u8(doc) + i, doc.size() - i < 5 ? doc.size() - i : 5);
    TEST_ASSERT_TRUE(st == Status::Ok || st == Status::End);
  }
  TEST_ASSERT_EQUAL(Status::Ok, osd.finish());
  TEST_ASSERT_EQUAL_STRING("/opds/search/{searchTerms}?start={startIndex}&n={count}&l={language}&x={desconhecido}",
                           osd.urlTemplate());
  char out[256];
  TEST_ASSERT_EQUAL(Status::Ok, expandSearchTemplate(osd.urlTemplate(), "  Machado de Assis ", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("/opds/search/Machado%20de%20Assis?start=1&n=25&l=*&x=", out);

  OpenSearchParser none;
  const std::string html = fixture("crafted/not_opds.html");
  none.feed(u8(html), html.size());
  TEST_ASSERT_EQUAL(Status::NotFound, none.finish());
}

// Como o da Biblioteca Anarquista: a 1ª <Url> é text/html e a Atom traz um xmlns:atom antes do template.
void test_opensearch_skips_html_url_listed_first() {
  const std::string doc = fixture("crafted/osd_html_first.xml");
  for (size_t step : {size_t(1), size_t(7), doc.size()}) {
    OpenSearchParser osd;
    for (size_t i = 0; i < doc.size(); i += step) {
      const Status st = osd.feed(u8(doc) + i, doc.size() - i < step ? doc.size() - i : step);
      TEST_ASSERT_TRUE(st == Status::Ok || st == Status::End);
    }
    TEST_ASSERT_EQUAL(Status::Ok, osd.finish());
    TEST_ASSERT_EQUAL_STRING("https://biblioteca.example.org/opds/search?query={searchTerms}", osd.urlTemplate());
  }
}

void test_expand_search_template() {
  char out[160];
  TEST_ASSERT_EQUAL(Status::Ok, expandSearchTemplate("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}",
                                                     "ação", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20a%C3%A7%C3%A3o", out);
  TEST_ASSERT_EQUAL(Status::Ok, expandSearchTemplate("/s?q={searchTerms}&p={startPage?}&e={inputEncoding}", "a&b", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("/s?q=a%26b&p=&e=UTF-8", out);
  TEST_ASSERT_EQUAL(Status::Empty, expandSearchTemplate("/s?q={searchTerms}", "   ", out, sizeof out));
  TEST_ASSERT_EQUAL(Status::Corrupt, expandSearchTemplate("/s?q=fixo", "x", out, sizeof out));
  TEST_ASSERT_EQUAL(Status::Corrupt, expandSearchTemplate("/s?q={searchTerms", "x", out, sizeof out));
  char small[12];
  TEST_ASSERT_EQUAL(Status::Truncated, expandSearchTemplate("/s?q={searchTerms}", "Machado de Assis", small, sizeof small));
  TEST_ASSERT_EQUAL_STRING("", small);
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_gutenberg_root_is_navigation_with_three_entries);
  RUN_TEST(test_gutenberg_portuguese_search_page_1);
  RUN_TEST(test_gutenberg_portuguese_search_page_2_has_next);
  RUN_TEST(test_gutenberg_book_page_prefers_noimages);
  RUN_TEST(test_real_fixtures_same_result_for_any_split);
  RUN_TEST(test_feed_sink_over_http_parser);
  RUN_TEST(test_calibre_navigation_and_search_template);
  RUN_TEST(test_calibre_acquisition_feed_rules);
  RUN_TEST(test_entities_cdata_comments_and_quotes);
  RUN_TEST(test_doctype_entities_are_not_expanded);
  RUN_TEST(test_charsets_latin1_and_invalid_utf8);
  RUN_TEST(test_single_entry_document_and_not_opds);
  RUN_TEST(test_truncated_feeds_keep_complete_entries);
  RUN_TEST(test_huge_attributes_are_skipped_without_buffering);
  RUN_TEST(test_deep_nesting_is_rejected_cleanly);
  RUN_TEST(test_enormous_entry_count_is_capped);
  RUN_TEST(test_arena_exhaustion_drops_entries_not_memory);
  RUN_TEST(test_long_summaries_never_drop_entries);
  RUN_TEST(test_truncation_respects_utf8_boundaries);
  RUN_TEST(test_link_ranking_variants);
  RUN_TEST(test_opensearch_description_picks_opds_atom_template);
  RUN_TEST(test_opensearch_skips_html_url_listed_first);
  RUN_TEST(test_expand_search_template);
  return UNITY_END();
}
