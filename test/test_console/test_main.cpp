// test_console — leitor de linhas e interpretação dos comandos seriais da bancada (bench/benchb/heap/help).
#include <unity.h>

#include <cstdio>
#include <cstring>

#include "diag/Console.h"

using namespace cyd::diag;

void setUp() {}
void tearDown() {}

static void feed(LineReader& r, const char* s, int* lines = nullptr) {
  for (; *s; ++s)
    if (r.push(*s) && lines) ++*lines;
}

static void test_line_reader_splits_on_cr_lf() {
  LineReader r;
  int n = 0;
  feed(r, "heap\r\n", &n);
  TEST_ASSERT_EQUAL_INT(1, n);  // \r\n conta uma linha só
  TEST_ASSERT_EQUAL_STRING("heap", r.line());
  feed(r, "help\n", &n);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_EQUAL_STRING("help", r.line());
}

static void test_line_reader_drops_overlong_line() {
  LineReader r;
  int n = 0;
  for (size_t i = 0; i < LineReader::kMax + 10; ++i) r.push('a');
  feed(r, "\n", &n);
  TEST_ASSERT_EQUAL_INT(0, n);  // linha longa demais é descartada inteira
  feed(r, "heap\n", &n);
  TEST_ASSERT_EQUAL_INT(1, n);
  TEST_ASSERT_EQUAL_STRING("heap", r.line());
}

static void test_simple_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("help", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Help), static_cast<int>(c.kind));
  TEST_ASSERT_TRUE(parseCommand("  heap  ", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Heap), static_cast<int>(c.kind));
  TEST_ASSERT_FALSE(parseCommand("xyz", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Unknown), static_cast<int>(c.kind));
  TEST_ASSERT_TRUE(parseCommand("", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::None), static_cast<int>(c.kind));
}

static void test_irq_and_sleep_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("irq", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Irq), static_cast<int>(c.kind));
  TEST_ASSERT_TRUE(parseCommand(" sleep ", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Sleep), static_cast<int>(c.kind));
  TEST_ASSERT_FALSE(parseCommand("sleepy", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Unknown), static_cast<int>(c.kind));
}

static void test_line_reader_reports_cr_terminator() {
  // O OTA le o binario direto da serial depois da linha "OTA ...": se ela terminou em CR, o LF do CRLF
  // ainda esta a caminho e nao pode virar o 1o byte da imagem.
  LineReader r;
  int n = 0;
  feed(r, "OTA 10 x\r", &n);
  TEST_ASSERT_EQUAL_INT(1, n);
  TEST_ASSERT_TRUE(r.endedWithCr());
  feed(r, "\nPING\n", &n);
  TEST_ASSERT_EQUAL_INT(2, n);
  TEST_ASSERT_FALSE(r.endedWithCr());
}

static void test_bench_page_limit() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("bench /books/a.txt 65535", c));  // limite do histograma da bancada
  TEST_ASSERT_EQUAL_UINT32(65535, c.pages);
  TEST_ASSERT_FALSE(parseCommand("bench /books/a.txt 65536", c));
}

static void test_bench_path_with_spaces() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("bench /books/Machado de Assis/Dom Casmurro.txt 50", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Bench), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL_STRING("/books/Machado de Assis/Dom Casmurro.txt", c.path);
  TEST_ASSERT_EQUAL_UINT32(50, c.pages);
  TEST_ASSERT_EQUAL_UINT32(0, c.offset);  // sem deslocamento: início do livro (comparável entre builds)
}

static void test_bench_quoted_path_and_offset() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("benchb \"/books/a b/2001.txt\" 20 123456", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::BenchBack), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL_STRING("/books/a b/2001.txt", c.path);
  TEST_ASSERT_EQUAL_UINT32(20, c.pages);
  TEST_ASSERT_EQUAL_UINT32(123456, c.offset);
  // Sem aspas, também aceita o deslocamento depois de n.
  TEST_ASSERT_TRUE(parseCommand("bench /books/x.txt 5 99", c));
  TEST_ASSERT_EQUAL_STRING("/books/x.txt", c.path);
  TEST_ASSERT_EQUAL_UINT32(5, c.pages);
  TEST_ASSERT_EQUAL_UINT32(99, c.offset);
}

