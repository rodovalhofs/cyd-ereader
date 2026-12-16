#include <unity.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "library/Catalog.h"
#include "library/FolderListing.h"
#include "store/MemFileSystem.h"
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
  TEST_ASSERT_EQUAL(BookFormat::Comic, formatFromName("Vol 1.cydq"));  // quadrinho convertido (issue #54)
  TEST_ASSERT_EQUAL(BookFormat::Comic, formatFromName("a.CYDQ"));
  TEST_ASSERT_EQUAL(BookFormat::Unsupported, formatFromName("a.pdf"));
  TEST_ASSERT_EQUAL(BookFormat::Unsupported, formatFromName("txt"));
  TEST_ASSERT_EQUAL(BookFormat::Unsupported, formatFromName("a.txt.bak"));
}
static void test_order_and_filter() {
  FakeFs fs;
  fs.items = {{"zebra.txt", false, 10}, {"Árvore.txt", false, 20}, {"Sci-Fi", true, 0},
              {".hidden.txt", false, 1}, {".cache", true, 0},     {"livro.epub", false, 5},
              {"foto.jpg", false, 3},    {"Contos", true, 0},      {"Abc.TXT", false, 7},
              {"manga.cydq", false, 9}};
  char arena[256];
  Entry entries[16];
  FolderListing fl(arena, sizeof arena, entries, 16);
  TEST_ASSERT_EQUAL(Status::Ok, fl.load(fs, "/books"));
  TEST_ASSERT_EQUAL_UINT32(7, fl.count());  // desde a 0.4.0 o .epub aparece; o .cydq desde a 1.2.0
  TEST_ASSERT_EQUAL_STRING("Contos", fl.at(0).name);
  TEST_ASSERT_EQUAL(EntryKind::Collection, fl.at(0).kind);
  TEST_ASSERT_EQUAL_STRING("Sci-Fi", fl.at(1).name);
  TEST_ASSERT_EQUAL_STRING("Abc.TXT", fl.at(2).name);
  TEST_ASSERT_EQUAL_STRING("Árvore.txt", fl.at(3).name);
  TEST_ASSERT_EQUAL_STRING("livro.epub", fl.at(4).name);
  TEST_ASSERT_EQUAL(BookFormat::Epub, fl.at(4).format);
  TEST_ASSERT_EQUAL_STRING("manga.cydq", fl.at(5).name);
  TEST_ASSERT_EQUAL(BookFormat::Comic, fl.at(5).format);
  TEST_ASSERT_EQUAL_STRING("zebra.txt", fl.at(6).name);
  TEST_ASSERT_EQUAL(EntryKind::Book, fl.at(6).kind);
  TEST_ASSERT_EQUAL(BookFormat::Txt, fl.at(6).format);
  TEST_ASSERT_EQUAL_UINT32(10, fl.at(6).size);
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

// ---------- Fase 5 (issue #21): catálogo e ordenação ----------
static std::string catalogText(store::MemFileSystem& fs) {
  std::string t;
  fs.get(kCatalogPath, t);
  return t;
}

static void test_permute_follows_cycles() {
  FakeFs fs;
  fs.items = {{"a.txt", false, 1}, {"b.txt", false, 1}, {"c.txt", false, 1}, {"d.txt", false, 1}};
  char arena[64];
  Entry entries[8];
  FolderListing fl(arena, sizeof arena, entries, 8);
  fl.load(fs, "/");
  uint16_t order[4] = {2, 0, 3, 1};  // c a d b
  fl.permute(order);
  TEST_ASSERT_EQUAL_STRING("c.txt", fl.at(0).name);
  TEST_ASSERT_EQUAL_STRING("a.txt", fl.at(1).name);
  TEST_ASSERT_EQUAL_STRING("d.txt", fl.at(2).name);
  TEST_ASSERT_EQUAL_STRING("b.txt", fl.at(3).name);
}

static void test_catalog_touch_stamps_and_order() {
  store::MemFileSystem fs;
  uint32_t st = 0;
  TEST_ASSERT_EQUAL(Status::NotFound, forEachCatalog(fs, [](const CatalogRecord&, void*) { return true; }, nullptr));
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/a.txt", nullptr, nullptr, &st));
  TEST_ASSERT_EQUAL_UINT32(1, st);
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/b.epub", "Dom Casmurro", "Machado de Assis", &st));
  TEST_ASSERT_EQUAL_UINT32(2, st);
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/a.txt", "", "", &st));
  TEST_ASSERT_EQUAL_UINT32(3, st);
  TEST_ASSERT_EQUAL_STRING("versao=1\n2\t/books/b.epub\tDom Casmurro\tMachado de Assis\n3\t/books/a.txt\t\t\n",
                           catalogText(fs).c_str());
  TEST_ASSERT_FALSE(fs.exists("/.cyd/library.txt.tmp"));
  // Reabrir o mais recente com os mesmos dados não grava (nem muda o carimbo).
  fs.failNextOp(store::MemFileSystem::Op::Open, 1);  // a 2ª abertura seria a do .tmp
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/a.txt", nullptr, nullptr, &st));
  TEST_ASSERT_EQUAL_UINT32(3, st);
  fs.clearFailures();
  // Título com TAB/LF não quebra o arquivo; caminho com TAB é recusado.
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/c.epub", "Um\ttítulo\nlongo", "", &st));
  TEST_ASSERT_NOT_NULL(std::strstr(catalogText(fs).c_str(), "4\t/books/c.epub\tUm título longo\t\n"));
  TEST_ASSERT_EQUAL(Status::Unsupported, touchCatalog(fs, "/books/x\ty.txt", "", ""));
}

static void test_catalog_limit_drops_least_recent() {
  store::MemFileSystem fs;
  char path[32];
  for (size_t i = 0; i < kCatalogMax + 3; ++i) {
    std::snprintf(path, sizeof path, "/books/l%03u.txt", unsigned(i));
    TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, path, "", ""));
  }
  struct C {
    size_t n = 0;
    uint32_t minStamp = 0xFFFFFFFFu, maxStamp = 0;
    bool sawFirst = false;
  } c;
  TEST_ASSERT_EQUAL(Status::Ok, forEachCatalog(
                                    fs,
                                    [](const CatalogRecord& r, void* p) {
                                      C& c = *static_cast<C*>(p);
                                      ++c.n;
                                      if (r.stamp < c.minStamp) c.minStamp = r.stamp;
                                      if (r.stamp > c.maxStamp) c.maxStamp = r.stamp;
                                      if (!std::strcmp(r.path, "/books/l000.txt")) c.sawFirst = true;
                                      return true;
                                    },
                                    &c));
  TEST_ASSERT_EQUAL_UINT32(kCatalogMax, c.n);
  TEST_ASSERT_FALSE(c.sawFirst);  // o lido há mais tempo saiu
  TEST_ASSERT_EQUAL_UINT32(4, c.minStamp);
  TEST_ASSERT_EQUAL_UINT32(kCatalogMax + 3, c.maxStamp);
}

