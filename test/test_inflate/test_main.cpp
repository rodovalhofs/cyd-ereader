#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "inflate/Crc32.h"
#include "inflate/Inflater.h"

using namespace cyd;
using namespace cyd::inflate;

namespace {
std::vector<uint8_t> readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path.c_str());
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Fonte em memória que entrega no máximo `chunk` bytes por leitura (exercita a borda do buffer de entrada).
class MemSource : public Source {
 public:
  MemSource(const std::vector<uint8_t>& d, size_t chunk = 4096) : d_(d), chunk_(chunk) {}
  int32_t read(uint8_t* dst, size_t n) override {
    if (failAt_ && pos_ >= failAt_) return -1;
    size_t k = d_.size() - pos_;
    if (k > n) k = n;
    if (k > chunk_) k = chunk_;
    std::memcpy(dst, d_.data() + pos_, k);
    pos_ += k;
    return static_cast<int32_t>(k);
  }
  size_t failAt_ = 0;

 private:
  const std::vector<uint8_t>& d_;
  size_t chunk_;
  size_t pos_ = 0;
};

class CollectSink : public Sink {
 public:
  bool write(const uint8_t* data, size_t n) override {
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(n <= kSegmentSize);  // saída em pedaços contíguos de no máximo um segmento
    if (keep) out.insert(out.end(), data, data + n);
    crc = crc32Update(crc, data, n);
    total += n;
    ++calls;
    return stopAfter == 0 || total < stopAfter;
  }
  std::vector<uint8_t> out;
  bool keep = true;
  uint32_t crc = 0;
  size_t total = 0;
  size_t calls = 0;
  size_t stopAfter = 0;
};

struct Fx {
  uint8_t seg[kSegments][kSegmentSize];
  Window win() { return Window{{seg[0], seg[1], seg[2], seg[3]}}; }
};
Fx* fx() {
  static Fx f;
  return &f;
}

Outcome run(const std::vector<uint8_t>& comp, CollectSink& sink, uint32_t maxOut = 0xFFFFFFFFu, size_t chunk = 4096) {
  static Inflater inf;  // estático: o estado não cabe com folga na pilha do aparelho, nem precisa
  MemSource src(comp, chunk);
  return inf.run(src, fx()->win(), sink, maxOut);
}

// Escritor de bits LSB-first para montar blocos DEFLATE à mão (códigos Huffman fixos, RFC 1951 §3.2.6).
class BitWriter {
 public:
  void bits(uint32_t v, int n) {  // valor comum (extra bits, cabeçalho): LSB primeiro
    for (int i = 0; i < n; ++i) put((v >> i) & 1);
  }
  void huff(uint32_t code, int n) {  // código Huffman: MSB primeiro
    for (int i = n - 1; i >= 0; --i) put((code >> i) & 1);
  }
  void lit(uint32_t sym) {  // símbolo de literal/comprimento fixo
    if (sym < 144) huff(0x30 + sym, 8);
    else if (sym < 256) huff(0x190 + sym - 144, 9);
    else if (sym < 280) huff(sym - 256, 7);
    else huff(0xC0 + sym - 280, 8);
  }
  void dist(uint32_t code) { huff(code, 5); }
  std::vector<uint8_t> done() {
    if (nbit_) out_.push_back(cur_);
    nbit_ = 0;
    cur_ = 0;
    return out_;
  }

 private:
  void put(uint32_t b) {
    cur_ |= static_cast<uint8_t>(b << nbit_);
    if (++nbit_ == 8) {
      out_.push_back(cur_);
      cur_ = 0;
      nbit_ = 0;
    }
  }
  std::vector<uint8_t> out_;
  uint8_t cur_ = 0;
  int nbit_ = 0;
};
}  // namespace

void test_crc32_known_values() {
  const char* s = "123456789";
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32Update(0, reinterpret_cast<const uint8_t*>(s), 9));
  // Incremental = de uma vez.
  uint32_t c = crc32Update(0, reinterpret_cast<const uint8_t*>(s), 4);
  c = crc32Update(c, reinterpret_cast<const uint8_t*>(s) + 4, 5);
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, c);
}