static void test_bench_errors() {
  Command c;
  TEST_ASSERT_FALSE(parseCommand("bench /books/x.txt", c));  // falta n
  TEST_ASSERT_FALSE(parseCommand("bench 10", c));            // falta caminho
  TEST_ASSERT_FALSE(parseCommand("bench /books/x.txt 0", c));  // n >= 1
  TEST_ASSERT_FALSE(parseCommand("bench \"/books/x.txt 10", c));  // aspas sem fechar
}

static void test_tap_command() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("tap 120 300", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Tap), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL_INT16(120, c.x);
  TEST_ASSERT_EQUAL_INT16(300, c.y);
  TEST_ASSERT_TRUE(parseCommand("tap 0 0", c));
  TEST_ASSERT_TRUE(parseCommand("tap 239 319", c));
  TEST_ASSERT_FALSE(parseCommand("tap 240 10", c));  // fora da tela
  TEST_ASSERT_FALSE(parseCommand("tap 10 320", c));
  TEST_ASSERT_FALSE(parseCommand("tap 10", c));
  TEST_ASSERT_FALSE(parseCommand("tap 10 20 30 40", c));
  TEST_ASSERT_FALSE(parseCommand("tap -1 20", c));
  // Tempo com o dedo na tela (tocar e segurar): opcional, 1..5000 ms; sem ele, toque curto.
  TEST_ASSERT_TRUE(parseCommand("tap 120 300", c));
  TEST_ASSERT_EQUAL_UINT32(0, c.holdMs);
  TEST_ASSERT_TRUE(parseCommand("tap 10 20 800", c));
  TEST_ASSERT_EQUAL_UINT32(800, c.holdMs);
  TEST_ASSERT_FALSE(parseCommand("tap 10 20 0", c));
  TEST_ASSERT_FALSE(parseCommand("tap 10 20 5001", c));
}

static void test_shot_ldr_and_font_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("shot", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Shot), static_cast<int>(c.kind));
  TEST_ASSERT_FALSE(parseCommand("shot x", c));
  TEST_ASSERT_TRUE(parseCommand("ldr", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Ldr), static_cast<int>(c.kind));
  TEST_ASSERT_TRUE(parseCommand("fonte ram", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Font), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL(static_cast<int>(FontMem::Ram), static_cast<int>(c.fontMem));
  TEST_ASSERT_TRUE(parseCommand("fonte flash", c));
  TEST_ASSERT_EQUAL(static_cast<int>(FontMem::Flash), static_cast<int>(c.fontMem));
  TEST_ASSERT_FALSE(parseCommand("fonte sd", c));
  TEST_ASSERT_FALSE(parseCommand("fonte", c));
  TEST_ASSERT_TRUE(parseCommand("glifos lgfx", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Glyphs), static_cast<int>(c.kind));
  TEST_ASSERT_FALSE(c.fastGlyphs);
  TEST_ASSERT_TRUE(parseCommand("glifos rapido", c));
  TEST_ASSERT_TRUE(c.fastGlyphs);
  TEST_ASSERT_FALSE(parseCommand("glifos", c));
  TEST_ASSERT_FALSE(parseCommand("glifos turbo", c));
}

static void test_put_command() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("put /.cyd/themes/natal/theme.txt 512 0123456789ABCDEF0123456789abcdef", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Put), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL_STRING("/.cyd/themes/natal/theme.txt", c.path);
  TEST_ASSERT_EQUAL_UINT32(512, c.bytes);
  TEST_ASSERT_EQUAL_STRING("0123456789abcdef0123456789abcdef", c.md5);  // minúsculo
  // Caminho com espaços.
  TEST_ASSERT_TRUE(parseCommand("put /books/Meus Livros/a b.txt 3 d41d8cd98f00b204e9800998ecf8427e", c));
  TEST_ASSERT_EQUAL_STRING("/books/Meus Livros/a b.txt", c.path);
  TEST_ASSERT_EQUAL_UINT32(3, c.bytes);
}

