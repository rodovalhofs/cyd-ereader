// test_console — leitor de linhas e interpretação dos comandos seriais da bancada (bench/benchb/heap/help).
#include <unity.h>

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
  return UNITY_END();
}
