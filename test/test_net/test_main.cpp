// Testes de lib/net (Fase 3, ADR-0009): URLs (análise, resolução RFC 3986, percent-encoding), parser de
// resposta HTTP/1.1 em streaming (chunked, redirecionamentos) e o sink de download (.part + renomeação).
// Tudo em memória: nada de rede nem de cartão.
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "net/Download.h"
#include "net/Http.h"
#include "store/MemFileSystem.h"
#include "net/Url.h"

using namespace cyd;
using namespace cyd::net;

namespace {
std::string resolve(const char* base, const char* ref, Status* st = nullptr) {
  char out[256];
  const Status s = resolveUrl(base, ref, out, sizeof out);
  if (st) *st = s;
  return s == Status::Ok ? std::string(out) : std::string("<") + std::to_string(static_cast<int>(s)) + ">";
}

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

// Mesmo esquema de test_text: relativo ao cwd ou a este arquivo.
std::string fixture(const char* rel) {
  std::string out;
  if (tryRead(std::string("test/fixtures/") + rel, out)) return out;
  std::string here = __FILE__;
  size_t cut = here.find_last_of("/\\");
  if (cut != std::string::npos && tryRead(here.substr(0, cut) + "/../fixtures/" + rel, out)) return out;
  TEST_FAIL_MESSAGE("fixture nao encontrada");
  return out;
}

const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

// Guarda o que o parser entrega.
struct CollectSink : HttpBodySink {
  std::string body;
  int heads = 0;
  HttpHead head;
  Status headResult = Status::Ok;
  Status bodyResult = Status::Ok;
  Status onHead(const HttpHead& h) override {
    ++heads;
    head = h;
    return headResult;
  }
  Status onBody(const uint8_t* d, size_t n) override {
    body.append(reinterpret_cast<const char*>(d), n);
    return bodyResult;
  }
};

// Alimenta em pedaços de `step` bytes; para no primeiro resultado diferente de Ok. Se tudo foi
// consumido com Ok, simula o fechamento da conexão (finish).
Status feedAll(HttpResponseParser& p, CollectSink& sink, const std::string& data, size_t step, bool close = true) {
  for (size_t i = 0; i < data.size(); i += step) {
    const size_t n = data.size() - i < step ? data.size() - i : step;
    const Status st = p.feed(u8(data) + i, n, sink);
    if (st != Status::Ok) return st;
  }
  return close ? p.finish(sink) : Status::Ok;
}

const char kChunked[] =
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Type: text/plain\r\n\r\n"
    "4\r\nWiki\r\n5;ext=1;q=\"a;b\"\r\npedia\r\nE\r\n in\r\n\r\nchunks.\r\n0\r\nX-Trailer: 1\r\nOther: 2\r\n\r\n";
}  // namespace

// ---------------------------------------------------------------------------------------------- URL

void test_parse_url_https_default_port_and_target() {
  Url u;
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("https://www.gutenberg.org/ebooks.opds/", u));
  TEST_ASSERT_TRUE(u.scheme == Scheme::Https);
  TEST_ASSERT_EQUAL_STRING_LEN("www.gutenberg.org", u.host, u.hostLen);
  TEST_ASSERT_EQUAL_UINT(17, u.hostLen);
  TEST_ASSERT_EQUAL_UINT16(443, u.port);
  TEST_ASSERT_EQUAL_STRING_LEN("/ebooks.opds/", u.path, u.pathLen);
  TEST_ASSERT_EQUAL_UINT(13, u.pathLen);
  TEST_ASSERT_EQUAL_UINT(0, u.queryLen);
}

void test_parse_url_http_explicit_port_query_and_fragment() {
  Url u;
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("HTTP://192.168.0.10:8080/opds/search?q=a%20b#frag", u));
  TEST_ASSERT_TRUE(u.scheme == Scheme::Http);
  TEST_ASSERT_EQUAL_STRING_LEN("192.168.0.10", u.host, u.hostLen);
  TEST_ASSERT_EQUAL_UINT16(8080, u.port);
  TEST_ASSERT_EQUAL_STRING_LEN("/opds/search", u.path, u.pathLen);
  TEST_ASSERT_EQUAL_UINT(12, u.pathLen);
  TEST_ASSERT_EQUAL_STRING_LEN("?q=a%20b", u.query, u.queryLen);  // com o "?"; sem o fragmento
  TEST_ASSERT_EQUAL_UINT(8, u.queryLen);
}

void test_parse_url_empty_path_becomes_slash() {
  Url u;
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("http://h", u));
  TEST_ASSERT_EQUAL_STRING_LEN("/", u.path, u.pathLen);
  TEST_ASSERT_EQUAL_UINT(1, u.pathLen);
  TEST_ASSERT_EQUAL_UINT16(80, u.port);
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("http://h?x=1", u));
  TEST_ASSERT_EQUAL_STRING_LEN("/", u.path, u.pathLen);
  TEST_ASSERT_EQUAL_STRING_LEN("?x=1", u.query, u.queryLen);
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("https://h:/a", u));  // porta vazia = padrão (RFC 3986 §3.2.3)
  TEST_ASSERT_EQUAL_UINT16(443, u.port);
}

void test_parse_url_rejects_bad_input() {
  Url u;
  TEST_ASSERT_EQUAL(Status::Unsupported, parseUrl("ftp://x/y", u));
  TEST_ASSERT_EQUAL(Status::Unsupported, parseUrl("data:image/png;base64,AAAA", u));
  TEST_ASSERT_EQUAL(Status::Unsupported, parseUrl("http://user:senha@h/", u));  // credenciais na URL: não
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("http://", u));
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("http:///x", u));
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("http://h:99999/", u));
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("http://h:8a/", u));
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("/relativa", u));
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("", u));
  TEST_ASSERT_EQUAL(Status::Corrupt, parseUrl("http://h o/", u));  // espaço no host
}