static void test_put_errors() {
  Command c;
  const char* md5 = "d41d8cd98f00b204e9800998ecf8427e";
  char line[128];
  snprintf(line, sizeof line, "put books/a.txt 3 %s", md5);  // caminho relativo
  TEST_ASSERT_FALSE(parseCommand(line, c));
  snprintf(line, sizeof line, "put /books/../x 3 %s", md5);  // ".."
  TEST_ASSERT_FALSE(parseCommand(line, c));
  snprintf(line, sizeof line, "put /books/ 3 %s", md5);  // diretório
  TEST_ASSERT_FALSE(parseCommand(line, c));
  snprintf(line, sizeof line, "put /books/a.txt 0 %s", md5);  // vazio
  TEST_ASSERT_FALSE(parseCommand(line, c));
  snprintf(line, sizeof line, "put /books/a.txt 16777217 %s", md5);  // > 16 MB
  TEST_ASSERT_FALSE(parseCommand(line, c));
  TEST_ASSERT_FALSE(parseCommand("put /books/a.txt 3 d41d8cd98f00b204e9800998ecf8427", c));   // md5 curto
  TEST_ASSERT_FALSE(parseCommand("put /books/a.txt 3 g41d8cd98f00b204e9800998ecf8427e", c));  // não hex
  TEST_ASSERT_FALSE(parseCommand("put 3 d41d8cd98f00b204e9800998ecf8427e", c));               // sem caminho
  // ".." só é recusado como componente inteiro.
  snprintf(line, sizeof line, "put /books/a..b.txt 3 %s", md5);
  TEST_ASSERT_TRUE(parseCommand(line, c));
}

// ---- Fase 3: modo rede -----------------------------------------------------------------------------

static void test_wifi_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("wifi scan", c));
  TEST_ASSERT_TRUE(c.kind == CmdKind::Wifi && c.wifiOp == WifiOp::Scan);
  TEST_ASSERT_TRUE(parseCommand("wifi status", c));
  TEST_ASSERT_TRUE(c.wifiOp == WifiOp::Status);
  TEST_ASSERT_TRUE(parseCommand("wifi join Casa minha senha secreta", c));
  TEST_ASSERT_TRUE(c.wifiOp == WifiOp::Join);
  TEST_ASSERT_EQUAL_STRING("Casa", c.ssid);
  TEST_ASSERT_EQUAL_STRING("minha senha secreta", c.secret);  // o resto da linha
  TEST_ASSERT_TRUE(parseCommand("wifi join \"Rede da Sala\" \"  com espa\xC3\xA7os  \"", c));
  TEST_ASSERT_EQUAL_STRING("Rede da Sala", c.ssid);
  TEST_ASSERT_EQUAL_STRING("  com espa\xC3\xA7os  ", c.secret);
  TEST_ASSERT_TRUE(parseCommand("wifi join \"a\\\"b\"", c));  // aspas escapadas; sem senha = rede aberta
  TEST_ASSERT_EQUAL_STRING("a\"b", c.ssid);
  TEST_ASSERT_EQUAL_STRING("", c.secret);
  TEST_ASSERT_TRUE(parseCommand("wifi forget Rede da Sala", c));
  TEST_ASSERT_TRUE(c.wifiOp == WifiOp::Forget);
  TEST_ASSERT_EQUAL_STRING("Rede da Sala", c.ssid);
  TEST_ASSERT_FALSE(parseCommand("wifi join", c));
  TEST_ASSERT_FALSE(parseCommand("wifi join \"sem fim", c));
  TEST_ASSERT_FALSE(parseCommand("wifi join 123456789012345678901234567890123 x", c));  // SSID > 32
  TEST_ASSERT_FALSE(parseCommand("wifi jion Casa senha", c));
  TEST_ASSERT_EQUAL_STRING("", c.secret);  // erro: nada da senha fica no Command
  TEST_ASSERT_FALSE(parseCommand("wifi scan agora", c));
  TEST_ASSERT_TRUE(isSecretLine("  wifi jion Casa senha"));
  TEST_ASSERT_TRUE(isSecretLine("wifi"));
  TEST_ASSERT_FALSE(isSecretLine("wifix"));
  TEST_ASSERT_FALSE(isSecretLine("heap"));
  parseCommand("wifi join a b", c);
  wipeCommand(c);
  TEST_ASSERT_EQUAL_STRING("", c.secret);
}

