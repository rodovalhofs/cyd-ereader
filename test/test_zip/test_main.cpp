#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "inflate/Crc32.h"
#include "zip/Zip.h"

using namespace cyd;
using namespace cyd::zip;

namespace {
std::vector<uint8_t> readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path.c_str());
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

class BytesFile : public store::File {
 public:
  explicit BytesFile(std::vector<uint8_t> d) : d_(std::move(d)) {}
  int32_t read(uint8_t* dst, size_t n) override {
    ++reads;
    if (failReads) return -1;
    size_t left = pos_ < d_.size() ? d_.size() - pos_ : 0;
    size_t k = n < left ? n : left;
    if (k) std::memcpy(dst, d_.data() + pos_, k);
    pos_ += k;
    bytesRead += k;
    return static_cast<int32_t>(k);
  }
  int32_t write(const uint8_t*, size_t) override { return -1; }
  bool seek(uint32_t p) override {
    if (p > d_.size()) return false;
    pos_ = p;
    return true;
  }
  uint32_t position() const override { return static_cast<uint32_t>(pos_); }
  uint32_t size() const override { return static_cast<uint32_t>(d_.size()); }
  bool flush() override { return true; }
  int reads = 0;
  size_t bytesRead = 0;
  bool failReads = false;

 private:
  std::vector<uint8_t> d_;
  size_t pos_ = 0;
};

BytesFile corpus(const char* name) { return BytesFile(readFile(std::string("test/fixtures/epub/") + name)); }

class StringSink : public inflate::Sink {
 public:
  bool write(const uint8_t* d, size_t n) override {
    s.append(reinterpret_cast<const char*>(d), n);
    return true;
  }
  std::string s;
};

struct Ws {
  uint8_t seg[inflate::kSegments][inflate::kSegmentSize];
  inflate::Inflater inf;
  Archive zip;
  inflate::Window win() { return inflate::Window{{seg[0], seg[1], seg[2], seg[3]}}; }
};
Ws& ws() {
  static Ws w;
  return w;
}

std::string extractName(store::File& f, const char* name, ExtractStatus expect = ExtractStatus::Ok) {
  Archive& a = ws().zip;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(a.open(f)));
  Entry e;
  TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Status::Ok), static_cast<int>(a.find(name, e)), name);
  StringSink sink;
  ExtractResult r = extract(f, e, ws().inf, ws().win(), sink);
  TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(expect), static_cast<int>(r.status), name);
  TEST_ASSERT_EQUAL(sink.s.size(), r.produced);
  return sink.s;
}

struct Seen {
  std::vector<std::string> names;
  std::vector<Entry> entries;
};
bool collect(const char* name, size_t len, const Entry& e, void* ctx) {
  auto* s = static_cast<Seen*>(ctx);
  TEST_ASSERT_EQUAL(std::strlen(name), len);
  s->names.emplace_back(name);
  s->entries.push_back(e);
  return true;
}
}  // namespace

void test_opens_valid_epub_and_extracts_container() {
  BytesFile f = corpus("v01_epub2_ncx.epub");
  std::string c = extractName(f, "META-INF/container.xml");
  TEST_ASSERT_TRUE(c.find("rootfile") != std::string::npos);
  Entry e;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::NotFound), static_cast<int>(ws().zip.find("nao/existe.xhtml", e)));
}

void test_rejects_non_zip_inputs() {
  for (const char* n : {"r10_arquivo_zero_bytes.epub", "r09_nao_e_zip.epub", "r07_zip_truncado.epub"}) {
    BytesFile f = corpus(n);
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Status::Corrupt), static_cast<int>(ws().zip.open(f)), n);
  }
}

void test_empty_zip_opens_with_zero_entries() {
  BytesFile f = corpus("r08_zip_vazio.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  TEST_ASSERT_EQUAL(0, ws().zip.entryCount());
  Entry e;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::NotFound), static_cast<int>(ws().zip.find("mimetype", e)));
}

void test_corrupt_central_directory_is_corrupt() {
  BytesFile f = corpus("r13_diretorio_central_corrompido.epub");
  Status st = ws().zip.open(f);
  if (st == Status::Ok) {
    Entry e;
    st = ws().zip.find("META-INF/container.xml", e);
  }
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(st));
}

void test_eocd_with_64k_comment_is_found_reading_in_small_blocks() {
  BytesFile f = corpus("v14_comentario_eocd_64k.epub");
  std::string c = extractName(f, "META-INF/container.xml");
  TEST_ASSERT_TRUE(c.find("rootfile") != std::string::npos);
}