// Tabela da RFC 3986 §5.4 (normais e anormais), base http://a/b/c/d;p?q. Fragmentos são descartados
// (nunca vão na requisição).
void test_resolve_rfc3986_table() {
  const char* base = "http://a/b/c/d;p?q";
  struct Case { const char* ref; const char* expected; };
  const Case cases[] = {
      {"g", "http://a/b/c/g"},          {"./g", "http://a/b/c/g"},       {"g/", "http://a/b/c/g/"},
      {"/g", "http://a/g"},             {"//g", "http://g"},             {"?y", "http://a/b/c/d;p?y"},
      {"g?y", "http://a/b/c/g?y"},      {"#s", "http://a/b/c/d;p?q"},    {"g#s", "http://a/b/c/g"},
      {"g?y#s", "http://a/b/c/g?y"},    {";x", "http://a/b/c/;x"},       {"g;x", "http://a/b/c/g;x"},
      {"", "http://a/b/c/d;p?q"},       {".", "http://a/b/c/"},          {"./", "http://a/b/c/"},
      {"..", "http://a/b/"},            {"../", "http://a/b/"},          {"../g", "http://a/b/g"},
      {"../..", "http://a/"},           {"../../", "http://a/"},         {"../../g", "http://a/g"},
      {"../../../g", "http://a/g"},     {"../../../../g", "http://a/g"}, {"/./g", "http://a/g"},
      {"/../g", "http://a/g"},          {"g.", "http://a/b/c/g."},       {".g", "http://a/b/c/.g"},
      {"g..", "http://a/b/c/g.."},      {"..g", "http://a/b/c/..g"},     {"./../g", "http://a/b/g"},
      {"./g/.", "http://a/b/c/g/"},     {"g/./h", "http://a/b/c/g/h"},   {"g/../h", "http://a/b/c/h"},
      {"g;x=1/./y", "http://a/b/c/g;x=1/y"}, {"g;x=1/../y", "http://a/b/c/y"},
      {"g?y/./x", "http://a/b/c/g?y/./x"},   {"g?y/../x", "http://a/b/c/g?y/../x"},
      {"g#s/./x", "http://a/b/c/g"},         {"http:g", "http://a/b/c/g"},  // compatibilidade (§5.2.2)
  };
  for (const Case& c : cases) TEST_ASSERT_EQUAL_STRING_MESSAGE(c.expected, resolve(base, c.ref).c_str(), c.ref);
}

void test_resolve_real_catalog_links() {
  TEST_ASSERT_EQUAL_STRING(
      "https://www.gutenberg.org/ebooks/search.opds/?query=l.pt&start_index=26",
      resolve("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt",
              "/ebooks/search.opds/?query=l.pt&start_index=26")
          .c_str());
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/55752.opds",
                           resolve("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt", "/ebooks/55752.opds").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "https://www.gutenberg.org/ebooks/55752.epub.noimages",
      resolve("https://www.gutenberg.org/ebooks/55752.opds", "https://www.gutenberg.org/ebooks/55752.epub.noimages").c_str());
  TEST_ASSERT_EQUAL_STRING("http://192.168.0.10:8080/opds/navcatalog/4f",
                           resolve("http://192.168.0.10:8080/opds", "/opds/navcatalog/4f").c_str());
  TEST_ASSERT_EQUAL_STRING("http://192.168.0.10:8080/opds/x", resolve("http://192.168.0.10:8080/opds/", "x").c_str());
  // Host sem caminho + relativo: "/" implícito (RFC 3986 §5.2.3).
  TEST_ASSERT_EQUAL_STRING("http://h/x", resolve("http://h", "x").c_str());
  // Esquema em maiúsculas é normalizado.
  TEST_ASSERT_EQUAL_STRING("https://H/x", resolve("http://a/", "HTTPS://H/x").c_str());
}

// Link http:// num feed https:// vira https:// no mesmo host, porta padrão (RNF-16); o resto não muda.
void test_resolve_link_upgrades_http_under_https() {
  auto link = [](const char* base, const char* ref) {
    char out[kMaxUrl];
    TEST_ASSERT_EQUAL(Status::Ok, resolveLink(base, ref, out, sizeof out));
    return std::string(out);
  };
  const char* feed = "https://www.gutenberg.org/ebooks/search.opds/";
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/1.epub.noimages?x=1",
                           link(feed, "http://www.gutenberg.org/ebooks/1.epub.noimages?x=1#f").c_str());
  TEST_ASSERT_EQUAL_STRING("https://cdn.example/a", link(feed, "http://cdn.example:8080/a").c_str());
  TEST_ASSERT_EQUAL_STRING("https://[::1]/a", link(feed, "http://[::1]:80/a").c_str());
  TEST_ASSERT_EQUAL_STRING("https://[::1]/a", link(feed, "http://[::1]/a").c_str());
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/2", link(feed, "/ebooks/2").c_str());
  // Base http (calibre na rede local): nada muda; https explícito com porta fica como veio.
  TEST_ASSERT_EQUAL_STRING("http://192.168.0.10:8080/opds/x", link("http://192.168.0.10:8080/opds/", "x").c_str());
  TEST_ASSERT_EQUAL_STRING("https://h:8443/a", link(feed, "https://h:8443/a").c_str());
  // resolveUrl continua sem trocar (redirecionamentos têm a regra própria: InsecureRedirect).
  TEST_ASSERT_EQUAL_STRING("http://h/a", resolve(feed, "http://h/a").c_str());
}

void test_resolve_escapes_spaces_and_non_ascii_in_hrefs() {
  TEST_ASSERT_EQUAL_STRING("http://h/livros/a%C3%A7%C3%A3o%20x", resolve("http://h/", "  livros/ação x ").c_str());
  TEST_ASSERT_EQUAL_STRING("http://h/a%25b", resolve("http://h/", "a%25b").c_str());  // % já codificado fica
}

void test_resolve_rejects_unsupported_and_bad_base() {
  Status st;
  resolve("https://www.gutenberg.org/", "data:image/png;base64,iVBORw0KGgo=", &st);
  TEST_ASSERT_EQUAL(Status::Unsupported, st);
  resolve("https://h/", "mailto:a@b", &st);
  TEST_ASSERT_EQUAL(Status::Unsupported, st);
  resolve("/relativa", "x", &st);
  TEST_ASSERT_EQUAL(Status::Corrupt, st);
}