static void test_net_opds_recv_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("net get https://www.gutenberg.org/ebooks.opds/", c));
  TEST_ASSERT_TRUE(c.kind == CmdKind::NetGet);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks.opds/", c.url);
  TEST_ASSERT_FALSE(parseCommand("net get", c));
  TEST_ASSERT_FALSE(parseCommand("net put x", c));
  TEST_ASSERT_FALSE(parseCommand("net get a b", c));
  TEST_ASSERT_TRUE(parseCommand("opds https://x/feed", c));
  TEST_ASSERT_TRUE(c.kind == CmdKind::Opds);
  TEST_ASSERT_EQUAL(Command::kOpdsDefault, c.count);
  TEST_ASSERT_TRUE(parseCommand("opds https://x/feed 25", c));
  TEST_ASSERT_EQUAL(25, c.count);
  TEST_ASSERT_FALSE(parseCommand("opds https://x/feed 0", c));
  TEST_ASSERT_FALSE(parseCommand("opds https://x/feed 33", c));
  TEST_ASSERT_FALSE(parseCommand("opds", c));
  TEST_ASSERT_TRUE(parseCommand("recv on", c));
  TEST_ASSERT_TRUE(c.kind == CmdKind::Recv && c.on);
  TEST_ASSERT_TRUE(parseCommand("recv off", c));
  TEST_ASSERT_FALSE(c.on);
  TEST_ASSERT_FALSE(parseCommand("recv", c));
  TEST_ASSERT_FALSE(parseCommand("recv talvez", c));
}

// A linha do "wifi join" fica no buffer do LineReader até a próxima: wipe() apaga tudo (inclusive o resto de
// uma linha mais longa anterior).
void test_line_reader_wipe_erases_secret() {
  LineReader r;
  bool done = false;
  for (const char* p = "wifi join casa segredo123\n"; *p; ++p) done = r.push(*p);
  TEST_ASSERT_TRUE(done);
  TEST_ASSERT_TRUE(isSecretLine(r.line()));
  r.wipe();
  const char* buf = r.line();
  for (size_t i = 0; i <= LineReader::kMax; ++i) TEST_ASSERT_EQUAL_CHAR(0, buf[i]);
  for (const char* p = "heap\n"; *p; ++p) done = r.push(*p);  // continua funcionando
  TEST_ASSERT_TRUE(done);
  TEST_ASSERT_EQUAL_STRING("heap", r.line());
}

// Fase 5: marcadores e biblioteca pelo console.
static void test_bookmark_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("bm add", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Bookmark), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL(static_cast<int>(BmOp::Add), static_cast<int>(c.bmOp));
  TEST_ASSERT_TRUE(parseCommand("bm list", c));
  TEST_ASSERT_EQUAL(static_cast<int>(BmOp::List), static_cast<int>(c.bmOp));
  TEST_ASSERT_TRUE(parseCommand("bm go 3", c));
  TEST_ASSERT_EQUAL(static_cast<int>(BmOp::Go), static_cast<int>(c.bmOp));
  TEST_ASSERT_EQUAL_UINT32(3, c.index);
  TEST_ASSERT_TRUE(parseCommand("  bm   del  12 ", c));
  TEST_ASSERT_EQUAL(static_cast<int>(BmOp::Del), static_cast<int>(c.bmOp));
  TEST_ASSERT_EQUAL_UINT32(12, c.index);
  TEST_ASSERT_FALSE(parseCommand("bm", c));
  TEST_ASSERT_FALSE(parseCommand("bm go", c));
  TEST_ASSERT_FALSE(parseCommand("bm go 0", c));  // a lista começa em 1
  TEST_ASSERT_FALSE(parseCommand("bm del x", c));
  TEST_ASSERT_FALSE(parseCommand("bm add 1", c));
  TEST_ASSERT_FALSE(parseCommand("bm apagar 1", c));
}