static void test_catalog_bad_lines_skipped_and_bad_header_restarts() {
  store::MemFileSystem fs;
  fs.put(kCatalogPath, "versao=1\nlixo\n7\t/books/a.txt\tA\tB\nx\t/books/b.txt\t\t\n9\tsem-barra\t\t\n");
  size_t n = 0;
  TEST_ASSERT_EQUAL(Status::Ok, forEachCatalog(
                                    fs, [](const CatalogRecord&, void* p) { ++*static_cast<size_t*>(p); return true; },
                                    &n));
  TEST_ASSERT_EQUAL_UINT32(1, n);
  uint32_t st = 0;
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/z.txt", "", "", &st));
  TEST_ASSERT_EQUAL_UINT32(8, st);
  fs.put(kCatalogPath, "outra coisa\n5\t/books/a.txt\t\t\n");
  TEST_ASSERT_EQUAL(Status::Corrupt, forEachCatalog(fs, [](const CatalogRecord&, void*) { return true; }, nullptr));
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/z.txt", "", "", &st));
  TEST_ASSERT_EQUAL_UINT32(1, st);  // recomeça do zero
  TEST_ASSERT_EQUAL_STRING("versao=1\n1\t/books/z.txt\t\t\n", catalogText(fs).c_str());
}

// Pasta de teste: 2 coleções, 2 TXT e 3 EPUB (um nunca aberto).
static void sortFixture(store::MemFileSystem& fs) {
  fs.put("/books/Contos/x.txt", "x");
  fs.put("/books/Aventura/y.txt", "y");
  fs.put("/books/zebra.txt", "z");
  fs.put("/books/abc.txt", "a");
  fs.put("/books/memorias.epub", "m");
  fs.put("/books/casmurro.epub", "c");
  fs.put("/books/novo.epub", "n");
  touchCatalog(fs, "/books/memorias.epub", "Memórias Póstumas", "Machado de Assis");
  touchCatalog(fs, "/books/zebra.txt", "", "");
  touchCatalog(fs, "/books/casmurro.epub", "Dom Casmurro", "Assis, Machado de");
  touchCatalog(fs, "/books/Contos/x.txt", "", "");  // outra pasta: não entra nesta listagem
}