void test_resolve_truncates_cleanly() {
  char out[16];
  std::memset(out, 'X', sizeof out);
  TEST_ASSERT_EQUAL(Status::Truncated, resolveUrl("https://www.gutenberg.org/", "/ebooks/1", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
  char exact[13];  // "http://h/abc" + NUL = 13
  TEST_ASSERT_EQUAL(Status::Ok, resolveUrl("http://h/", "abc", exact, sizeof exact));
  TEST_ASSERT_EQUAL_STRING("http://h/abc", exact);
  TEST_ASSERT_EQUAL(Status::Truncated, resolveUrl("http://h/", "abcd", exact, sizeof exact));
}

void test_encode_query_component_utf8() {
  char out[64];
  TEST_ASSERT_EQUAL(Status::Ok, encodeQueryComponent("Machado de Assis", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("Machado%20de%20Assis", out);
  TEST_ASSERT_EQUAL(Status::Ok, encodeQueryComponent("ação", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("a%C3%A7%C3%A3o", out);
  TEST_ASSERT_EQUAL(Status::Ok, encodeQueryComponent("a&b=c+d/e?#", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("a%26b%3Dc%2Bd%2Fe%3F%23", out);
  TEST_ASSERT_EQUAL(Status::Ok, encodeQueryComponent("AZaz09-._~", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("AZaz09-._~", out);
  char small[6];
  TEST_ASSERT_EQUAL(Status::Truncated, encodeQueryComponent("ação", small, sizeof small));
  TEST_ASSERT_EQUAL_STRING("", small);
}


// --------------------------------------------------------------------------------------- HTTP

// Resposta no formato da do Gutenberg (cabeçalhos CRLF + corpo; fixture sintética), em vários pedaços.
void test_http_real_gutenberg_response_any_split() {
  const std::string body = fixture("opds/gutenberg_like/root.xml");
  const std::string raw = fixture("opds/gutenberg_like/root.headers.txt") + body;
  for (size_t step : {size_t(1), size_t(7), size_t(512), size_t(4096), raw.size()}) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, raw, step, false));
    TEST_ASSERT_EQUAL_INT(1, sink.heads);
    TEST_ASSERT_EQUAL_UINT16(200, sink.head.status);
    TEST_ASSERT_TRUE(sink.head.hasContentLength);
    TEST_ASSERT_EQUAL_UINT32(7813, sink.head.contentLength);
    TEST_ASSERT_EQUAL_STRING("application/atom+xml", sink.head.contentType);
    TEST_ASSERT_EQUAL_STRING("utf-8", sink.head.charset);
    TEST_ASSERT_FALSE(sink.head.chunked);
    TEST_ASSERT_TRUE(body == sink.body);
    TEST_ASSERT_EQUAL_UINT32(7813, p.bodyBytes());
  }
}

void test_http_chunked_with_extensions_and_trailers_any_split() {
  const std::string raw = kChunked;
  for (size_t step = 1; step <= raw.size(); ++step) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, raw, step, false));
    TEST_ASSERT_TRUE(sink.head.chunked);
    TEST_ASSERT_EQUAL_STRING("Wikipedia in\r\n\r\nchunks.", sink.body.c_str());
  }
}

void test_http_chunked_hex_case_leading_zeros_and_bws() {
  HttpResponseParser p;
  CollectSink sink;
  const std::string raw =
      "HTTP/1.1 200 OK\r\ntransfer-encoding: CHUNKED\r\n\r\n000a \t;x\r\n0123456789\r\nA\r\nabcdefghij\r\n00\r\n\r\n";
  TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, raw, 3, false));
  TEST_ASSERT_EQUAL_STRING("0123456789abcdefghij", sink.body.c_str());
}

void test_http_chunked_errors_are_clean() {
  const char* bad[] = {
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n",              // hex inválido
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n\r\n",                 // tamanho vazio
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabcX\r\n",        // falta CRLF
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFFF\r\n",       // estouro
  };
  for (const char* b : bad) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL_MESSAGE(Status::Corrupt, feedAll(p, sink, b, 1), b);
    TEST_ASSERT_TRUE(p.error() == NetError::Protocol);
  }
  // Conexão cai no meio de um pedaço.
  HttpResponseParser p;
  CollectSink sink;
  TEST_ASSERT_EQUAL(Status::Truncated,
                    feedAll(p, sink, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nab", 2));
  TEST_ASSERT_TRUE(p.error() == NetError::Incomplete);
  TEST_ASSERT_EQUAL_STRING("ab", sink.body.c_str());
}

void test_http_chunked_wins_over_content_length() {
  HttpResponseParser p;
  CollectSink sink;
  TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink,
                                         "HTTP/1.1 200 OK\r\nContent-Length: 999\r\nTransfer-Encoding: chunked\r\n\r\n"
                                         "3\r\nabc\r\n0\r\n\r\n",
                                         5, false));
  TEST_ASSERT_EQUAL_STRING("abc", sink.body.c_str());
}

void test_http_bad_content_length_is_corrupt() {
  const char* bad[] = {
      "HTTP/1.1 200 OK\r\nContent-Length: 10\r\nContent-Length: 11\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: 1x\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: 99999999999\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: \r\n\r\n",
  };
  for (const char* b : bad) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL_MESSAGE(Status::Corrupt, feedAll(p, sink, b, 4), b);
    TEST_ASSERT_EQUAL_INT(0, sink.heads);
  }
  HttpResponseParser p;  // repetido e igual: aceito
  CollectSink sink;
  TEST_ASSERT_EQUAL(Status::End,
                    feedAll(p, sink, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\ncontent-length:2\r\n\r\nok", 4, false));
  TEST_ASSERT_EQUAL_STRING("ok", sink.body.c_str());
}

void test_http_body_until_close_and_truncated_length() {
  {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, "HTTP/1.0 200 OK\r\n\r\nate o fim", 3));
    TEST_ASSERT_EQUAL_STRING("ate o fim", sink.body.c_str());
  }
  {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::Truncated, feedAll(p, sink, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n12345", 3));
    TEST_ASSERT_TRUE(p.error() == NetError::Incomplete);
  }
  {
    HttpResponseParser p;  // cabeçalhos incompletos
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::Truncated, feedAll(p, sink, "HTTP/1.1 200 OK\r\nContent-Le", 3));
    TEST_ASSERT_EQUAL_INT(0, sink.heads);
  }
  {
    HttpResponseParser p;  // nada recebido
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::Truncated, p.finish(sink));
  }
}