void test_vectors_match_size_and_crc() {
  std::ifstream list("test/test_inflate/vectors/vectors.txt");
  TEST_ASSERT_TRUE(list.good());
  std::string name;
  size_t size;
  std::string crcHex;
  int count = 0;
  while (list >> name >> size >> crcHex) {
    auto comp = readFile("test/test_inflate/vectors/" + name + ".deflate");
    for (size_t chunk : {size_t(1), size_t(7), size_t(4096)}) {
      if (chunk == 1 && comp.size() > 20000) continue;  // lento demais byte a byte
      CollectSink sink;
      sink.keep = false;
      Outcome o = run(comp, sink, 0xFFFFFFFFu, chunk);
      TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Outcome::Done), static_cast<int>(o), name.c_str());
      TEST_ASSERT_EQUAL_MESSAGE(size, sink.total, name.c_str());
      TEST_ASSERT_EQUAL_HEX32_MESSAGE(static_cast<uint32_t>(std::stoul(crcHex, nullptr, 16)), sink.crc, name.c_str());
    }
    ++count;
  }
  TEST_ASSERT_EQUAL(8, count);
}

void test_hello_fixed_exact_bytes() {
  auto comp = readFile("test/test_inflate/vectors/hello_fixed.deflate");
  CollectSink sink;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Done), static_cast<int>(run(comp, sink)));
  TEST_ASSERT_EQUAL_STRING_LEN("hello, hello, hello world", reinterpret_cast<const char*>(sink.out.data()), 25);
  TEST_ASSERT_EQUAL(25, sink.out.size());
}

void test_handmade_distance_32768_across_segments() {
  // 32768 literais (padrão conhecido) e depois um match de comprimento 258 a distância 32768.
  BitWriter w;
  w.bits(1, 1);  // BFINAL
  w.bits(1, 2);  // fixo
  for (uint32_t i = 0; i < 32768; ++i) w.lit((i * 7 + i / 256) & 0xFF);
  w.lit(285);   // comprimento 258
  w.dist(29);   // distância 24577 + 13 bits extras
  w.bits(32768 - 24577, 13);
  w.lit(256);
  auto comp = w.done();
  CollectSink sink;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Done), static_cast<int>(run(comp, sink)));
  TEST_ASSERT_EQUAL(32768 + 258, sink.out.size());
  for (uint32_t i = 0; i < 258; ++i) TEST_ASSERT_EQUAL_UINT8(sink.out[i], sink.out[32768 + i]);
}

void test_distance_beyond_output_is_corrupt() {
  BitWriter w;
  w.bits(1, 1);
  w.bits(1, 2);
  w.lit('a');
  w.lit(257);  // comprimento 3
  w.dist(1);   // distância 2 > 1 byte produzido
  w.lit(256);
  CollectSink sink;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Corrupt), static_cast<int>(run(w.done(), sink)));
}

void test_invalid_symbols_and_block_type_are_corrupt() {
  {
    BitWriter w;
    w.bits(1, 1);
    w.bits(3, 2);  // tipo de bloco reservado
    CollectSink sink;
    TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Corrupt), static_cast<int>(run(w.done(), sink)));
  }
  {
    BitWriter w;
    w.bits(1, 1);
    w.bits(1, 2);
    w.lit('a');
    w.lit(286);  // símbolo de comprimento inválido
    CollectSink sink;
    TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Corrupt), static_cast<int>(run(w.done(), sink)));
  }
  {
    BitWriter w;
    w.bits(1, 1);
    w.bits(1, 2);
    w.lit('a');
    w.lit(257);
    w.dist(30);  // código de distância inválido
    w.bits(0, 16);  // mais bits: o decodificador percorre todos os comprimentos e conclui que é inválido
    CollectSink sink;
    TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Corrupt), static_cast<int>(run(w.done(), sink)));
  }
  {
    // Bloco stored com NLEN que não é o complemento de LEN.
    std::vector<uint8_t> comp = {0x01, 0x05, 0x00, 0x00, 0x00, 'a', 'b', 'c', 'd', 'e'};
    CollectSink sink;
    TEST_ASSERT_EQUAL(static_cast<int>(Outcome::Corrupt), static_cast<int>(run(comp, sink)));
  }
}