static void test_library_commands() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("lib sort recent", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Library), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL(static_cast<int>(LibOp::Sort), static_cast<int>(c.libOp));
  TEST_ASSERT_EQUAL(static_cast<int>(LibSortKey::Recent), static_cast<int>(c.libSort));
  TEST_ASSERT_TRUE(parseCommand("lib sort title", c));
  TEST_ASSERT_EQUAL(static_cast<int>(LibSortKey::Title), static_cast<int>(c.libSort));
  TEST_ASSERT_TRUE(parseCommand("lib sort author", c));
  TEST_ASSERT_EQUAL(static_cast<int>(LibSortKey::Author), static_cast<int>(c.libSort));
  TEST_ASSERT_TRUE(parseCommand("lib list", c));
  TEST_ASSERT_EQUAL(static_cast<int>(LibOp::List), static_cast<int>(c.libOp));
  TEST_ASSERT_FALSE(parseCommand("lib", c));
  TEST_ASSERT_FALSE(parseCommand("lib sort", c));
  TEST_ASSERT_FALSE(parseCommand("lib sort data", c));
  TEST_ASSERT_FALSE(parseCommand("lib sort title x", c));
  TEST_ASSERT_FALSE(parseCommand("lib list 2", c));
}

static void test_clock_command() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("hora", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::Clock), static_cast<int>(c.kind));
  TEST_ASSERT_FALSE(c.setClock);
  TEST_ASSERT_TRUE(parseCommand("hora 1796083200", c));
  TEST_ASSERT_TRUE(c.setClock);
  TEST_ASSERT_EQUAL_UINT32(1796083200u, c.epoch);
  TEST_ASSERT_FALSE(parseCommand("hora 12:30", c));
  TEST_ASSERT_FALSE(parseCommand("hora 99999999999", c));
}

static void test_book_end_command() {
  Command c;
  TEST_ASSERT_TRUE(parseCommand("fim", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::BookEnd), static_cast<int>(c.kind));
  TEST_ASSERT_TRUE(parseCommand("  fim  ", c));
  TEST_ASSERT_EQUAL(static_cast<int>(CmdKind::BookEnd), static_cast<int>(c.kind));
  TEST_ASSERT_FALSE(parseCommand("fim 3", c));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_line_reader_splits_on_cr_lf);
  RUN_TEST(test_line_reader_drops_overlong_line);
  RUN_TEST(test_simple_commands);
  RUN_TEST(test_bench_path_with_spaces);
  RUN_TEST(test_bench_quoted_path_and_offset);
  RUN_TEST(test_bench_errors);
  RUN_TEST(test_irq_and_sleep_commands);
  RUN_TEST(test_line_reader_reports_cr_terminator);
  RUN_TEST(test_bench_page_limit);
  RUN_TEST(test_tap_command);
  RUN_TEST(test_shot_ldr_and_font_commands);
  RUN_TEST(test_put_command);
  RUN_TEST(test_put_errors);
  RUN_TEST(test_wifi_commands);
  RUN_TEST(test_net_opds_recv_commands);
  RUN_TEST(test_line_reader_wipe_erases_secret);
  RUN_TEST(test_bookmark_commands);
  RUN_TEST(test_library_commands);
  RUN_TEST(test_clock_command);
  RUN_TEST(test_book_end_command);
  return UNITY_END();
}