void test_http_bytes_after_end_are_ignored_and_result_is_sticky() {
  HttpResponseParser p;
  CollectSink sink;
  const std::string raw = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nokLIXO";
  TEST_ASSERT_EQUAL(Status::End, p.feed(u8(raw), raw.size(), sink));
  TEST_ASSERT_EQUAL_STRING("ok", sink.body.c_str());
  TEST_ASSERT_EQUAL(Status::End, p.feed(u8(raw), raw.size(), sink));
  TEST_ASSERT_EQUAL(Status::End, p.finish(sink));
  TEST_ASSERT_EQUAL_STRING("ok", sink.body.c_str());
}

void test_http_skips_100_continue_and_no_body_statuses() {
  {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink,
                                           "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\nx", 2,
                                           false));
    TEST_ASSERT_EQUAL_INT(1, sink.heads);
    TEST_ASSERT_EQUAL_UINT16(200, sink.head.status);
    TEST_ASSERT_EQUAL_STRING("x", sink.body.c_str());
  }
  for (const char* r : {"HTTP/1.1 204 No Content\r\n\r\n", "HTTP/1.1 304 Not Modified\r\nContent-Length: 50\r\n\r\n"}) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, r, 1, false));
    TEST_ASSERT_EQUAL_STRING("", sink.body.c_str());
  }
}

void test_http_redirect_head_and_sink_stop() {
  HttpResponseParser p;
  CollectSink sink;
  sink.headResult = Status::End;
  const std::string raw =
      "HTTP/1.1 302 Found\r\ndate: Sat, 05 Dec 2026 21:50:07 GMT\r\nlocation:   "
      "https://www.gutenberg.org/cache/epub/55752/pg55752.epub  \r\ncontent-type: text/html; "
      "charset=iso-8859-1\r\nContent-Length: 300\r\n\r\n<html>...";
  TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, raw, 5, false));
  TEST_ASSERT_EQUAL_UINT16(302, sink.head.status);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/cache/epub/55752/pg55752.epub", sink.head.location);
  TEST_ASSERT_EQUAL_STRING("text/html", sink.head.contentType);
  TEST_ASSERT_EQUAL_STRING("iso-8859-1", sink.head.charset);
  TEST_ASSERT_EQUAL_STRING("", sink.body.c_str());
}

void test_http_long_location_and_huge_headers_are_bounded() {
  {
    HttpResponseParser p;
    CollectSink sink;
    const std::string raw = "HTTP/1.1 301 Moved\r\nLocation: https://h/" + std::string(2000, 'a') + "\r\n\r\n";
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, raw, 64));
    TEST_ASSERT_TRUE(sink.head.locationTooLong);
    TEST_ASSERT_EQUAL_STRING("", sink.head.location);
  }
  {
    HttpResponseParser p;  // um cabeçalho de 8 KB que não interessa: descartado sem guardar
    CollectSink sink;
    const std::string raw = "HTTP/1.1 200 OK\r\nSet-Cookie: " + std::string(8000, 'c') +
                            "\r\nX-" + std::string(300, 'n') + ": 1\r\nContent-Length: 1\r\n\r\nz";
    TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, raw, 100, false));
    TEST_ASSERT_EQUAL_STRING("z", sink.body.c_str());
  }
  {
    HttpResponseParser p;  // passa do teto: erro limpo
    CollectSink sink;
    std::string raw = "HTTP/1.1 200 OK\r\n";
    for (int i = 0; i < 40; ++i) raw += "X-Pad: " + std::string(500, 'p') + "\r\n";
    raw += "\r\n";
    TEST_ASSERT_EQUAL(Status::Corrupt, feedAll(p, sink, raw, 333));
    TEST_ASSERT_TRUE(p.error() == NetError::HeadersTooLarge);
  }
}

void test_http_rejects_non_http_and_accepts_bare_lf() {
  for (const char* bad : {"<html><body>oi</body></html>", "HTTP/2 200\r\n\r\n", "HTTP/1.1 2x0 OK\r\n\r\n",
                          "HTTP/1.1 99 X\r\n\r\n"}) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL_MESSAGE(Status::Corrupt, feedAll(p, sink, bad, 1), bad);
    TEST_ASSERT_TRUE(p.error() == NetError::Protocol);
  }
  HttpResponseParser p;
  CollectSink sink;
  TEST_ASSERT_EQUAL(Status::End, feedAll(p, sink, "HTTP/1.1 404 Not Found\nContent-Length: 3\n\nnao", 1, false));
  TEST_ASSERT_EQUAL_UINT16(404, sink.head.status);
  TEST_ASSERT_EQUAL_STRING("nao", sink.body.c_str());
}

void test_http_unsupported_encodings() {
  for (const char* r : {"HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Length: 3\r\n\r\nabc",
                        "HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n"}) {
    HttpResponseParser p;
    CollectSink sink;
    TEST_ASSERT_EQUAL_MESSAGE(Status::Unsupported, feedAll(p, sink, r, 4), r);
    TEST_ASSERT_TRUE(p.error() == NetError::UnsupportedEncoding);
    TEST_ASSERT_EQUAL_STRING("", sink.body.c_str());
  }
  HttpResponseParser p;  // identity é aceito
  CollectSink sink;
  TEST_ASSERT_EQUAL(Status::End,
                    feedAll(p, sink, "HTTP/1.1 200 OK\r\nContent-Encoding: identity\r\nContent-Length: 1\r\n\r\nk", 4, false));
}

void test_http_sink_errors_propagate() {
  HttpResponseParser p;
  CollectSink sink;
  sink.bodyResult = Status::IoError;
  TEST_ASSERT_EQUAL(Status::IoError, feedAll(p, sink, "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nabcd", 2));
  TEST_ASSERT_EQUAL_STRING("ab", sink.body.c_str());
}