static std::string names(const FolderListing& fl) {
  std::string s;
  for (size_t i = 0; i < fl.count(); ++i) {
    if (i) s += ",";
    s += fl.at(i).name;
  }
  return s;
}

static void test_sort_title_recent_author() {
  store::MemFileSystem fs;
  sortFixture(fs);
  char arena[256];
  Entry entries[16];
  FolderListing fl(arena, sizeof arena, entries, 16);
  std::vector<uint8_t> scratch(sortScratchFull(16));
  TEST_ASSERT_EQUAL(Status::Ok, fl.load(fs, "/books"));
  TEST_ASSERT_EQUAL_STRING("Aventura,Contos,abc.txt,casmurro.epub,memorias.epub,novo.epub,zebra.txt",
                           names(fl).c_str());
  SortResult res;
  // Título: o dos metadados (Dom Casmurro, Memórias...) ou o nome sem extensão.
  TEST_ASSERT_EQUAL(Status::Ok,
                    sortListing(fs, "/books", fl, store::LibrarySort::Title, scratch.data(), scratch.size(), &res));
  TEST_ASSERT_EQUAL_STRING("Aventura,Contos,abc.txt,casmurro.epub,memorias.epub,novo.epub,zebra.txt",
                           names(fl).c_str());
  TEST_ASSERT_EQUAL_UINT16(3, res.matched);
  TEST_ASSERT_FALSE(res.shortScratch);
  // Recentes: casmurro (3), zebra (2), memorias (1); nunca abertos no fim, por título.
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(fs, "/books", fl, store::LibrarySort::Recent, scratch.data(), scratch.size()));
  TEST_ASSERT_EQUAL_STRING("Aventura,Contos,casmurro.epub,zebra.txt,memorias.epub,abc.txt,novo.epub",
                           names(fl).c_str());
  // Autor: "Assis, Machado de" < "Machado de Assis"; sem autor no fim, por título.
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(fs, "/books", fl, store::LibrarySort::Author, scratch.data(), scratch.size()));
  TEST_ASSERT_EQUAL_STRING("Aventura,Contos,casmurro.epub,memorias.epub,abc.txt,novo.epub,zebra.txt",
                           names(fl).c_str());
  // Reabrir um livro muda a ordem "Recentes".
  touchCatalog(fs, "/books/abc.txt", "", "");
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(fs, "/books", fl, store::LibrarySort::Recent, scratch.data(), scratch.size()));
  TEST_ASSERT_EQUAL_STRING("Aventura,Contos,abc.txt,casmurro.epub,zebra.txt,memorias.epub,novo.epub",
                           names(fl).c_str());
}