void test_stored_entries_and_data_descriptors() {
  for (const char* n : {"v07_entradas_stored.epub", "v08_data_descriptor_deflate.epub",
                        "v09_data_descriptor_stored_sem_assinatura.epub", "v15_extra_local_difere_central.epub"}) {
    BytesFile f = corpus(n);
    std::string c = extractName(f, "META-INF/container.xml");
    TEST_ASSERT_TRUE_MESSAGE(c.find("rootfile") != std::string::npos, n);
  }
}

void test_zip64_records() {
  BytesFile f = corpus("v12_zip64.epub");
  std::string c = extractName(f, "OEBPS/capitulo02.xhtml");
  TEST_ASSERT_EQUAL(1179, c.size());
}

void test_scan_lists_entries_and_skips_unsafe_names() {
  BytesFile f = corpus("d14_path_traversal.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  Seen seen;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.scan(collect, &seen)));
  TEST_ASSERT_EQUAL(7, seen.names.size());  // as 4 entradas que escapam da raiz não aparecem
  for (auto& n : seen.names) TEST_ASSERT_TRUE_MESSAGE(n.find("..") == std::string::npos && n[0] != '/', n.c_str());
  Entry e;
  for (const char* bad : {"../../evil.xhtml", "/absoluto.xhtml", "..\\..\\windows.xhtml", "OEBPS/../../fora.xhtml"})
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Status::NotFound), static_cast<int>(ws().zip.find(bad, e)), bad);
}

void test_is_safe_name() {
  TEST_ASSERT_TRUE(isSafeName("OEBPS/cap1.xhtml", 16));
  TEST_ASSERT_TRUE(isSafeName("a..b/c", 6));
  TEST_ASSERT_FALSE(isSafeName("", 0));
  TEST_ASSERT_FALSE(isSafeName("../x", 4));
  TEST_ASSERT_FALSE(isSafeName("a/../x", 6));
  TEST_ASSERT_FALSE(isSafeName("a/..", 4));
  TEST_ASSERT_FALSE(isSafeName("/x", 2));
  TEST_ASSERT_FALSE(isSafeName("a\\b", 3));
  TEST_ASSERT_FALSE(isSafeName("C:x", 3));
  TEST_ASSERT_FALSE(isSafeName("a\0b", 3));
}