void test_classify_status() {
  TEST_ASSERT_TRUE(classifyStatus(200) == HttpClass::Ok);
  TEST_ASSERT_TRUE(classifyStatus(302) == HttpClass::Redirect);
  TEST_ASSERT_TRUE(classifyStatus(401) == HttpClass::AuthRequired);  // Standard Ebooks [F57]
  TEST_ASSERT_TRUE(classifyStatus(403) == HttpClass::AuthRequired);  // Feedbooks/ManyBooks
  TEST_ASSERT_TRUE(classifyStatus(404) == HttpClass::NotFound);
  TEST_ASSERT_TRUE(classifyStatus(410) == HttpClass::NotFound);
  TEST_ASSERT_TRUE(classifyStatus(429) == HttpClass::ClientError);
  TEST_ASSERT_TRUE(classifyStatus(503) == HttpClass::ServerError);
  TEST_ASSERT_TRUE(classifyStatus(42) == HttpClass::Invalid);
  TEST_ASSERT_TRUE(isRedirectStatus(301) && isRedirectStatus(308) && !isRedirectStatus(300) && !isRedirectStatus(304));
}

HttpHead redirectHead(uint16_t status, const char* location) {
  HttpHead h;
  h.status = status;
  std::snprintf(h.location, sizeof h.location, "%s", location);
  return h;
}