static void test_sort_title_uses_metadata_title() {
  store::MemFileSystem fs;
  fs.put("/books/a.epub", "1");
  fs.put("/books/b.txt", "2");
  touchCatalog(fs, "/books/a.epub", "Zz último", "");
  char arena[64];
  Entry entries[4];
  FolderListing fl(arena, sizeof arena, entries, 4);
  fl.load(fs, "/books");
  std::vector<uint8_t> scratch(sortScratchFull(4));
  char last[32];
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(fs, "/books", fl, store::LibrarySort::Title, scratch.data(),
                                            scratch.size(), nullptr, "/books/a.epub", last, sizeof last));
  TEST_ASSERT_EQUAL_STRING("b.txt,a.epub", names(fl).c_str());
  TEST_ASSERT_EQUAL_STRING("Zz último", last);
}

static void test_sort_scratch_limits() {
  store::MemFileSystem fs;
  sortFixture(fs);
  char arena[256];
  Entry entries[16];
  FolderListing fl(arena, sizeof arena, entries, 16);
  fl.load(fs, "/books");
  const std::string before = names(fl);
  // Sem o mínimo (chaves): nada muda.
  std::vector<uint8_t> tiny(8);
  TEST_ASSERT_EQUAL(Status::NoMemory, sortListing(fs, "/books", fl, store::LibrarySort::Recent, tiny.data(), tiny.size()));
  TEST_ASSERT_EQUAL_STRING(before.c_str(), names(fl).c_str());
  // Só o mínimo: ordena pelos carimbos; os títulos caem no nome do arquivo.
  std::vector<uint8_t> keys(sortScratchMin(fl.count()));
  SortResult res;
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(fs, "/books", fl, store::LibrarySort::Recent, keys.data(), keys.size(), &res));
  TEST_ASSERT_TRUE(res.shortScratch);
  TEST_ASSERT_EQUAL_STRING("Aventura,Contos,casmurro.epub,zebra.txt,memorias.epub,abc.txt,novo.epub",
                           names(fl).c_str());
  // Sem catálogo: Recentes = por título.
  store::MemFileSystem empty;
  empty.put("/books/b.txt", "b");
  empty.put("/books/a.txt", "a");
  FolderListing f2(arena, sizeof arena, entries, 16);
  f2.load(empty, "/books");
  std::vector<uint8_t> s2(sortScratchFull(2));
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(empty, "/books", f2, store::LibrarySort::Recent, s2.data(), s2.size()));
  TEST_ASSERT_EQUAL_STRING("a.txt,b.txt", names(f2).c_str());
}