void test_giant_name_is_skipped_without_overflow() {
  BytesFile f = corpus("v23_nome_entrada_gigante.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  Seen seen;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.scan(collect, &seen)));
  for (auto& n : seen.names) TEST_ASSERT_TRUE(n.size() <= kMaxName);
  std::string c = extractName(f, "META-INF/container.xml");
  TEST_ASSERT_TRUE(c.find("rootfile") != std::string::npos);
}

void test_duplicate_name_returns_first() {
  BytesFile f = corpus("v20_entrada_duplicada.epub");
  std::string c = extractName(f, "OEBPS/capitulo02.xhtml");
  TEST_ASSERT_EQUAL(1179, c.size());
}

void test_encrypted_entry_is_refused() {
  BytesFile f = corpus("r12_zip_criptografado.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  Entry e;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.find("META-INF/container.xml", e)));
  TEST_ASSERT_TRUE(e.encrypted());
  StringSink sink;
  TEST_ASSERT_EQUAL(static_cast<int>(ExtractStatus::Encrypted),
                    static_cast<int>(extract(f, e, ws().inf, ws().win(), sink).status));
  TEST_ASSERT_EQUAL(0, sink.s.size());
}

void test_crc_mismatch_delivers_data_and_flags() {
  BytesFile f = corpus("d11_crc_errado.epub");
  std::string c = extractName(f, "OEBPS/capitulo02.xhtml", ExtractStatus::CrcMismatch);
  TEST_ASSERT_TRUE(c.find("</html>") != std::string::npos);
}

void test_unknown_method_is_unsupported() {
  BytesFile f = corpus("d13_metodo_compressao_desconhecido.epub");
  extractName(f, "OEBPS/capitulo02.xhtml", ExtractStatus::Unsupported);
}

void test_bomb_declared_too_large_is_refused_before_inflating() {
  BytesFile f = corpus("d12_zip_bomb_30mb.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  Entry e;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.find("OEBPS/capitulo02.xhtml", e)));
  StringSink sink;
  ExtractResult r = extract(f, e, ws().inf, ws().win(), sink);
  TEST_ASSERT_EQUAL(static_cast<int>(ExtractStatus::TooLarge), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(0, r.produced);
}

void test_ratio_limit_truncates_output() {
  BytesFile f = corpus("d08_paragrafo_gigante_3mb.epub");  // 3 MB em 18 KB (razão ~174:1)
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  Entry e;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.find("OEBPS/capitulo02.xhtml", e)));
  {  // Limites padrão: o piso de 4 MB deixa passar 3 MB.
    StringSink sink;
    ExtractResult r = extract(f, e, ws().inf, ws().win(), sink);
    TEST_ASSERT_EQUAL(static_cast<int>(ExtractStatus::Ok), static_cast<int>(r.status));
    TEST_ASSERT_EQUAL(3146956, r.produced);
  }
  {
    Limits lim;
    lim.ratioFloor = 1u << 20;  // 1 MB de piso: 18.068 × 100 = 1.806.800 bytes no máximo
    StringSink sink;
    ExtractResult r = extract(f, e, ws().inf, ws().win(), sink, lim);
    TEST_ASSERT_EQUAL(static_cast<int>(ExtractStatus::Truncated), static_cast<int>(r.status));
    TEST_ASSERT_EQUAL(1806800, r.produced);
  }
}

void test_lying_declared_size_never_exceeds_declared() {
  BytesFile f = corpus("d15_tamanho_declarado_mentiroso.epub");
  std::string c = extractName(f, "OEBPS/capitulo02.xhtml", ExtractStatus::Truncated);
  TEST_ASSERT_EQUAL(100, c.size());
}

void test_io_error_while_extracting() {
  BytesFile f = corpus("v01_epub2_ncx.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.open(f)));
  Entry e;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(ws().zip.find("OEBPS/content.opf", e)));
  f.failReads = true;
  StringSink sink;
  TEST_ASSERT_EQUAL(static_cast<int>(ExtractStatus::IoError), static_cast<int>(extract(f, e, ws().inf, ws().win(), sink).status));
}

void test_fuzzed_archives_never_crash() {
  auto base = readFile("test/fixtures/epub/v01_epub2_ncx.epub");
  uint32_t seed = 777;
  for (int iter = 0; iter < 400; ++iter) {
    auto d = base;
    for (int k = 0; k < 6; ++k) {
      seed = seed * 1103515245u + 12345u;
      // Concentra as trocas no fim (diretório central e EOCD), onde moram os campos de tamanho/offset.
      size_t at = d.size() - 1 - ((seed >> 8) % (iter % 2 ? d.size() : 400));
      d[at] ^= static_cast<uint8_t>(seed >> 24);
    }
    BytesFile f(d);
    if (ws().zip.open(f) != Status::Ok) continue;
    Seen seen;
    ws().zip.scan(collect, &seen);
    for (auto& e : seen.entries) {
      StringSink sink;
      Limits lim;
      lim.maxOutput = 200000;
      ExtractResult r = extract(f, e, ws().inf, ws().win(), sink, lim);
      TEST_ASSERT_TRUE(r.produced <= 200000);
    }
  }
}

void test_memory_is_bounded() {
  printf("sizeof(Archive) = %u bytes\n", static_cast<unsigned>(sizeof(Archive)));
  TEST_ASSERT_TRUE(sizeof(Archive) <= 1024);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_opens_valid_epub_and_extracts_container);
  RUN_TEST(test_rejects_non_zip_inputs);
  RUN_TEST(test_empty_zip_opens_with_zero_entries);
  RUN_TEST(test_corrupt_central_directory_is_corrupt);
  RUN_TEST(test_eocd_with_64k_comment_is_found_reading_in_small_blocks);
  RUN_TEST(test_stored_entries_and_data_descriptors);
  RUN_TEST(test_zip64_records);
  RUN_TEST(test_scan_lists_entries_and_skips_unsafe_names);
  RUN_TEST(test_is_safe_name);
  RUN_TEST(test_giant_name_is_skipped_without_overflow);
  RUN_TEST(test_duplicate_name_returns_first);
  RUN_TEST(test_encrypted_entry_is_refused);
  RUN_TEST(test_crc_mismatch_delivers_data_and_flags);
  RUN_TEST(test_unknown_method_is_unsupported);
  RUN_TEST(test_bomb_declared_too_large_is_refused_before_inflating);
  RUN_TEST(test_ratio_limit_truncates_output);
  RUN_TEST(test_lying_declared_size_never_exceeds_declared);
  RUN_TEST(test_io_error_while_extracting);
  RUN_TEST(test_fuzzed_archives_never_crash);
  RUN_TEST(test_memory_is_bounded);
  return UNITY_END();
}