void test_redirects_follow_resolve_and_limit() {
  char out[kMaxUrl];
  Redirects r;
  TEST_ASSERT_TRUE(NetError::None == r.next("https://www.gutenberg.org/ebooks/55752.epub.noimages",
                                            redirectHead(302, "/cache/epub/55752/pg55752.epub"), out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/cache/epub/55752/pg55752.epub", out);
  // http -> https é permitido (o Gutenberg faz isso).
  TEST_ASSERT_TRUE(NetError::None == r.next("http://www.gutenberg.org/ebooks.opds/",
                                            redirectHead(301, "https://www.gutenberg.org/ebooks.opds/"), out, sizeof out));
  TEST_ASSERT_EQUAL_UINT8(2, r.hops());
  // https -> http não (RNF-16).
  TEST_ASSERT_TRUE(NetError::InsecureRedirect == r.next("https://h/a", redirectHead(302, "http://h/b"), out, sizeof out));
  TEST_ASSERT_TRUE(NetError::UnsupportedScheme == r.next("https://h/a", redirectHead(302, "ftp://h/b"), out, sizeof out));
  TEST_ASSERT_TRUE(NetError::MissingLocation == r.next("https://h/a", redirectHead(302, ""), out, sizeof out));
  HttpHead longLoc = redirectHead(302, "");
  longLoc.locationTooLong = true;
  TEST_ASSERT_TRUE(NetError::MissingLocation == r.next("https://h/a", longLoc, out, sizeof out));
  TEST_ASSERT_TRUE(NetError::HttpStatus == r.next("https://h/a", redirectHead(200, ""), out, sizeof out));
  TEST_ASSERT_TRUE(NetError::HttpStatus == r.next("https://h/a", redirectHead(304, "/x"), out, sizeof out));

  Redirects loop(3);
  for (int i = 0; i < 3; ++i)
    TEST_ASSERT_TRUE(NetError::None == loop.next("https://h/a", redirectHead(307, "/a"), out, sizeof out));
  TEST_ASSERT_TRUE(NetError::TooManyRedirects == loop.next("https://h/a", redirectHead(307, "/a"), out, sizeof out));
}

void test_build_get_request() {
  char req[512];
  size_t len = 0;
  Url u;
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt", u));
  // User-Agent identificável com a página do projeto, sem e-mail (termos do Gutenberg para apps OPDS).
  TEST_ASSERT_EQUAL(Status::Ok, buildGetRequest(u, "0.3.0", "application/atom+xml", req, sizeof req, len));
  TEST_ASSERT_EQUAL_STRING(
      "GET /ebooks/search.opds/?query=l.pt HTTP/1.1\r\nHost: www.gutenberg.org\r\n"
      "User-Agent: cyd-ereader/0.3.0 (+https://github.com/rodovalhofs/cyd-ereader)\r\n"
      "Accept: application/atom+xml\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
      req);
  TEST_ASSERT_EQUAL_UINT(std::strlen(req), len);
  TEST_ASSERT_EQUAL(Status::Ok, parseUrl("http://192.168.0.10:8080/opds", u));
  TEST_ASSERT_EQUAL(Status::Ok, buildGetRequest(u, "0.3.0", "*/*", req, sizeof req, len));
  TEST_ASSERT_NOT_NULL(std::strstr(req, "GET /opds HTTP/1.1\r\nHost: 192.168.0.10:8080\r\n"));
  char small[40];
  TEST_ASSERT_EQUAL(Status::Truncated, buildGetRequest(u, "0.3.0", "*/*", small, sizeof small, len));
  char ua[96];
  TEST_ASSERT_EQUAL(Status::Ok, formatUserAgent("0.3.0", ua, sizeof ua));
  TEST_ASSERT_EQUAL_STRING("cyd-ereader/0.3.0 (+https://github.com/rodovalhofs/cyd-ereader)", ua);
  TEST_ASSERT_NULL(std::strchr(ua, '@'));
  TEST_ASSERT_EQUAL_STRING("", small);
}

// ----------------------------------------------------------------------------------- Download

namespace {
using store::MemFileSystem;
const char kDest[] = "/books/Downloads/Dom Casmurro.epub";
const char kPart[] = "/books/Downloads/Dom Casmurro.epub.part";

std::string zipBody(size_t n) {
  std::string b = "PK\x03\x04";
  while (b.size() < n) b.push_back(static_cast<char>('a' + b.size() % 26));
  return b.substr(0, n);
}

std::string response200(const std::string& body, const char* type = "application/epub+zip") {
  return "HTTP/1.1 200 OK\r\nContent-Type: " + std::string(type) + "\r\nContent-Length: " + std::to_string(body.size()) +
         "\r\n\r\n" + body;
}

struct Progress {
  std::vector<std::pair<uint32_t, uint32_t>> calls;
  uint32_t cancelAt = 0xFFFFFFFF;
};
bool onProgress(uint32_t done, uint32_t total, void* ctx) {
  auto* p = static_cast<Progress*>(ctx);
  p->calls.emplace_back(done, total);
  return done < p->cancelAt;
}

// Roda uma resposta inteira pelo parser até o sink; devolve o Status final do parser.
Status run(HttpResponseParser& p, HttpBodySink& sink, const std::string& raw, size_t step) {
  p.reset();
  for (size_t i = 0; i < raw.size(); i += step) {
    const size_t n = raw.size() - i < step ? raw.size() - i : step;
    const Status st = p.feed(u8(raw) + i, n, sink);
    if (st != Status::Ok) return st;
  }
  return p.finish(sink);
}
}  // namespace

void test_download_writes_part_then_renames_with_progress() {
  MemFileSystem fs;
  Progress prog;
  DownloadOptions o;
  o.onProgress = onProgress;
  o.ctx = &prog;
  o.progressStep = 10000;
  const std::string body = zipBody(25000);
  DownloadSink sink(fs, kDest, o);
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::End, run(p, sink, response200(body), 1000));
  TEST_ASSERT_TRUE(fs.exists(kPart));
  TEST_ASSERT_FALSE(fs.exists(kDest));
  TEST_ASSERT_EQUAL(Status::Ok, sink.commit());
  std::string got;
  TEST_ASSERT_TRUE(fs.get(kDest, got));
  TEST_ASSERT_TRUE(got == body);
  TEST_ASSERT_FALSE(fs.exists(kPart));
  TEST_ASSERT_EQUAL_UINT32(25000, sink.written());
  TEST_ASSERT_TRUE(sink.committed());
  // Progresso: a cada 10.000 bytes e no fim; total = Content-Length.
  TEST_ASSERT_EQUAL_UINT(3, prog.calls.size());
  TEST_ASSERT_TRUE(prog.calls[0].first >= 10000 && prog.calls[0].first < 11000);  // pedaços de 1.000
  TEST_ASSERT_TRUE(prog.calls[1].first >= 20000 && prog.calls[1].first < 21000);
  TEST_ASSERT_EQUAL_UINT32(25000, prog.calls[2].first);
  TEST_ASSERT_EQUAL_UINT32(25000, prog.calls[2].second);
}

// Gutenberg: /ebooks/N.epub.noimages responde 302 para /cache/epub/N/pgN.epub (fase 1, §5.2).
void test_download_follows_redirect_then_chunked_body() {
  MemFileSystem fs;
  DownloadOptions o;
  DownloadSink sink(fs, kDest, o);
  HttpResponseParser p;
  Redirects redirs;
  char url[kMaxUrl] = "https://www.gutenberg.org/ebooks/55752.epub.noimages";
  TEST_ASSERT_EQUAL(Status::End,
                    run(p, sink, "HTTP/1.1 302 Found\r\nLocation: https://www.gutenberg.org/cache/epub/55752/pg55752.epub\r\n"
                                 "Content-Type: text/html; charset=iso-8859-1\r\nContent-Length: 5\r\n\r\n<a/>.",
                        7));
  TEST_ASSERT_EQUAL_UINT(0, fs.fileCount());
  TEST_ASSERT_TRUE(NetError::None == redirs.next(url, p.head(), url, sizeof url));
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/cache/epub/55752/pg55752.epub", url);
  const std::string body = zipBody(3000);
  std::string chunked = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
  for (size_t i = 0; i < body.size(); i += 1000) chunked += "3E8\r\n" + body.substr(i, 1000) + "\r\n";
  chunked += "0\r\n\r\n";
  TEST_ASSERT_EQUAL(Status::End, run(p, sink, chunked, 333));
  TEST_ASSERT_EQUAL(Status::Ok, sink.commit());
  std::string got;
  TEST_ASSERT_TRUE(fs.get(kDest, got));
  TEST_ASSERT_TRUE(got == body);
  TEST_ASSERT_EQUAL_UINT32(0, sink.total());  // chunked: total desconhecido
}

void test_download_connection_drop_leaves_nothing() {
  MemFileSystem fs;
  {
    DownloadSink sink(fs, kDest, DownloadOptions{});
    HttpResponseParser p;
    const std::string raw = response200(zipBody(5000));
    TEST_ASSERT_EQUAL(Status::Truncated, run(p, sink, raw.substr(0, raw.size() - 100), 512));
    TEST_ASSERT_TRUE(fs.exists(kPart));
    // Sem commit: o destrutor apaga o parcial.
  }
  TEST_ASSERT_FALSE(fs.exists(kPart));
  TEST_ASSERT_FALSE(fs.exists(kDest));
}

void test_download_commit_checks_content_length() {
  MemFileSystem fs;
  DownloadSink sink(fs, kDest, DownloadOptions{});
  HttpHead h;
  h.status = 200;
  h.hasContentLength = true;
  h.contentLength = 10;
  TEST_ASSERT_EQUAL(Status::Ok, sink.onHead(h));
  const std::string part = zipBody(6);
  TEST_ASSERT_EQUAL(Status::Ok, sink.onBody(u8(part), part.size()));
  TEST_ASSERT_EQUAL(Status::Truncated, sink.commit());
  TEST_ASSERT_TRUE(sink.error() == NetError::Incomplete);
  TEST_ASSERT_FALSE(fs.exists(kPart));
  TEST_ASSERT_FALSE(fs.exists(kDest));
  DownloadSink never(fs, kDest, DownloadOptions{});
  TEST_ASSERT_EQUAL(Status::Empty, never.commit());
}

void test_download_cancel_from_progress() {
  MemFileSystem fs;
  Progress prog;
  prog.cancelAt = 4096;
  DownloadOptions o;
  o.onProgress = onProgress;
  o.ctx = &prog;
  o.progressStep = 4096;
  DownloadSink sink(fs, kDest, o);
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::Empty, run(p, sink, response200(zipBody(20000)), 1024));
  TEST_ASSERT_TRUE(sink.error() == NetError::Cancelled);
  TEST_ASSERT_EQUAL_UINT(0, fs.fileCount());
}