static void test_strip_book_extension() {
  char out[32];
  stripBookExtension("Livro.EPUB", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("Livro", out);
  stripBookExtension("a.b.txt", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("a.b", out);
  stripBookExtension("Pepper 1.cydq", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("Pepper 1", out);
  stripBookExtension("Coleção", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("Coleção", out);
  stripBookExtension(".txt", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING(".txt", out);
}

// Issue #25: marca de lido como 5º campo opcional, compatível com o catálogo da 0.6.0.
static void test_catalog_read_mark() {
  store::MemFileSystem fs;
  // Catálogo gravado pela 0.6.0 (4 campos): lido sem marca.
  fs.put(kCatalogPath, "versao=1\n1\t/books/a.txt\t\t\n2\t/books/b.epub\tDom Casmurro\tMachado de Assis\n");
  struct R {
    int n = 0;
    bool aRead = true, bRead = true;
  } r;
  auto visit = [](const CatalogRecord& rec, void* p) {
    R& r = *static_cast<R*>(p);
    ++r.n;
    if (!std::strcmp(rec.path, "/books/a.txt")) r.aRead = rec.read;
    if (!std::strcmp(rec.path, "/books/b.epub")) r.bRead = rec.read;
    return true;
  };
  TEST_ASSERT_EQUAL(Status::Ok, forEachCatalog(fs, visit, &r));
  TEST_ASSERT_EQUAL(2, r.n);
  TEST_ASSERT_FALSE(r.aRead);
  TEST_ASSERT_FALSE(r.bRead);
  // Marcar: vira o mais recente, com "L" no fim; as outras linhas ficam como na 0.6.0.
  uint32_t st = 0;
  TEST_ASSERT_EQUAL(Status::Ok, markCatalogRead(fs, "/books/a.txt", "", "", &st));
  TEST_ASSERT_EQUAL_UINT32(3, st);
  TEST_ASSERT_EQUAL_STRING("versao=1\n2\t/books/b.epub\tDom Casmurro\tMachado de Assis\n3\t/books/a.txt\t\t\tL\n",
                           catalogText(fs).c_str());
  // Marcar de novo o mais recente já lido não grava.
  fs.failNextOp(store::MemFileSystem::Op::Open, 1);
  TEST_ASSERT_EQUAL(Status::Ok, markCatalogRead(fs, "/books/a.txt", "", "", &st));
  TEST_ASSERT_EQUAL_UINT32(3, st);
  fs.clearFailures();
  // Reabrir (touch) e recomeçar mantêm a marca; mexer em outro livro também.
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/b.epub", "Dom Casmurro", "Machado de Assis"));
  TEST_ASSERT_EQUAL(Status::Ok, touchCatalog(fs, "/books/a.txt", "", "", &st));
  TEST_ASSERT_EQUAL_UINT32(5, st);
  r = R{};
  TEST_ASSERT_EQUAL(Status::Ok, forEachCatalog(fs, visit, &r));
  TEST_ASSERT_TRUE(r.aRead);
  TEST_ASSERT_FALSE(r.bRead);
  // Livro que ainda não estava no catálogo entra já lido; EPUB com autor vazio mantém o campo do autor.
  TEST_ASSERT_EQUAL(Status::Ok, markCatalogRead(fs, "/books/c.epub", "Sem autor", "", &st));
  TEST_ASSERT_NOT_NULL(std::strstr(catalogText(fs).c_str(), "6\t/books/c.epub\tSem autor\t\tL\n"));
}

// Leitor da 0.6.0 diante do arquivo novo: ele corta tudo depois do autor (o mesmo parse de 4 campos).
static void test_catalog_read_mark_old_reader_view() {
  store::MemFileSystem fs;
  fs.put(kCatalogPath, "versao=1\n4\t/books/a.epub\tTítulo\tAutor\tL\tlixo\n5\t/books/b.txt\t\t\tXL\n");
  struct R {
    int n = 0, read = 0;
    std::string author;
  } r;
  TEST_ASSERT_EQUAL(Status::Ok, forEachCatalog(
                                    fs,
                                    [](const CatalogRecord& rec, void* p) {
                                      R& r = *static_cast<R*>(p);
                                      ++r.n;
                                      if (rec.read) ++r.read;
                                      if (!std::strcmp(rec.path, "/books/a.epub")) r.author = rec.author;
                                      return true;
                                    },
                                    &r));
  TEST_ASSERT_EQUAL(2, r.n);
  TEST_ASSERT_EQUAL(2, r.read);  // marcas desconhecidas ao lado do L não atrapalham
  TEST_ASSERT_EQUAL_STRING("Autor", r.author.c_str());
}

// Lido aparece na listagem ordenada (Entry::read) e acompanha a permutação.
static void test_sort_sets_read_flag() {
  store::MemFileSystem fs;
  sortFixture(fs);
  markCatalogRead(fs, "/books/zebra.txt", "", "");
  char arena[256];
  Entry entries[16];
  FolderListing fl(arena, sizeof arena, entries, 16);
  fl.load(fs, "/books");
  for (size_t i = 0; i < fl.count(); ++i) TEST_ASSERT_FALSE(fl.at(i).read);
  std::vector<uint8_t> scratch(sortScratchFull(16));
  TEST_ASSERT_EQUAL(Status::Ok, sortListing(fs, "/books", fl, store::LibrarySort::Recent, scratch.data(), scratch.size()));
  TEST_ASSERT_EQUAL_STRING("zebra.txt", fl.at(2).name);  // marcar também conta como leitura recente
  for (size_t i = 0; i < fl.count(); ++i) TEST_ASSERT_EQUAL(i == 2, fl.at(i).read);
}

// "Próximo" da tela de fim do livro: o livro seguinte na ordem atual, sem coleções.
static void test_next_book_follows_current_order() {
  store::MemFileSystem fs;
  sortFixture(fs);
  char arena[256];
  Entry entries[16];
  FolderListing fl(arena, sizeof arena, entries, 16);
  fl.load(fs, "/books");
  std::vector<uint8_t> scratch(sortScratchFull(16));
  auto next = [&](const char* name) -> std::string {
    const int i = nextBookIndex(fl, name);
    return i < 0 ? std::string("-") : std::string(fl.at(size_t(i)).name);
  };
  // Título: Aventura,Contos,abc,casmurro,memorias,novo,zebra.
  sortListing(fs, "/books", fl, store::LibrarySort::Title, scratch.data(), scratch.size());
  TEST_ASSERT_EQUAL_STRING("casmurro.epub", next("abc.txt").c_str());
  TEST_ASSERT_EQUAL_STRING("novo.epub", next("memorias.epub").c_str());
  TEST_ASSERT_EQUAL_STRING("-", next("zebra.txt").c_str());  // último
  TEST_ASSERT_EQUAL_STRING("-", next("Contos").c_str());     // coleção não é livro
  TEST_ASSERT_EQUAL_STRING("-", next("sumiu.txt").c_str());  // fora da listagem
  TEST_ASSERT_EQUAL(2, indexOfBook(fl, "abc.txt"));
  // Recentes: casmurro,zebra,memorias,abc,novo.
  sortListing(fs, "/books", fl, store::LibrarySort::Recent, scratch.data(), scratch.size());
  TEST_ASSERT_EQUAL_STRING("zebra.txt", next("casmurro.epub").c_str());
  TEST_ASSERT_EQUAL_STRING("abc.txt", next("memorias.epub").c_str());
  TEST_ASSERT_EQUAL_STRING("-", next("novo.epub").c_str());
  // Autor: casmurro,memorias,abc,novo,zebra.
  sortListing(fs, "/books", fl, store::LibrarySort::Author, scratch.data(), scratch.size());
  TEST_ASSERT_EQUAL_STRING("memorias.epub", next("casmurro.epub").c_str());
  TEST_ASSERT_EQUAL_STRING("zebra.txt", next("novo.epub").c_str());
  // Pasta só com coleções e um livro: sem próximo.
  store::MemFileSystem one;
  one.put("/books/x/a.txt", "a");
  one.put("/books/b.txt", "b");
  FolderListing f2(arena, sizeof arena, entries, 16);
  f2.load(one, "/books");
  TEST_ASSERT_EQUAL(-1, nextBookIndex(f2, "b.txt"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_format);
  RUN_TEST(test_order_and_filter);
  RUN_TEST(test_truncated_entries);
  RUN_TEST(test_truncated_arena);
  RUN_TEST(test_empty_and_reload);
  RUN_TEST(test_permute_follows_cycles);
  RUN_TEST(test_catalog_touch_stamps_and_order);
  RUN_TEST(test_catalog_limit_drops_least_recent);
  RUN_TEST(test_catalog_bad_lines_skipped_and_bad_header_restarts);
  RUN_TEST(test_sort_title_recent_author);
  RUN_TEST(test_sort_title_uses_metadata_title);
  RUN_TEST(test_sort_scratch_limits);
  RUN_TEST(test_strip_book_extension);
  RUN_TEST(test_catalog_read_mark);
  RUN_TEST(test_catalog_read_mark_old_reader_view);
  RUN_TEST(test_sort_sets_read_flag);
  RUN_TEST(test_next_book_follows_current_order);
  return UNITY_END();
}
