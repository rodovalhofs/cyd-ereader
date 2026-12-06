// Testes de lib/qr (fase 3): o QR do endereço do servidor de envio. Referência independente: matrizes do
// segno (test/fixtures/qr/segno_vectors.txt, gerado por make_vectors.py), comparadas módulo a módulo para cada
// máscara; mais o exemplo clássico de Reed-Solomon ("HELLO WORLD" 1-M) e a tabela dos bits de formato.
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "qr/QrCode.h"

using namespace cyd::qr;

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
  if (tryRead(std::string("test/fixtures/") + rel, out)) return out;
  std::string here = __FILE__;
  size_t cut = here.find_last_of("/\\");
  if (cut != std::string::npos && tryRead(here.substr(0, cut) + "/../fixtures/" + rel, out)) return out;
  TEST_FAIL_MESSAGE("fixture nao encontrada");
  return out;
}

struct Vector {
  Ecc ecc;
  int version, mask;
  std::vector<uint8_t> data;
  std::vector<std::string> rows;
};

std::vector<Vector> loadVectors() {
  const std::string text = fixture("qr/segno_vectors.txt");
  std::vector<Vector> out;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string::npos) eol = text.size();
    std::string line = text.substr(pos, eol - pos);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    pos = eol + 1;
    if (line.rfind("QR ", 0) == 0) {
      Vector v;
      char e = 0;
      int ver = 0, mask = 0;
      char hex[600] = {0};
      std::sscanf(line.c_str(), "QR %c %d %d %599s", &e, &ver, &mask, hex);
      v.ecc = e == 'L' ? Ecc::L : e == 'M' ? Ecc::M : e == 'Q' ? Ecc::Q : Ecc::H;
      v.version = ver;
      v.mask = mask;
      for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
        unsigned b = 0;
        std::sscanf(hex + i, "%2x", &b);
        v.data.push_back(uint8_t(b));
      }
      out.push_back(v);
    } else if (!line.empty() && !out.empty()) {
      out.back().rows.push_back(line);
    }
  }
  return out;
}

void test_matches_segno_module_by_module() {
  const std::vector<Vector> vs = loadVectors();
  TEST_ASSERT_TRUE(vs.size() >= 15);
  for (const Vector& v : vs) {
    QrCode q;
    TEST_ASSERT_TRUE(q.encode(v.data.data(), v.data.size(), v.ecc, v.mask));
    TEST_ASSERT_EQUAL(v.version, q.version());
    TEST_ASSERT_EQUAL(int(v.rows.size()), q.size());
    for (int y = 0; y < q.size(); ++y)
      for (int x = 0; x < q.size(); ++x) {
        char msg[96];
        std::snprintf(msg, sizeof msg, "v%d mascara %d modulo (%d,%d)", v.version, v.mask, x, y);
        TEST_ASSERT_EQUAL_MESSAGE(v.rows[size_t(y)][size_t(x)] == '1', q.module(x, y), msg);
      }
  }
}

// Exemplo clássico (Thonky): "HELLO WORLD" 1-M, 16 palavras de dados -> 10 de correção.
void test_reed_solomon_known_vector() {
  const uint8_t data[16] = {32, 91, 11, 120, 209, 114, 220, 77, 67, 64, 236, 17, 236, 17, 236, 17};
  const uint8_t want[10] = {196, 35, 39, 119, 235, 215, 231, 226, 93, 23};
  uint8_t ecc[10];
  reedSolomon(data, 16, 10, ecc);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(want, ecc, 10);
}

void test_format_bits_table() {
  // ISO/IEC 18004, tabela C.1 (já com a máscara 101010000010010).
  const uint16_t L[8] = {0x77C4, 0x72F3, 0x7DAA, 0x789D, 0x662F, 0x6318, 0x6C41, 0x6976};
  const uint16_t M[8] = {0x5412, 0x5125, 0x5E7C, 0x5B4B, 0x45F9, 0x40CE, 0x4F97, 0x4AA0};
  for (int m = 0; m < 8; ++m) {
    TEST_ASSERT_EQUAL_HEX16(L[m], formatBits(Ecc::L, m));
    TEST_ASSERT_EQUAL_HEX16(M[m], formatBits(Ecc::M, m));
  }
}

void test_capacity_and_limits() {
  TEST_ASSERT_EQUAL(17, QrCode::capacity(1, Ecc::L));
  TEST_ASSERT_EQUAL(14, QrCode::capacity(1, Ecc::M));
  TEST_ASSERT_EQUAL(26, QrCode::capacity(2, Ecc::M));
  TEST_ASSERT_EQUAL(134, QrCode::capacity(6, Ecc::L));
  TEST_ASSERT_EQUAL(106, QrCode::capacity(6, Ecc::M));
  QrCode q;
  std::string big(135, 'a');
  TEST_ASSERT_FALSE(q.encodeText(big.c_str(), Ecc::L));
  TEST_ASSERT_FALSE(q.encodeText("x", Ecc::M, 8));
  // O endereço mais longo possível do servidor (IPv4 de 15 dígitos) cabe numa versão 2-M.
  TEST_ASSERT_TRUE(q.encodeText("http://255.255.255.255/", Ecc::M));
  TEST_ASSERT_EQUAL(2, q.version());
  TEST_ASSERT_EQUAL(25, q.size());
  TEST_ASSERT_FALSE(q.module(-1, 0));
  TEST_ASSERT_FALSE(q.module(25, 0));
}

void test_auto_mask_is_minimum_penalty() {
  QrCode best;
  TEST_ASSERT_TRUE(best.encodeText("http://192.168.0.23/", Ecc::M));
  for (int m = 0; m < 8; ++m) {
    QrCode q;
    TEST_ASSERT_TRUE(q.encodeText("http://192.168.0.23/", Ecc::M, m));
    TEST_ASSERT_TRUE(best.penalty() <= q.penalty());
  }
  TEST_ASSERT_TRUE(best.mask() >= 0 && best.mask() < 8);
}

void test_finder_patterns_present() {
  QrCode q;
  TEST_ASSERT_TRUE(q.encodeText("http://cyd-ereader.local/", Ecc::M));
  const int s = q.size();
  for (int i = 0; i < 7; ++i) {
    TEST_ASSERT_TRUE(q.module(i, 0));          // borda de cima do localizador superior esquerdo
    TEST_ASSERT_TRUE(q.module(s - 1 - i, 0));  // superior direito
    TEST_ASSERT_TRUE(q.module(0, s - 1 - i));  // inferior esquerdo
  }
  TEST_ASSERT_FALSE(q.module(7, 0));  // separador
  TEST_ASSERT_TRUE(q.module(8, s - 8));  // módulo escuro fixo
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_matches_segno_module_by_module);
  RUN_TEST(test_reed_solomon_known_vector);
  RUN_TEST(test_format_bits_table);
  RUN_TEST(test_capacity_and_limits);
  RUN_TEST(test_auto_mask_is_minimum_penalty);
  RUN_TEST(test_finder_patterns_present);
  return UNITY_END();
}