void test_download_size_limits_and_free_space() {
  MemFileSystem fs;
  {
    DownloadOptions o;
    o.maxBytes = 1000;
    DownloadSink sink(fs, kDest, o);
    HttpResponseParser p;
    TEST_ASSERT_EQUAL(Status::NoMemory, run(p, sink, response200(zipBody(1001)), 64));
    TEST_ASSERT_TRUE(sink.error() == NetError::TooLarge);
  }
  {
    DownloadOptions o;  // sem Content-Length: corta ao passar do teto
    o.maxBytes = 1000;
    DownloadSink sink(fs, kDest, o);
    HttpResponseParser p;
    TEST_ASSERT_EQUAL(Status::NoMemory, run(p, sink, "HTTP/1.0 200 OK\r\n\r\n" + zipBody(1500), 64));
    TEST_ASSERT_TRUE(sink.error() == NetError::TooLarge);
    TEST_ASSERT_FALSE(fs.exists(kPart));
  }
  {
    DownloadOptions o;
    o.freeBytes = 4000;
    DownloadSink sink(fs, kDest, o);
    HttpResponseParser p;
    TEST_ASSERT_EQUAL(Status::NoMemory, run(p, sink, response200(zipBody(5000)), 512));
    TEST_ASSERT_TRUE(sink.error() == NetError::NoSpace);
  }
  TEST_ASSERT_EQUAL_UINT(0, fs.fileCount());
}

// O cartão fica com a mesma folga do envio (256 KB), com e sem Content-Length.
void test_download_keeps_card_reserve() {
  MemFileSystem fs;
  {
    DownloadOptions o;
    o.freeBytes = 300u * 1024u;
    DownloadSink sink(fs, kDest, o);
    HttpResponseParser p;
    TEST_ASSERT_EQUAL(Status::NoMemory, run(p, sink, response200(zipBody(50u * 1024u)), 4096));
    TEST_ASSERT_TRUE(sink.error() == NetError::NoSpace);
  }
  {
    DownloadOptions o;  // sem tamanho anunciado: corta ao invadir a reserva
    o.freeBytes = 300u * 1024u;
    DownloadSink sink(fs, kDest, o);
    HttpResponseParser p;
    TEST_ASSERT_EQUAL(Status::NoMemory, run(p, sink, "HTTP/1.0 200 OK\r\n\r\n" + zipBody(50u * 1024u), 4096));
    TEST_ASSERT_TRUE(sink.error() == NetError::NoSpace);
  }
  TEST_ASSERT_EQUAL_UINT(0, fs.fileCount());
  DownloadOptions o;
  o.freeBytes = 300u * 1024u;
  DownloadSink sink(fs, kDest, o);
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::End, run(p, sink, response200(zipBody(40u * 1024u)), 4096));
  TEST_ASSERT_EQUAL(Status::Ok, sink.commit());
}

// Corpo até o fechamento (sem Content-Length nem chunked): só o registro final do ZIP prova que o EPUB chegou
// inteiro; uma queda também fecha a conexão.
void test_download_until_close_needs_zip_end() {
  const std::string eocd = std::string("PK\x05\x06", 4) + std::string(16, '\0');
  const std::string whole = zipBody(3000) + eocd + std::string("\x00\x00", 2);
  const std::string commented = zipBody(3000) + eocd + std::string("\x05\x00", 2) + "abcde";
  struct Case { std::string body; Status st; };
  const Case cases[] = {
      {whole, Status::Ok},
      {commented, Status::Ok},
      {whole.substr(0, whole.size() - 1), Status::Truncated},  // cortou no meio do registro final
      {zipBody(3000), Status::Truncated},                      // cortou no meio do arquivo
  };
  for (const Case& c : cases) {
    for (size_t step : {1u, 7u, 100u, 4096u}) {
      MemFileSystem fs;
      DownloadSink sink(fs, kDest, DownloadOptions{});
      HttpResponseParser p;
      TEST_ASSERT_EQUAL(Status::End, run(p, sink, "HTTP/1.0 200 OK\r\n\r\n" + c.body, step));
      TEST_ASSERT_EQUAL(c.st, sink.commit());
      TEST_ASSERT_EQUAL(c.st == Status::Ok, fs.exists(kDest));
      TEST_ASSERT_FALSE(fs.exists(kPart));
      if (c.st != Status::Ok) TEST_ASSERT_TRUE(sink.error() == NetError::Incomplete);
    }
  }
  // Com Content-Length o tamanho já confere; TXT não tem como conferir.
  MemFileSystem fs;
  DownloadSink withLength(fs, kDest, DownloadOptions{});
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::End, run(p, withLength, response200(zipBody(3000)), 512));
  TEST_ASSERT_EQUAL(Status::Ok, withLength.commit());
  DownloadOptions txt;
  txt.requireZip = false;
  DownloadSink plain(fs, "/books/Downloads/a.txt", txt);
  TEST_ASSERT_EQUAL(Status::End, run(p, plain, "HTTP/1.0 200 OK\r\n\r\ntexto", 2));
  TEST_ASSERT_EQUAL(Status::Ok, plain.commit());
}

void test_download_rejects_http_errors_and_html() {
  MemFileSystem fs;
  struct Case { std::string raw; Status st; NetError err; };
  const Case cases[] = {
      {"HTTP/1.1 404 Not Found\r\nContent-Length: 3\r\n\r\nnao", Status::Unsupported, NetError::HttpStatus},
      {"HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n", Status::Unsupported, NetError::HttpStatus},
      {response200("<html>portal cativo</html>", "text/html"), Status::Unsupported, NetError::UnexpectedContent},
      {response200("nao e zip nem html", "application/octet-stream"), Status::Unsupported, NetError::UnexpectedContent},
      {"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nPK", Status::Unsupported, NetError::UnexpectedContent},
  };
  for (const Case& c : cases) {
    DownloadSink sink(fs, kDest, DownloadOptions{});
    HttpResponseParser p;
    const Status st = run(p, sink, c.raw, 3);
    Status fin = st == Status::End ? sink.commit() : st;
    TEST_ASSERT_EQUAL_MESSAGE(c.st, fin, c.raw.c_str());
    TEST_ASSERT_TRUE_MESSAGE(sink.error() == c.err, c.raw.c_str());
    TEST_ASSERT_EQUAL_UINT(0, fs.fileCount());
  }
  // requireZip = false (TXT): qualquer conteúdo que não seja HTML passa.
  DownloadOptions o;
  o.requireZip = false;
  DownloadSink sink(fs, "/books/Downloads/a.txt", o);
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::End, run(p, sink, response200("texto", "text/plain"), 2));
  TEST_ASSERT_EQUAL(Status::Ok, sink.commit());
  TEST_ASSERT_TRUE(fs.exists("/books/Downloads/a.txt"));
}