void test_truncated_input_reports_input_ended() {
  auto comp = readFile("test/test_inflate/vectors/text_dynamic.deflate");
  comp.resize(comp.size() / 2);
  CollectSink sink;
  sink.keep = false;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::InputEnded), static_cast<int>(run(comp, sink)));
  TEST_ASSERT_TRUE(sink.total > 0);  // o que foi decodificado chegou ao sink
}

void test_output_limit_stops_exactly_at_limit() {
  auto comp = readFile("test/test_inflate/vectors/zeros_1m.deflate");  // 1 MiB em ~1 KB (razão ~1000:1)
  CollectSink sink;
  sink.keep = false;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::OutputLimit), static_cast<int>(run(comp, sink, 100000)));
  TEST_ASSERT_EQUAL(100000, sink.total);
}

void test_sink_can_stop() {
  auto comp = readFile("test/test_inflate/vectors/text_dynamic.deflate");
  CollectSink sink;
  sink.keep = false;
  sink.stopAfter = 10000;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::SinkStopped), static_cast<int>(run(comp, sink)));
  TEST_ASSERT_TRUE(sink.total >= 10000);
  TEST_ASSERT_TRUE(sink.total < 10000 + kSegmentSize + 1);
}

void test_source_io_error() {
  auto comp = readFile("test/test_inflate/vectors/text_dynamic.deflate");
  static Inflater inf;
  MemSource src(comp, 1000);
  src.failAt_ = 3000;
  CollectSink sink;
  sink.keep = false;
  TEST_ASSERT_EQUAL(static_cast<int>(Outcome::IoError), static_cast<int>(inf.run(src, fx()->win(), sink, 0xFFFFFFFFu)));
}

void test_fuzzed_streams_never_overrun() {
  // Bytes trocados ao acaso: qualquer desfecho serve, desde que termine e respeite o limite de saída.
  auto base = readFile("test/test_inflate/vectors/text_dynamic.deflate");
  uint32_t seed = 12345;
  for (int iter = 0; iter < 300; ++iter) {
    auto comp = base;
    comp.resize(1 + (seed % 3000));
    for (int k = 0; k < 8; ++k) {
      seed = seed * 1103515245u + 12345u;
      comp[(seed >> 8) % comp.size()] ^= static_cast<uint8_t>(seed >> 24);
    }
    CollectSink sink;
    sink.keep = false;
    run(comp, sink, 300000);
    TEST_ASSERT_TRUE(sink.total <= 300000);
  }
  // Ruído puro.
  for (int iter = 0; iter < 200; ++iter) {
    std::vector<uint8_t> comp(64 + iter * 7);
    for (auto& b : comp) {
      seed = seed * 1103515245u + 12345u;
      b = static_cast<uint8_t>(seed >> 24);
    }
    CollectSink sink;
    sink.keep = false;
    run(comp, sink, 300000);
    TEST_ASSERT_TRUE(sink.total <= 300000);
  }
}

void test_state_is_small() {
  // Orçamento §5.2: estado do inflate ~1 KB (uzlib); aceitamos até 2 KB com o buffer de entrada.
  printf("sizeof(Inflater) = %u bytes\n", static_cast<unsigned>(sizeof(Inflater)));
  TEST_ASSERT_TRUE(sizeof(Inflater) <= 2048);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_crc32_known_values);
  RUN_TEST(test_vectors_match_size_and_crc);
  RUN_TEST(test_hello_fixed_exact_bytes);
  RUN_TEST(test_handmade_distance_32768_across_segments);
  RUN_TEST(test_distance_beyond_output_is_corrupt);
  RUN_TEST(test_invalid_symbols_and_block_type_are_corrupt);
  RUN_TEST(test_truncated_input_reports_input_ended);
  RUN_TEST(test_output_limit_stops_exactly_at_limit);
  RUN_TEST(test_sink_can_stop);
  RUN_TEST(test_source_io_error);
  RUN_TEST(test_fuzzed_streams_never_overrun);
  RUN_TEST(test_state_is_small);
  return UNITY_END();
}
