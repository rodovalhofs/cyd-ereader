#include <unity.h>
#include <string>
#include <vector>
#include "library/FolderListing.h"
using namespace cyd;
using namespace cyd::library;
void setUp() {}
void tearDown() {}

namespace {
struct Item { std::string name; bool dir; uint32_t size; };
class FakeFs : public store::FileSystem {
 public:
  std::vector<Item> items;
  std::unique_ptr<store::File> open(const char*, store::OpenMode) override { return nullptr; }
  Status list(const char*, bool (*cb)(const store::DirEntry&, void*), void* ctx) override {
    for (auto& i : items) {
      store::DirEntry e{i.name.c_str(), i.dir, i.size};
      if (!cb(e, ctx)) break;
    }
    return Status::Ok;
  }
  bool exists(const char*) override { return true; }
  bool mkdirs(const char*) override { return true; }
  bool rename(const char*, const char*) override { return true; }
  bool remove(const char*) override { return true; }
};
}  // namespace

static void test_format() {
  TEST_ASSERT_EQUAL(BookFormat::Txt, formatFromName("a.txt"));
  TEST_ASSERT_EQUAL(BookFormat::Txt, formatFromName("A.TxT"));
  TEST_ASSERT_EQUAL(BookFormat::Epub, formatFromName("a.EPUB"));
  TEST_ASSERT_EQUAL(BookFormat::Unsupported, formatFromName("a.pdf"));
  TEST_ASSERT_EQUAL(BookFormat::Unsupported, formatFromName("txt"));
  TEST_ASSERT_EQUAL(BookFormat::Unsupported, formatFromName("a.txt.bak"));
}
static void test_order_and_filter() {
  FakeFs fs;
  fs.items = {{"zebra.txt", false, 10}, {"Árvore.txt", false, 20}, {"Sci-Fi", true, 0},
              {".hidden.txt", false, 1}, {".cache", true, 0},     {"livro.epub", false, 5},
              {"foto.jpg", false, 3},    {"Contos", true, 0},      {"Abc.TXT", false, 7}};
  char arena[256];
  Entry entries[16];
  FolderListing fl(arena, sizeof arena, entries, 16);
  TEST_ASSERT_EQUAL(Status::Ok, fl.load(fs, "/books"));
  TEST_ASSERT_EQUAL_UINT32(6, fl.count());  // desde a 0.4.0 o .epub aparece
  TEST_ASSERT_EQUAL_STRING("Contos", fl.at(0).name);
  TEST_ASSERT_EQUAL(EntryKind::Collection, fl.at(0).kind);
  TEST_ASSERT_EQUAL_STRING("Sci-Fi", fl.at(1).name);
  TEST_ASSERT_EQUAL_STRING("Abc.TXT", fl.at(2).name);
  TEST_ASSERT_EQUAL_STRING("Árvore.txt", fl.at(3).name);
  TEST_ASSERT_EQUAL_STRING("livro.epub", fl.at(4).name);
  TEST_ASSERT_EQUAL(BookFormat::Epub, fl.at(4).format);
  TEST_ASSERT_EQUAL_STRING("zebra.txt", fl.at(5).name);
  TEST_ASSERT_EQUAL(EntryKind::Book, fl.at(5).kind);
  TEST_ASSERT_EQUAL(BookFormat::Txt, fl.at(5).format);
  TEST_ASSERT_EQUAL_UINT32(10, fl.at(5).size);
}
static void test_truncated_entries() {
  FakeFs fs;
  fs.items = {{"a.txt", false, 1}, {"b.txt", false, 1}, {"c.txt", false, 1}};
  char arena[64];
  Entry entries[2];
  FolderListing fl(arena, sizeof arena, entries, 2);
  TEST_ASSERT_EQUAL(Status::Truncated, fl.load(fs, "/"));
  TEST_ASSERT_EQUAL_UINT32(2, fl.count());
  TEST_ASSERT_EQUAL_STRING("a.txt", fl.at(0).name);
}
static void test_truncated_arena() {
  FakeFs fs;
  fs.items = {{"a.txt", false, 1}, {"b.txt", false, 1}};
  char arena[8];  // cabe só um nome (6 bytes)
  Entry entries[8];
  FolderListing fl(arena, sizeof arena, entries, 8);
  TEST_ASSERT_EQUAL(Status::Truncated, fl.load(fs, "/"));
  TEST_ASSERT_EQUAL_UINT32(1, fl.count());
}
static void test_empty_and_reload() {
  FakeFs fs;
  char arena[64];
  Entry entries[4];
  FolderListing fl(arena, sizeof arena, entries, 4);
  TEST_ASSERT_EQUAL(Status::Ok, fl.load(fs, "/"));
  TEST_ASSERT_EQUAL_UINT32(0, fl.count());
  fs.items = {{"x.txt", false, 1}};
  fl.load(fs, "/");
  fl.load(fs, "/");
  TEST_ASSERT_EQUAL_UINT32(1, fl.count());
}
int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_format);
  RUN_TEST(test_order_and_filter);
  RUN_TEST(test_truncated_entries);
  RUN_TEST(test_truncated_arena);
  RUN_TEST(test_empty_and_reload);
  return UNITY_END();
}