void test_download_write_failures_clean_up() {
  for (auto op : {MemFileSystem::Op::Open, MemFileSystem::Op::Write, MemFileSystem::Op::ShortWrite}) {
    MemFileSystem fs;
    fs.failNextOp(op);
    DownloadSink sink(fs, kDest, DownloadOptions{});
    HttpResponseParser p;
    Status st = run(p, sink, response200(zipBody(3000)), 1000);
    // ShortWrite: o write "dá certo" e grava menos; só o tamanho conferido no commit acusa.
    if (op == MemFileSystem::Op::ShortWrite && st == Status::End) st = sink.commit();
    TEST_ASSERT_EQUAL(Status::IoError, st);
    TEST_ASSERT_TRUE(sink.error() == NetError::WriteFailed);
    TEST_ASSERT_FALSE(fs.exists(kPart));
    TEST_ASSERT_FALSE(fs.exists(kDest));
  }
  MemFileSystem fs;  // renomeação falha no commit
  DownloadSink sink(fs, kDest, DownloadOptions{});
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::End, run(p, sink, response200(zipBody(100)), 50));
  fs.failNextOp(MemFileSystem::Op::Rename);
  TEST_ASSERT_EQUAL(Status::IoError, sink.commit());
  TEST_ASSERT_TRUE(sink.error() == NetError::WriteFailed);
  TEST_ASSERT_FALSE(fs.exists(kPart));
  TEST_ASSERT_FALSE(fs.exists(kDest));
}

void test_download_existing_destination_and_stale_part() {
  MemFileSystem fs;
  fs.put(kDest, "livro antigo");
  {
    DownloadSink sink(fs, kDest, DownloadOptions{});
    HttpResponseParser p;
    TEST_ASSERT_EQUAL(Status::IoError, run(p, sink, response200(zipBody(100)), 50));
    TEST_ASSERT_TRUE(sink.error() == NetError::Exists);
  }
  std::string got;
  TEST_ASSERT_TRUE(fs.get(kDest, got));
  TEST_ASSERT_EQUAL_STRING("livro antigo", got.c_str());
  // .part esquecido por uma queda de energia: é substituído.
  MemFileSystem fs2;
  fs2.put(kPart, std::string(9000, 'x'));
  DownloadSink sink(fs2, kDest, DownloadOptions{});
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::End, run(p, sink, response200(zipBody(100)), 50));
  TEST_ASSERT_EQUAL(Status::Ok, sink.commit());
  TEST_ASSERT_TRUE(fs2.get(kDest, got));
  TEST_ASSERT_TRUE(got == zipBody(100));
}

void test_download_path_too_long_is_clean_error() {
  MemFileSystem fs;
  const std::string longPath = "/books/" + std::string(160, 'a') + ".epub";
  DownloadSink sink(fs, longPath.c_str(), DownloadOptions{});
  HttpResponseParser p;
  TEST_ASSERT_EQUAL(Status::IoError, run(p, sink, response200(zipBody(10)), 50));
  TEST_ASSERT_TRUE(sink.error() == NetError::WriteFailed);
  TEST_ASSERT_EQUAL_UINT(0, fs.fileCount());
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse_url_https_default_port_and_target);
  RUN_TEST(test_parse_url_http_explicit_port_query_and_fragment);
  RUN_TEST(test_parse_url_empty_path_becomes_slash);
  RUN_TEST(test_parse_url_rejects_bad_input);
  RUN_TEST(test_resolve_rfc3986_table);
  RUN_TEST(test_resolve_real_catalog_links);
  RUN_TEST(test_resolve_link_upgrades_http_under_https);
  RUN_TEST(test_resolve_escapes_spaces_and_non_ascii_in_hrefs);
  RUN_TEST(test_resolve_rejects_unsupported_and_bad_base);
  RUN_TEST(test_resolve_truncates_cleanly);
  RUN_TEST(test_encode_query_component_utf8);
  RUN_TEST(test_http_real_gutenberg_response_any_split);
  RUN_TEST(test_http_chunked_with_extensions_and_trailers_any_split);
  RUN_TEST(test_http_chunked_hex_case_leading_zeros_and_bws);
  RUN_TEST(test_http_chunked_errors_are_clean);
  RUN_TEST(test_http_chunked_wins_over_content_length);
  RUN_TEST(test_http_bad_content_length_is_corrupt);
  RUN_TEST(test_http_body_until_close_and_truncated_length);
  RUN_TEST(test_http_bytes_after_end_are_ignored_and_result_is_sticky);
  RUN_TEST(test_http_skips_100_continue_and_no_body_statuses);
  RUN_TEST(test_http_redirect_head_and_sink_stop);
  RUN_TEST(test_http_long_location_and_huge_headers_are_bounded);
  RUN_TEST(test_http_rejects_non_http_and_accepts_bare_lf);
  RUN_TEST(test_http_unsupported_encodings);
  RUN_TEST(test_http_sink_errors_propagate);
  RUN_TEST(test_classify_status);
  RUN_TEST(test_redirects_follow_resolve_and_limit);
  RUN_TEST(test_build_get_request);
  RUN_TEST(test_download_writes_part_then_renames_with_progress);
  RUN_TEST(test_download_follows_redirect_then_chunked_body);
  RUN_TEST(test_download_connection_drop_leaves_nothing);
  RUN_TEST(test_download_commit_checks_content_length);
  RUN_TEST(test_download_cancel_from_progress);
  RUN_TEST(test_download_size_limits_and_free_space);
  RUN_TEST(test_download_keeps_card_reserve);
  RUN_TEST(test_download_until_close_needs_zip_end);
  RUN_TEST(test_download_rejects_http_errors_and_html);
  RUN_TEST(test_download_write_failures_clean_up);
  RUN_TEST(test_download_existing_destination_and_stale_part);
  RUN_TEST(test_download_path_too_long_is_clean_error);
  return UNITY_END();
}
