// Testes de lib/recv (fase 3, envio de livros pelo Wi-Fi): nomes FAT32 com a regra do site
// (site/test/fatname.test.js), parser da requisição HTTP com corte em qualquer ponto, o arquivo recebido em
// streaming (.part, tamanho, cartão cheio, cancelamento) e as rotas/utilidades do servidor.
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "inflate/Crc32.h"
#include "inflate/Inflater.h"
#include "recv/FatName.h"
#include "recv/HttpRequest.h"
#include "recv/Routes.h"
#include "recv/Upload.h"
#include "recv/generated/RecvPage.h"
#include "store/MemFileSystem.h"

using namespace cyd;
using namespace cyd::recv;

namespace {

std::string seg(const std::string& in) {
  char out[1100];
  sanitizeSegment(in.data(), in.size(), out, sizeof out);
  return out;
}

std::string safe(const std::string& in) {
  char out[1100];
  safeFileName(in.data(), in.size(), out, sizeof out);
  return out;
}

std::string coll(const std::string& in, Status* st = nullptr) {
  char out[200];
  const Status s = parseCollection(in.data(), in.size(), out, sizeof out);
  if (st) *st = s;
  return out;
}

const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

// ---- FatName (mesmos casos de site/test/fatname.test.js) -------------------------------------------

void test_forbidden_become_underscore() { TEST_ASSERT_EQUAL_STRING("a_b_c_d_e_f_g_h_i_j", seg("a\\b/c:d*e?f\"g<h>i|j").c_str()); }

void test_controls_spaces_dots() {
  TEST_ASSERT_EQUAL_STRING("Meu livro bom", seg("  ..Meu\tlivro\n  bom...  ").c_str());
  TEST_ASSERT_EQUAL_STRING("", seg("....").c_str());
  // NBSP e espaço ideográfico também são \s no JS.
  TEST_ASSERT_EQUAL_STRING("a b", seg("a\xC2\xA0\xE3\x80\x80 b").c_str());
}

void test_nfd_is_composed() {
  // "Coração" em NFD (c + U+0327, a + U+0303) vira NFC, como o normalize("NFC") da página.
  TEST_ASSERT_EQUAL_STRING("Cora\xC3\xA7\xC3\xA3o", seg("Corac\xCC\xA7" "a\xCC\x83o").c_str());
  TEST_ASSERT_EQUAL_STRING("\xC3\x89" "dipo", seg("E\xCC\x81" "dipo").c_str());
}

void test_reserved_names() {
  TEST_ASSERT_EQUAL_STRING("_CON", seg("CON").c_str());
  TEST_ASSERT_EQUAL_STRING("_lpt1", seg("lpt1").c_str());
  TEST_ASSERT_EQUAL_STRING("console", seg("console").c_str());
  TEST_ASSERT_EQUAL_STRING("_nul", seg(" nul. ").c_str());  // depois de aparar
}

void test_invalid_utf8_becomes_underscore() {
  TEST_ASSERT_EQUAL_STRING("a_b", seg("a\xFF" "b").c_str());
  TEST_ASSERT_EQUAL_STRING("a\xEF\xBF\xBD" "b", seg("a\xEF\xBF\xBD" "b").c_str());  // U+FFFD legítimo fica
}

void test_extension_and_book_files() {
  size_t base;
  char ext[16];
  splitExtension("Dom.Casmurro.TXT", 16, base, ext, sizeof ext);
  TEST_ASSERT_EQUAL(12, base);
  TEST_ASSERT_EQUAL_STRING(".txt", ext);
  splitExtension(".hidden", 7, base, ext, sizeof ext);
  TEST_ASSERT_EQUAL(7, base);
  TEST_ASSERT_EQUAL_STRING("", ext);
  TEST_ASSERT_EQUAL_STRING("Livro_.epub", safe("Livro?.EPUB").c_str());
  TEST_ASSERT_EQUAL_STRING("___.txt", safe("???.txt").c_str());
  TEST_ASSERT_EQUAL_STRING("book.txt", safe("  .txt").c_str());
  TEST_ASSERT_TRUE(isBookFile("a.TXT", 5));
  TEST_ASSERT_TRUE(isBookFile("a.epub", 6));
  TEST_ASSERT_TRUE(isBookFile("a.CYDQ", 6));
  TEST_ASSERT_FALSE(isBookFile("a.cbz", 5));  // o navegador converte antes de enviar
  TEST_ASSERT_FALSE(isBookFile("a.pdf", 5));
  TEST_ASSERT_FALSE(isBookFile("a.mobi", 6));
  TEST_ASSERT_FALSE(isBookFile("txt", 3));
  TEST_ASSERT_FALSE(isBookFile("a.epub.part", 11));
}

void test_collections() {
  TEST_ASSERT_EQUAL_STRING("Cl\xC3\xA1ssicos/Machado/Contos", coll(" Cl\xC3\xA1ssicos / Machado\\Contos ").c_str());
  TEST_ASSERT_EQUAL_STRING("", coll("").c_str());
  TEST_ASSERT_EQUAL_STRING("a/b", coll("a/../b").c_str());  // ".." vira vazio: nada sai de /books
  TEST_ASSERT_EQUAL_STRING("etc", coll("/../../etc").c_str());
  Status st;
  coll("a/b/c/d/e", &st);
  TEST_ASSERT_EQUAL(Status::Unsupported, st);
  coll("a/b/c/d", &st);
  TEST_ASSERT_EQUAL(Status::Ok, st);
}

void test_upload_path_basic_and_suffix() {
  store::MemFileSystem fs;
  char out[200];
  TEST_ASSERT_EQUAL(Status::Ok, buildUploadPath(fs, "Cl\xC3\xA1ssicos", "Dom Casmurro.TXT", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("/books/Cl\xC3\xA1ssicos/Dom Casmurro.txt", out);
  TEST_ASSERT_EQUAL(Status::Ok, buildUploadPath(fs, "", "x.txt", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("/books/x.txt", out);
  fs.put("/books/x.txt", "1");
  fs.put("/books/x (2).txt.part", "1");  // outro envio em andamento
  TEST_ASSERT_EQUAL(Status::Ok, buildUploadPath(fs, "", "x.txt", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("/books/x (3).txt", out);
}

void test_upload_path_length_limit() {
  store::MemFileSystem fs;
  char out[200];
  std::string longName;
  for (int i = 0; i < 200; ++i) longName += "\xC3\xA7";  // "ç" x 200
  longName += ".epub";
  TEST_ASSERT_EQUAL(Status::Ok, buildUploadPath(fs, "Cole\xC3\xA7\xC3\xA3o", longName.c_str(), out, sizeof out));
  TEST_ASSERT_TRUE(std::strlen(out) <= kMaxUploadPath);
  TEST_ASSERT_EQUAL_STRING(".epub", out + std::strlen(out) - 5);
  // Não parte o "ç" (2 bytes) ao cortar.
  const char* name = std::strrchr(out, '/') + 1;
  TEST_ASSERT_EQUAL(0, (std::strlen(name) - 5) % 2);
  // Emoji (4 bytes) não é partido.
  std::string emo;
  for (int i = 0; i < 80; ++i) emo += "\xF0\x9F\x98\x80";
  emo += ".txt";
  TEST_ASSERT_EQUAL(Status::Ok, buildUploadPath(fs, "", emo.c_str(), out, sizeof out));
  name = std::strrchr(out, '/') + 1;
  TEST_ASSERT_EQUAL(0, (std::strlen(name) - 4) % 4);
  // Coleção que não deixa lugar nem para 1 caractere.
  std::string huge(150, 'a');
  TEST_ASSERT_EQUAL(Status::Truncated, buildUploadPath(fs, huge.c_str(), "x.epub", out, sizeof out));
}

void test_upload_path_truncation_trims_tail() {
  store::MemFileSystem fs;
  char out[200];
  // Base que, cortada, terminaria em espaço/ponto: o fim é aparado (como o JS).
  std::string name = std::string(139, 'a') + ". b.txt";  // /books/ = 7 B; sobra 154-7-1-4 = 142 p/ a base
  TEST_ASSERT_EQUAL(Status::Ok, buildUploadPath(fs, "", name.c_str(), out, sizeof out));
  const std::string got = out;
  TEST_ASSERT_EQUAL_STRING(".txt", got.substr(got.size() - 4).c_str());
  TEST_ASSERT_NOT_EQUAL(' ', got[got.size() - 5]);
  TEST_ASSERT_NOT_EQUAL('.', got[got.size() - 5]);
}

// ---- RequestParser -----------------------------------------------------------------------------------

const char* kPut =
    "PUT /api/upload?col=Cl%C3%A1ssicos&name=Dom%20Casmurro.txt HTTP/1.1\r\n"
    "Host: 192.168.0.20\r\n"
    "User-Agent: Mozilla/5.0 (X11) muito longo " "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\r\n"
    "Content-Type: application/octet-stream\r\n"
    "Content-Length: 11\r\n"
    "\r\n"
    "hello world";

void test_request_whole() {
  RequestParser p;
  size_t used = 0;
  const std::string s = kPut;
  TEST_ASSERT_EQUAL(Status::End, p.feed(u8(s), s.size(), used));
  TEST_ASSERT_EQUAL_STRING("hello world", s.substr(used).c_str());
  TEST_ASSERT_EQUAL(Method::Put, p.head().method);
  TEST_ASSERT_EQUAL_STRING("/api/upload?col=Cl%C3%A1ssicos&name=Dom%20Casmurro.txt", p.head().target);
  TEST_ASSERT_EQUAL_STRING("192.168.0.20", p.head().host);
  TEST_ASSERT_TRUE(p.head().hasContentLength);
  TEST_ASSERT_EQUAL(11, p.head().contentLength);
  TEST_ASSERT_FALSE(p.head().chunked);
}

// Corte em qualquer ponto: dois pedaços [0, k) e [k, n) dão o mesmo resultado e o mesmo corpo.
void test_request_split_anywhere() {
  const std::string s = kPut;
  for (size_t k = 0; k <= s.size(); ++k) {
    RequestParser p;
    size_t used = 0;
    std::string body;
    Status st = p.feed(u8(s), k, used);
    if (st == Status::End) {
      body = s.substr(used, k - used) + s.substr(k);
    } else {
      TEST_ASSERT_EQUAL(Status::Ok, st);
      st = p.feed(u8(s) + k, s.size() - k, used);
      TEST_ASSERT_EQUAL(Status::End, st);
      body = s.substr(k + used);
    }
    TEST_ASSERT_EQUAL_STRING("hello world", body.c_str());
    TEST_ASSERT_EQUAL(11, p.head().contentLength);
  }
  // Byte a byte.
  RequestParser p;
  size_t i = 0, used = 0;
  for (; i < s.size(); ++i)
    if (p.feed(u8(s) + i, 1, used) == Status::End) break;
  TEST_ASSERT_EQUAL_STRING("hello world", s.substr(i + 1).c_str());
}

Status parseAll(const std::string& s, RequestParser& p) {
  size_t used = 0;
  return p.feed(u8(s), s.size(), used);
}

void test_request_errors() {
  RequestParser p;
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET / HTTP/1.1\r\n\r\n", p));  // sem Host
  TEST_ASSERT_EQUAL(400, p.errorStatus());
  p.reset();
  TEST_ASSERT_EQUAL(Status::End, parseAll("GET / HTTP/1.0\r\n\r\n", p));  // 1.0 sem Host é aceito
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET / HTTP/2.0\r\nHost: a\r\n\r\n", p));
  TEST_ASSERT_EQUAL(505, p.errorStatus());
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET http://x/ HTTP/1.1\r\nHost: a\r\n\r\n", p));  // forma absoluta
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("PUT / HTTP/1.1\r\nHost: a\r\nContent-Length: 1x\r\n\r\n", p));
  TEST_ASSERT_EQUAL(400, p.errorStatus());
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt,
                    parseAll("PUT / HTTP/1.1\r\nHost: a\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n", p));
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("PUT / HTTP/1.1\r\nHost: a\r\nContent-Length: 99999999999\r\n\r\n", p));
  TEST_ASSERT_EQUAL(413, p.errorStatus());
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", p));
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET / HTTP/1.1\r\nHost: a\r\n folded\r\n\r\n", p));
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET / HTTP/1.1\r\nHost: a\r\nExpect: tea\r\n\r\n", p));
  TEST_ASSERT_EQUAL(417, p.errorStatus());
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET /a\rb HTTP/1.1\r\n", p));
  // Alvo longo demais.
  p.reset();
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll("GET /" + std::string(kMaxTarget, 'a') + " HTTP/1.1\r\n", p));
  TEST_ASSERT_EQUAL(414, p.errorStatus());
  // Cabeçalhos demais.
  p.reset();
  std::string big = "GET / HTTP/1.1\r\nHost: a\r\n";
  while (big.size() < kMaxRequestHead + 10) big += "X-Junk: 0123456789012345678901234567890123456789\r\n";
  TEST_ASSERT_EQUAL(Status::Corrupt, parseAll(big, p));
  TEST_ASSERT_EQUAL(431, p.errorStatus());
  // Depois de um erro, continua em erro.
  size_t used = 9;
  TEST_ASSERT_EQUAL(Status::Corrupt, p.feed(u8(std::string("x")), 1, used));
  TEST_ASSERT_EQUAL(0, used);
}

void test_request_flags() {
  RequestParser p;
  TEST_ASSERT_EQUAL(Status::End,
                    parseAll("PUT /api/upload HTTP/1.1\nHOST: Cyd-Ereader.local\nTransfer-Encoding: chunked\n"
                             "Expect: 100-Continue\n\n",
                             p));  // LF sozinho é tolerado
  TEST_ASSERT_TRUE(p.head().chunked);
  TEST_ASSERT_TRUE(p.head().expectContinue);
  TEST_ASSERT_FALSE(p.head().hasContentLength);
  TEST_ASSERT_EQUAL_STRING("cyd-ereader.local", p.head().host);
  p.reset();
  TEST_ASSERT_EQUAL(Status::End, parseAll("OPTIONS * HTTP/1.1\r\nHost: a\r\n\r\n", p));
  TEST_ASSERT_EQUAL(Method::Options, p.head().method);
  p.reset();
  TEST_ASSERT_EQUAL(Status::End, parseAll("DELETE /x HTTP/1.1\r\nHost: a\r\n\r\n", p));
  TEST_ASSERT_EQUAL(Method::Other, p.head().method);
}

// ---- Upload --------------------------------------------------------------------------------------------

std::string payload(size_t n) {
  std::string s(n, '\0');
  for (size_t i = 0; i < n; ++i) s[i] = char('a' + (i * 7) % 26);
  return s;
}

void test_upload_streams_in_any_cut() {
  const std::string data = payload(10000);
  for (size_t k : {size_t(1), size_t(7), size_t(4095), size_t(4096), size_t(4097), size_t(9999), size_t(10000)}) {
    store::MemFileSystem fs;
    uint8_t stage[4096];
    Upload up(fs, stage, sizeof stage);
    UploadLimits lim;
    TEST_ASSERT_EQUAL(UploadError::None, up.begin("Cl\xC3\xA1ssicos", "Dom Casmurro.TXT", 10000, lim));
    TEST_ASSERT_EQUAL_STRING("/books/Cl\xC3\xA1ssicos/Dom Casmurro.txt", up.path());
    TEST_ASSERT_EQUAL_STRING("Dom Casmurro.txt", up.name());
    std::string tmp;
    TEST_ASSERT_TRUE(fs.get("/books/Cl\xC3\xA1ssicos/Dom Casmurro.txt.part", tmp));
    for (size_t off = 0; off < data.size(); off += k) {
      const size_t n = std::min(k, data.size() - off);
      TEST_ASSERT_EQUAL(UploadError::None, up.write(u8(data) + off, n));
    }
    TEST_ASSERT_EQUAL(UploadError::None, up.finish());
    std::string got;
    TEST_ASSERT_TRUE(fs.get("/books/Cl\xC3\xA1ssicos/Dom Casmurro.txt", got));
    TEST_ASSERT_TRUE(got == data);
    TEST_ASSERT_FALSE(fs.get("/books/Cl\xC3\xA1ssicos/Dom Casmurro.txt.part", tmp));
  }
}

void test_upload_rejections() {
  store::MemFileSystem fs;
  Upload up(fs, nullptr, 0);
  UploadLimits lim;
  TEST_ASSERT_EQUAL(UploadError::BadExtension, up.begin("", "virus.exe", 10, lim));
  TEST_ASSERT_EQUAL(UploadError::BadExtension, up.begin("", "a.epub.part", 10, lim));
  TEST_ASSERT_EQUAL(UploadError::BadName, up.begin("", "", 10, lim));
  TEST_ASSERT_EQUAL(UploadError::Empty, up.begin("", "a.txt", 0, lim));
  TEST_ASSERT_EQUAL(UploadError::TooLarge, up.begin("", "a.txt", lim.maxBytes + 1, lim));
  TEST_ASSERT_EQUAL(UploadError::BadCollection, up.begin("a/b/c/d/e", "a.txt", 10, lim));
  lim.freeBytes = 300 * 1024;  // reserva de 256 KB: sobram 44 KB
  TEST_ASSERT_EQUAL(UploadError::NoSpace, up.begin("", "a.txt", 50 * 1024, lim));
  TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.txt", 40 * 1024, lim));
  up.abort();
  TEST_ASSERT_EQUAL(0, fs.fileCount());
  // Path traversal: tudo fica dentro de /books.
  lim.freeBytes = 0;
  TEST_ASSERT_EQUAL(UploadError::None, up.begin("../../.cyd", "../../settings.txt", 3, lim));
  TEST_ASSERT_EQUAL_STRING("/books/cyd/_.._settings.txt", up.path());
  up.abort();
  TEST_ASSERT_EQUAL(UploadError::None, up.begin("..", "..\\..\\x.txt", 3, lim));
  TEST_ASSERT_EQUAL_STRING("/books/_.._x.txt", up.path());
  TEST_ASSERT_EQUAL(0, std::strncmp(up.path(), "/books/", 7));
  TEST_ASSERT_NULL(std::strstr(up.path() + 7, "/"));
  up.abort();
}

void test_upload_too_much_and_incomplete() {
  store::MemFileSystem fs;
  Upload up(fs, nullptr, 0);
  UploadLimits lim;
  TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.txt", 5, lim));
  TEST_ASSERT_EQUAL(UploadError::TooLarge, up.write(u8(std::string("123456")), 6));
  TEST_ASSERT_FALSE(up.active());
  TEST_ASSERT_EQUAL(0, fs.fileCount());
  TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.txt", 5, lim));
  TEST_ASSERT_EQUAL(UploadError::None, up.write(u8(std::string("123")), 3));
  TEST_ASSERT_EQUAL(UploadError::Incomplete, up.finish());  // a conexão caiu no meio
  TEST_ASSERT_EQUAL(0, fs.fileCount());
}

void test_upload_card_full_and_errors() {
  const std::string data = payload(9000);
  {  // cartão cheio no meio (write curto/erro)
    store::MemFileSystem fs;
    uint8_t stage[4096];
    Upload up(fs, stage, sizeof stage);
    TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.epub", 9000, UploadLimits{}));
    fs.failNextOp(store::MemFileSystem::Op::Write, 1);  // o 2º bloco de 4 KB falha
    UploadError e = UploadError::None;
    for (size_t off = 0; off < data.size() && e == UploadError::None; off += 1000)
      e = up.write(u8(data) + off, std::min<size_t>(1000, data.size() - off));
    TEST_ASSERT_EQUAL(UploadError::Write, e);
    TEST_ASSERT_EQUAL(507, httpStatus(e));
    TEST_ASSERT_EQUAL(0, fs.fileCount());
  }
  {  // o cartão "aceita" e grava metade: o tamanho conferido no fim pega
    store::MemFileSystem fs;
    Upload up(fs, nullptr, 0);
    TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.epub", 9000, UploadLimits{}));
    fs.failNextOp(store::MemFileSystem::Op::ShortWrite);
    TEST_ASSERT_EQUAL(UploadError::None, up.write(u8(data), 9000));
    TEST_ASSERT_EQUAL(UploadError::Write, up.finish());
    TEST_ASSERT_EQUAL(0, fs.fileCount());
  }
  {  // flush falha
    store::MemFileSystem fs;
    Upload up(fs, nullptr, 0);
    TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.epub", 3, UploadLimits{}));
    TEST_ASSERT_EQUAL(UploadError::None, up.write(u8(data), 3));
    fs.failNextOp(store::MemFileSystem::Op::Flush);
    TEST_ASSERT_EQUAL(UploadError::Write, up.finish());
    TEST_ASSERT_EQUAL(0, fs.fileCount());
  }
  {  // não abre o .part
    store::MemFileSystem fs;
    Upload up(fs, nullptr, 0);
    fs.failNextOp(store::MemFileSystem::Op::Open);
    TEST_ASSERT_EQUAL(UploadError::Open, up.begin("", "a.epub", 3, UploadLimits{}));
  }
  {  // destruído no meio (Concluir/desconexão): o parcial some
    store::MemFileSystem fs;
    {
      Upload up(fs, nullptr, 0);
      TEST_ASSERT_EQUAL(UploadError::None, up.begin("X", "a.epub", 3, UploadLimits{}));
      up.write(u8(data), 1);
    }
    std::string tmp;
    TEST_ASSERT_FALSE(fs.get("/books/X/a.epub.part", tmp));
  }
}

void test_upload_never_overwrites() {
  store::MemFileSystem fs;
  fs.put("/books/a.txt", "antigo");  // (no FAT o exists() não diferencia caixa; o MemFileSystem sim)
  Upload up(fs, nullptr, 0);
  TEST_ASSERT_EQUAL(UploadError::None, up.begin("", "a.TXT", 4, UploadLimits{}));
  TEST_ASSERT_EQUAL_STRING("/books/a (2).txt", up.path());
  up.write(u8(std::string("novo")), 4);
  TEST_ASSERT_EQUAL(UploadError::None, up.finish());
  std::string old;
  TEST_ASSERT_TRUE(fs.get("/books/a.txt", old));
  TEST_ASSERT_EQUAL_STRING("antigo", old.c_str());
}

// ---- Rotas e utilidades -------------------------------------------------------------------------------

void test_routes() {
  const char* k = "0427";
  TEST_ASSERT_EQUAL(Route::Page, route(Method::Get, "/", k));
  TEST_ASSERT_EQUAL(Route::Page, route(Method::Head, "/?x=1", k));
  TEST_ASSERT_EQUAL(Route::Page, route(Method::Get, "/?k=0427", k));
  TEST_ASSERT_EQUAL(Route::Info, route(Method::Get, "/api/info?k=0427", k));
  TEST_ASSERT_EQUAL(Route::List, route(Method::Get, "/api/list?k=0427&col=a", k));
  TEST_ASSERT_EQUAL(Route::Upload, route(Method::Put, "/api/upload?col=&name=a.txt&k=0427", k));
  TEST_ASSERT_EQUAL(Route::MethodNotAllowed, route(Method::Post, "/api/upload", k));
  TEST_ASSERT_EQUAL(Route::MethodNotAllowed, route(Method::Put, "/", k));
  TEST_ASSERT_EQUAL(Route::Favicon, route(Method::Get, "/favicon.ico", k));
  TEST_ASSERT_EQUAL(Route::NotFound, route(Method::Get, "/../sd/x", k));
  TEST_ASSERT_EQUAL(Route::NotFound, route(Method::Get, "/api/info/", k));
  // Sem o código certo, nenhuma rota /api/* responde (outro aparelho da rede local não grava nem lista).
  TEST_ASSERT_EQUAL(Route::Forbidden, route(Method::Get, "/api/info", k));
  TEST_ASSERT_EQUAL(Route::Forbidden, route(Method::Get, "/api/list?col=a&k=0426", k));
  TEST_ASSERT_EQUAL(Route::Forbidden, route(Method::Put, "/api/upload?k=04270&name=a.txt", k));
  TEST_ASSERT_EQUAL(Route::Forbidden, route(Method::Put, "/api/upload?k=&name=a.txt", k));
  TEST_ASSERT_EQUAL(Route::Forbidden, route(Method::Get, "/api/info?k=", ""));
  TEST_ASSERT_EQUAL(Route::Forbidden, route(Method::Get, "/api/info?k=0427", nullptr));
  const char* q = nullptr;
  TEST_ASSERT_EQUAL(9, splitTarget("/api/list?col=a", &q));
  TEST_ASSERT_EQUAL_STRING("col=a", q);
}

void test_host_allowed() {
  TEST_ASSERT_TRUE(hostAllowed("192.168.0.20", "192.168.0.20"));
  TEST_ASSERT_TRUE(hostAllowed("192.168.0.20:80", "192.168.0.20"));
  TEST_ASSERT_TRUE(hostAllowed("cyd-ereader.local", "192.168.0.20"));
  TEST_ASSERT_TRUE(hostAllowed("CYD-EREADER.LOCAL.", "192.168.0.20"));
  TEST_ASSERT_TRUE(hostAllowed("cyd-ereader", nullptr));
  TEST_ASSERT_FALSE(hostAllowed("evil.example", "192.168.0.20"));          // DNS rebinding
  TEST_ASSERT_FALSE(hostAllowed("192.168.0.20:8080", "192.168.0.20"));
  TEST_ASSERT_FALSE(hostAllowed("192.168.0.2", "192.168.0.20"));
  TEST_ASSERT_FALSE(hostAllowed("", "192.168.0.20"));
}

void test_query_and_decode() {
  char out[64];
  TEST_ASSERT_TRUE(queryParam("col=Cl%C3%A1ssicos&name=Dom+Casmurro.txt", "name", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("Dom Casmurro.txt", out);
  TEST_ASSERT_TRUE(queryParam("col=Cl%C3%A1ssicos&name=x", "col", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("Cl\xC3\xA1ssicos", out);
  TEST_ASSERT_TRUE(queryParam("col=&name=x", "col", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_TRUE(queryParam("flag", "flag", out, sizeof out));
  TEST_ASSERT_FALSE(queryParam("collection=a", "col", out, sizeof out));
  TEST_ASSERT_FALSE(queryParam("name=%00x", "name", out, sizeof out));  // NUL embutido
  TEST_ASSERT_FALSE(queryParam("name=%0a", "name", out, sizeof out));   // controle
  TEST_ASSERT_FALSE(queryParam("name=%G1", "name", out, sizeof out));
  TEST_ASSERT_FALSE(queryParam("name=%4", "name", out, sizeof out));
  TEST_ASSERT_FALSE(queryParam("name=0123456789", "name", out, 5));     // não cabe
  TEST_ASSERT_TRUE(percentDecode("a+b%2B", 6, out, sizeof out, false));
  TEST_ASSERT_EQUAL_STRING("a+b+", out);
  // Opcional: ausente vale (""), inválido ou longo demais não cai no padrão em silêncio.
  std::strcpy(out, "lixo");
  TEST_ASSERT_TRUE(optionalParam("name=a.txt", "col", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_TRUE(optionalParam(nullptr, "col", out, sizeof out));
  TEST_ASSERT_TRUE(optionalParam("collection=x&col=Contos", "col", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("Contos", out);
  TEST_ASSERT_FALSE(optionalParam("col=%0a", "col", out, sizeof out));
  const std::string longCol = "name=a&col=" + std::string(80, 'x');  // não cabe em out
  TEST_ASSERT_FALSE(optionalParam(longCol.c_str(), "col", out, sizeof out));
}

// .part esquecido por uma queda de energia some; o resto (livros, .part fora de /books, pastas ocultas, nomes
// parecidos) fica.
void test_remove_stale_parts() {
  store::MemFileSystem fs;
  fs.put("/books/a.epub.part", "x");
  fs.put("/books/a.epub", "livro");
  fs.put("/books/Downloads/Dom Casmurro.epub.part", "x");
  fs.put("/books/Downloads/Dom Casmurro.epub", "livro");
  fs.put("/books/C1/C2/C3/C4/fundo.txt.part", "x");     // 4 níveis de coleção: alcançado
  fs.put("/books/C1/C2/C3/C4/C5/alem.txt.part", "x");  // passou do limite: fica
  fs.put("/books/.oculta/x.part", "x");
  fs.put("/books/partes.txt", "livro");
  fs.put("/books/.part", "x");
  fs.put("/books/b.part.txt", "livro");
  fs.put("/outra/z.part", "x");
  for (int i = 0; i < 5; ++i) fs.put("/books/Muitos/" + std::to_string(i) + ".txt.part", "x");  // mais que uma volta
  TEST_ASSERT_EQUAL_UINT16(8, removeStaleParts(fs));
  TEST_ASSERT_FALSE(fs.exists("/books/a.epub.part"));
  TEST_ASSERT_FALSE(fs.exists("/books/Downloads/Dom Casmurro.epub.part"));
  TEST_ASSERT_FALSE(fs.exists("/books/C1/C2/C3/C4/fundo.txt.part"));
  TEST_ASSERT_FALSE(fs.exists("/books/Muitos/4.txt.part"));
  for (const char* keep : {"/books/a.epub", "/books/Downloads/Dom Casmurro.epub", "/books/C1/C2/C3/C4/C5/alem.txt.part",
                           "/books/.oculta/x.part", "/books/partes.txt", "/books/.part", "/books/b.part.txt",
                           "/outra/z.part"})
    TEST_ASSERT_TRUE_MESSAGE(fs.exists(keep), keep);
  TEST_ASSERT_EQUAL_UINT16(0, removeStaleParts(fs));
  store::MemFileSystem empty;  // sem /books: nada a fazer
  TEST_ASSERT_EQUAL_UINT16(0, removeStaleParts(empty));
}

void test_json_escape() {
  char out[64];
  TEST_ASSERT_EQUAL(20, jsonEscape("a\"b\\c\nd\x01", out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("a\\\"b\\\\c\\u000ad\\u0001", out);
  TEST_ASSERT_EQUAL(0, jsonEscape("abcdef", out, 4));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_EQUAL_STRING("Not Found", reasonPhrase(404));
  TEST_ASSERT_EQUAL_STRING("Insufficient Storage", reasonPhrase(507));
}


// A página embutida (generated/RecvPage.h) é o gzip do lib/recv/web/index.html atual: descomprime com o
// próprio lib/inflate, confere CRC32/ISIZE do trailer e compara byte a byte com o HTML.
bool readFile(const std::string& path, std::string& out) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  out.clear();
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return true;
}

struct MemSource : inflate::Source {
  const uint8_t* p;
  size_t n;
  int32_t read(uint8_t* dst, size_t want) override {
    const size_t k = want < n ? want : n;
    std::memcpy(dst, p, k);
    p += k;
    n -= k;
    return int32_t(k);
  }
};
struct StrSink : inflate::Sink {
  std::string out;
  bool write(const uint8_t* d, size_t k) override {
    out.append(reinterpret_cast<const char*>(d), k);
    return true;
  }
};

void test_embedded_page_matches_source() {
  std::string html;
  std::string here = __FILE__;
  const size_t cut = here.find_last_of("/\\");
  if (!readFile("lib/recv/web/index.html", html) &&
      !(cut != std::string::npos && readFile(here.substr(0, cut) + "/../../lib/recv/web/index.html", html))) {
    TEST_FAIL_MESSAGE("lib/recv/web/index.html nao encontrado");
  }
  // O conversor de quadrinhos entra no lugar da linha de import (tools/web/embed_recv_page.py).
  std::string js;
  if (!readFile("lib/recv/web/quadrinhos.js", js) &&
      !(cut != std::string::npos && readFile(here.substr(0, cut) + "/../../lib/recv/web/quadrinhos.js", js))) {
    TEST_FAIL_MESSAGE("lib/recv/web/quadrinhos.js nao encontrado");
  }
  const size_t imp = html.find("\nimport {");
  const std::string tail = "from \"./quadrinhos.js\";\n";
  const size_t end = imp == std::string::npos ? imp : html.find(tail, imp);
  TEST_ASSERT_TRUE_MESSAGE(end != std::string::npos, "index.html sem o import do quadrinhos.js");
  html.replace(imp + 1, end + tail.size() - imp - 1, js);
  const uint8_t* gz = kRecvPageGz;
  TEST_ASSERT_TRUE(kRecvPageGzSize > 18);
  TEST_ASSERT_EQUAL_HEX8(0x1F, gz[0]);
  TEST_ASSERT_EQUAL_HEX8(0x8B, gz[1]);
  TEST_ASSERT_EQUAL_HEX8(8, gz[2]);
  TEST_ASSERT_EQUAL_HEX8(0, gz[3]);  // sem FNAME/FEXTRA: o deflate começa no byte 10
  std::vector<uint8_t> seg(inflate::kWindowSize);
  inflate::Window w{};
  for (size_t i = 0; i < inflate::kSegments; ++i) w.seg[i] = seg.data() + i * inflate::kSegmentSize;
  MemSource src;
  src.p = gz + 10;
  src.n = kRecvPageGzSize - 18;
  StrSink sink;
  inflate::Inflater inf;
  TEST_ASSERT_EQUAL(int(inflate::Outcome::Done), int(inf.run(src, w, sink, 1u << 20)));
  const uint8_t* t = gz + kRecvPageGzSize - 8;
  const uint32_t crc = uint32_t(t[0]) | uint32_t(t[1]) << 8 | uint32_t(t[2]) << 16 | uint32_t(t[3]) << 24;
  const uint32_t isize = uint32_t(t[4]) | uint32_t(t[5]) << 8 | uint32_t(t[6]) << 16 | uint32_t(t[7]) << 24;
  TEST_ASSERT_EQUAL_UINT32(sink.out.size(), isize);
  TEST_ASSERT_EQUAL_UINT32(kRecvPageHtmlSize, isize);
  TEST_ASSERT_EQUAL_HEX32(crc, inflate::crc32Update(0, reinterpret_cast<const uint8_t*>(sink.out.data()),
                                                    sink.out.size()));
  TEST_ASSERT_TRUE_MESSAGE(sink.out == html, "RecvPage.h desatualizado: rode tools/web/embed_recv_page.py");
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_forbidden_become_underscore);
  RUN_TEST(test_controls_spaces_dots);
  RUN_TEST(test_nfd_is_composed);
  RUN_TEST(test_reserved_names);
  RUN_TEST(test_invalid_utf8_becomes_underscore);
  RUN_TEST(test_extension_and_book_files);
  RUN_TEST(test_collections);
  RUN_TEST(test_upload_path_basic_and_suffix);
  RUN_TEST(test_upload_path_length_limit);
  RUN_TEST(test_upload_path_truncation_trims_tail);
  RUN_TEST(test_request_whole);
  RUN_TEST(test_request_split_anywhere);
  RUN_TEST(test_request_errors);
  RUN_TEST(test_request_flags);
  RUN_TEST(test_upload_streams_in_any_cut);
  RUN_TEST(test_upload_rejections);
  RUN_TEST(test_upload_too_much_and_incomplete);
  RUN_TEST(test_upload_card_full_and_errors);
  RUN_TEST(test_upload_never_overwrites);
  RUN_TEST(test_routes);
  RUN_TEST(test_host_allowed);
  RUN_TEST(test_query_and_decode);
  RUN_TEST(test_remove_stale_parts);
  RUN_TEST(test_json_escape);
  RUN_TEST(test_embedded_page_matches_source);
  return UNITY_END();
}
