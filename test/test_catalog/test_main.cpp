// Testes de lib/catalog (Fase 3, RF-22/RF-25/RF-26): lista de catálogos em /.cyd/catalogs.txt e nome do
// arquivo baixado, seguro para FAT32. Tudo em memória (MemFileSystem).
#include <unity.h>

#include <cstring>
#include <string>

#include "catalog/Catalogs.h"
#include "catalog/DownloadPath.h"
#include "store/MemFileSystem.h"

using namespace cyd;
using namespace cyd::catalog;
using store::MemFileSystem;

namespace {
CatalogList list;

void parse(const std::string& text) {
  list.clear();
  parseCatalogs(text.data(), text.size(), list);
}

std::string path(MemFileSystem& fs, const char* collection, const char* title, const char* ext = ".epub",
                 Status* st = nullptr) {
  char out[kMaxBookPath + 1];
  const Status s = makeDownloadPath(fs, collection, title, ext, out, sizeof out);
  if (st) *st = s;
  return s == Status::Ok ? std::string(out) : std::string();
}

std::string clean(const char* in, size_t max = 100) {
  char out[256];
  const size_t n = sanitizeComponent(in, out, max);
  TEST_ASSERT_EQUAL_UINT(n, std::strlen(out));
  return out;
}

bool isValidUtf8(const std::string& s) {
  size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s[i]);
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!len || i + len > s.size()) return false;
    for (size_t k = 1; k < len; ++k)
      if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
    i += len;
  }
  return true;
}
}  // namespace

// ------------------------------------------------------------------------------- catálogos

void test_parse_lines_comments_and_search_templates() {
  parse("\xEF\xBB\xBF# meus catálogos\r\n"
        "versao=1\r\n"
        "\r\n"
        "  Calibre da sala  |  http://192.168.0.10:8080/opds  \r\n"
        "; outro comentário\n"
        "Gutenberg — português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | "
        "https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}\n"
        "Sem busca válida | https://exemplo.org/opds | https://exemplo.org/busca?q=fixo\n");
  TEST_ASSERT_EQUAL_UINT8(3, list.count());
  TEST_ASSERT_EQUAL_UINT16(0, list.skipped());
  TEST_ASSERT_FALSE(list.usingDefaults());
  TEST_ASSERT_EQUAL_STRING("Calibre da sala", list.at(0).name);
  TEST_ASSERT_EQUAL_STRING("http://192.168.0.10:8080/opds", list.at(0).url);
  TEST_ASSERT_EQUAL_STRING("", list.at(0).search);
  TEST_ASSERT_EQUAL_STRING("Gutenberg — português", list.at(1).name);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}", list.at(1).search);
  TEST_ASSERT_EQUAL_STRING("", list.at(2).search);  // modelo sem {searchTerms}: ignorado, catálogo fica
}

void test_parse_rejects_bad_lines_and_counts_them() {
  parse("Sem URL\n"
        "FTP | ftp://exemplo.org/opds\n"
        " | https://sem-nome.org/opds\n"
        "Relativa | /opds\n"
        "Data | data:text/plain,oi\n"
        "Longa | https://h/" + std::string(600, 'a') + "\n"
        "URL longa | https://h/" + std::string(400, 'b') + "\n"
        "Boa | https://boa.org/opds\n");
  TEST_ASSERT_EQUAL_UINT8(1, list.count());
  TEST_ASSERT_EQUAL_STRING("Boa", list.at(0).name);
  // "Sem URL" não tem "|": é ignorada como texto solto, não conta como recusada.
  TEST_ASSERT_EQUAL_UINT16(6, list.skipped());
}

void test_parse_normalizes_urls() {
  parse("Espaço | http://h/minha biblioteca/opds#topo\nAcento | https://h/ação/../opds\n");
  TEST_ASSERT_EQUAL_UINT8(2, list.count());
  TEST_ASSERT_EQUAL_STRING("http://h/minha%20biblioteca/opds", list.at(0).url);  // vai direto na requisição
  TEST_ASSERT_EQUAL_STRING("https://h/a%C3%A7%C3%A3o/../opds", list.at(1).url);
}

void test_parse_truncates_long_names_on_utf8_boundary() {
  std::string name;
  for (int i = 0; i < 40; ++i) name += "ção";
  parse(name + " | https://h/opds\n");
  TEST_ASSERT_EQUAL_UINT8(1, list.count());
  const std::string got = list.at(0).name;
  TEST_ASSERT_TRUE(got.size() < kMaxName);
  TEST_ASSERT_TRUE(isValidUtf8(got));
  TEST_ASSERT_EQUAL_INT(0, got.find("çãoção"));
}

void test_parse_caps_catalog_count() {
  std::string text;
  for (int i = 0; i < 30; ++i) text += "Catálogo " + std::to_string(i) + " | https://c" + std::to_string(i) + ".org/opds\n";
  parse(text);
  TEST_ASSERT_EQUAL_UINT8(kMaxCatalogs, list.count());
  TEST_ASSERT_EQUAL_UINT16(30 - kMaxCatalogs, list.skipped());
  TEST_ASSERT_EQUAL_STRING("https://c11.org/opds", list.at(11).url);
}

void test_parse_arena_never_overflows() {
  std::string text;
  for (int i = 0; i < 12; ++i)
    text += std::string(47, 'n') + " | https://h/" + std::string(200, 'u') + " | https://h/?q={searchTerms}" +
            std::string(200, 's') + "\n";  // ~490 B por linha (< kMaxLine)
  parse(text);
  TEST_ASSERT_TRUE(list.count() >= 2 && list.count() < 12);
  TEST_ASSERT_EQUAL_UINT16(12 - list.count(), list.skipped());
  for (uint8_t i = 0; i < list.count(); ++i) TEST_ASSERT_EQUAL_INT(0, std::string(list.at(i).url).find("https://h/"));
}

void test_defaults() {
  list.loadDefaults();
  TEST_ASSERT_TRUE(list.usingDefaults());
  TEST_ASSERT_EQUAL_STRING("Gutenberg português", list.at(0).name);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt", list.at(0).url);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}", list.at(0).search);
  TEST_ASSERT_EQUAL_STRING("Gutenberg completo", list.at(1).name);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks.opds/", list.at(1).url);
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}", list.at(1).search);
  TEST_ASSERT_EQUAL_UINT8(5, list.count());
  TEST_ASSERT_EQUAL_STRING("Livros em francês", list.at(3).name);
  TEST_ASSERT_EQUAL_STRING("https://www.ebooksgratuits.com/opds/feed.php?mode=search&query={searchTerms}", list.at(3).search);
  TEST_ASSERT_EQUAL_STRING("Ebooks-BNR", list.at(4).name);
  TEST_ASSERT_EQUAL_STRING("https://www.ebooks-bnr.com/opds/index.php", list.at(4).url);
  TEST_ASSERT_EQUAL_STRING("https://www.ebooks-bnr.com/opds/index.php?page=9&query={searchTerms}", list.at(4).search);
  // O arquivo padrão descreve os mesmos catálogos (o exemplo do calibre vem comentado).
  CatalogList fromText;
  parseCatalogs(defaultCatalogsText(), std::strlen(defaultCatalogsText()), fromText);
  TEST_ASSERT_EQUAL_UINT8(5, fromText.count());
  for (uint8_t i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL_STRING(list.at(i).name, fromText.at(i).name);
    TEST_ASSERT_EQUAL_STRING(list.at(i).url, fromText.at(i).url);
    TEST_ASSERT_EQUAL_STRING(list.at(i).search, fromText.at(i).search);
  }
  TEST_ASSERT_NOT_NULL(std::strstr(defaultCatalogsText(), "# Calibre"));
}

void test_load_from_file_and_fallbacks() {
  MemFileSystem fs;
  TEST_ASSERT_EQUAL(Status::NotFound, loadCatalogs(fs, list));
  TEST_ASSERT_TRUE(list.usingDefaults());
  TEST_ASSERT_EQUAL_UINT8(5, list.count());

  fs.put(kCatalogsPath, "# só comentários\n\n");
  TEST_ASSERT_EQUAL(Status::Empty, loadCatalogs(fs, list));
  TEST_ASSERT_TRUE(list.usingDefaults());

  fs.put(kCatalogsPath, "Calibre | http://pc.local:8080/opds\nGutenberg | https://www.gutenberg.org/ebooks.opds/");
  TEST_ASSERT_EQUAL(Status::Ok, loadCatalogs(fs, list));
  TEST_ASSERT_FALSE(list.usingDefaults());
  TEST_ASSERT_EQUAL_UINT8(2, list.count());
  TEST_ASSERT_EQUAL_STRING("https://www.gutenberg.org/ebooks.opds/", list.at(1).url);  // última linha sem \n

  fs.failNextOp(MemFileSystem::Op::Read);
  TEST_ASSERT_EQUAL(Status::IoError, loadCatalogs(fs, list));
  TEST_ASSERT_TRUE(list.usingDefaults());
}

void test_load_streams_big_files_and_long_lines() {
  MemFileSystem fs;
  std::string text = "# " + std::string(5000, 'c') + "\n";  // comentário enorme: descartado (conta)
  for (int i = 0; i < 2000; ++i) text += "# linha de comentário " + std::to_string(i) + "\n";
  text += "Fim | https://fim.org/opds\n";
  fs.put(kCatalogsPath, text);
  TEST_ASSERT_EQUAL(Status::Ok, loadCatalogs(fs, list));
  TEST_ASSERT_EQUAL_UINT8(1, list.count());
  TEST_ASSERT_EQUAL_STRING("Fim", list.at(0).name);
  TEST_ASSERT_EQUAL_UINT16(1, list.skipped());
}

void test_write_default_file_once() {
  MemFileSystem fs;
  TEST_ASSERT_EQUAL(Status::Ok, writeDefaultCatalogs(fs));
  std::string got;
  TEST_ASSERT_TRUE(fs.get(kCatalogsPath, got));
  TEST_ASSERT_EQUAL_STRING(defaultCatalogsText(), got.c_str());
  fs.put(kCatalogsPath, "Meu | https://meu.org/opds\n");
  TEST_ASSERT_EQUAL(Status::End, writeDefaultCatalogs(fs));  // não sobrescreve o do usuário
  TEST_ASSERT_TRUE(fs.get(kCatalogsPath, got));
  TEST_ASSERT_EQUAL_STRING("Meu | https://meu.org/opds\n", got.c_str());
}

void test_write_default_upgrades_untouched_old_default() {
  const std::string old =
      "# Catálogos OPDS do cyd-ereader (docs/opds.md).\n"
      "# Uma linha por catálogo:  Nome | URL do feed | modelo de busca (opcional, com {searchTerms})\n"
      "# Linhas começando com # são comentários. Apague este arquivo para voltar aos padrões.\n"
      "Gutenberg — português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | "
      "https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}\n"
      "Gutenberg — tudo | https://www.gutenberg.org/ebooks.opds/ | "
      "https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}\n"
      "# Exemplo de calibre no PC da rede local (troque o IP e tire o #):\n"
      "# Calibre | http://192.168.0.10:8080/opds\n";
  MemFileSystem fs;
  fs.put(kCatalogsPath, old);
  TEST_ASSERT_EQUAL(Status::Ok, writeDefaultCatalogs(fs));
  std::string got;
  TEST_ASSERT_TRUE(fs.get(kCatalogsPath, got));
  TEST_ASSERT_EQUAL_STRING(defaultCatalogsText(), got.c_str());
  fs.put(kCatalogsPath, old + "Meu | https://meu.org/opds\n");  // editado: fica como está
  TEST_ASSERT_EQUAL(Status::End, writeDefaultCatalogs(fs));
}

// O padrão da 1.0.0 (4 catálogos, sem o Ebooks-BNR) intacto também é trocado; editado, fica.
void test_write_default_upgrades_untouched_1_0_0_default() {
  const std::string v100 =
      "# Catálogos OPDS do cyd-ereader (docs/opds.md).\n"
      "# Uma linha por catálogo:  Nome | URL do feed | modelo de busca (opcional, com {searchTerms})\n"
      "# Linhas começando com # são comentários. Apague este arquivo para voltar aos padrões.\n"
      "Gutenberg português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | "
      "https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}\n"
      "Gutenberg completo | https://www.gutenberg.org/ebooks.opds/ | "
      "https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}\n"
      "Livros em espanhol | https://www.textos.info/catalogo.atom | "
      "https://www.textos.info/busqueda.atom?query={searchTerms}\n"
      "Livros em francês | https://www.ebooksgratuits.com/opds/ | "
      "https://www.ebooksgratuits.com/opds/feed.php?mode=search&query={searchTerms}\n"
      "# Exemplo de calibre no PC da rede local (troque o IP e tire o #):\n"
      "# Calibre | http://192.168.0.10:8080/opds\n";
  MemFileSystem fs;
  fs.put(kCatalogsPath, v100);
  TEST_ASSERT_EQUAL(Status::Ok, writeDefaultCatalogs(fs));
  std::string got;
  TEST_ASSERT_TRUE(fs.get(kCatalogsPath, got));
  TEST_ASSERT_EQUAL_STRING(defaultCatalogsText(), got.c_str());
  TEST_ASSERT_EQUAL(Status::End, writeDefaultCatalogs(fs));  // o atual não é reescrito

  const std::string edited = v100.substr(0, v100.size() - 1) + " editado\n";
  fs.put(kCatalogsPath, edited);
  TEST_ASSERT_EQUAL(Status::End, writeDefaultCatalogs(fs));
  TEST_ASSERT_TRUE(fs.get(kCatalogsPath, got));
  TEST_ASSERT_EQUAL_STRING(edited.c_str(), got.c_str());
  fs.put(kCatalogsPath, v100.substr(0, v100.size() - 1));  // só sem o último \n: também é edição
  TEST_ASSERT_EQUAL(Status::End, writeDefaultCatalogs(fs));
}

// ---------------------------------------------------------------------------- nome do arquivo

void test_sanitize_component_fat_rules() {
  TEST_ASSERT_EQUAL_STRING("Os Lusíadas", clean("Os Lusíadas").c_str());
  TEST_ASSERT_EQUAL_STRING("Os Maias - episodios da vida romantica", clean("Os Maias: episodios da vida romantica").c_str());
  TEST_ASSERT_EQUAL_STRING("AC-DC - Back-Front", clean("AC/DC | Back\\Front").c_str());
  TEST_ASSERT_EQUAL_STRING("O que é 'isso'", clean("O que é \"isso\"?*<>").c_str());
  TEST_ASSERT_EQUAL_STRING("Iracema (Portuguese)", clean("  Iracema\n\t (Portuguese)  ").c_str());
  TEST_ASSERT_EQUAL_STRING("oculto", clean("...oculto...").c_str());  // "." no início some da biblioteca
  TEST_ASSERT_EQUAL_STRING("_CON", clean("CON").c_str());
  TEST_ASSERT_EQUAL_STRING("_com1", clean("com1").c_str());
  TEST_ASSERT_EQUAL_STRING("_lpt9.x", clean("lpt9.x").c_str());
  TEST_ASSERT_EQUAL_STRING("CONSOLE", clean("CONSOLE").c_str());
  TEST_ASSERT_EQUAL_STRING("a_b", clean("a\xFF" "b").c_str());  // UTF-8 inválido
  TEST_ASSERT_EQUAL_STRING("", clean(" ?*. ").c_str());
  TEST_ASSERT_EQUAL_STRING("Gutenberg — português", clean("Gutenberg — português").c_str());
  // Truncamento em fronteira de UTF-8, sem espaço/ponto no fim.
  const std::string t = clean("ação ação ação", 14);  // corta em "ação ação " e tira o espaço
  TEST_ASSERT_TRUE(t.size() <= 14);
  TEST_ASSERT_TRUE(isValidUtf8(t));
  TEST_ASSERT_EQUAL_STRING("ação ação", t.c_str());
}

void test_download_path_basic_and_collection() {
  MemFileSystem fs;
  TEST_ASSERT_EQUAL_STRING("/books/Downloads/Dom Casmurro.epub", path(fs, nullptr, "Dom Casmurro").c_str());
  TEST_ASSERT_EQUAL_STRING("/books/Downloads/Dom Casmurro.epub", path(fs, "  ", "Dom Casmurro").c_str());
  TEST_ASSERT_EQUAL_STRING("/books/Machado de Assis/Quincas Borba.epub", path(fs, "Machado de Assis", "Quincas Borba").c_str());
  TEST_ASSERT_EQUAL_STRING("/books/Gutenberg — português/Os Lusíadas.txt",
                           path(fs, "Gutenberg — português", "Os Lusíadas", ".txt").c_str());
  TEST_ASSERT_EQUAL_STRING("/books/Downloads/Livro.epub", path(fs, "", "  ").c_str());
  // Sem fuga de /books.
  TEST_ASSERT_EQUAL_STRING("/books/-..-etc/passwd.epub", path(fs, "../../etc", "passwd").c_str());
}

void test_download_path_collision_suffix() {
  MemFileSystem fs;
  fs.put("/books/Downloads/Dom Casmurro.epub", "1");
  TEST_ASSERT_EQUAL_STRING("/books/Downloads/Dom Casmurro (2).epub", path(fs, nullptr, "Dom Casmurro").c_str());
  fs.put("/books/Downloads/Dom Casmurro (2).epub", "2");
  TEST_ASSERT_EQUAL_STRING("/books/Downloads/Dom Casmurro (3).epub", path(fs, nullptr, "Dom Casmurro").c_str());
  for (int i = 3; i <= 99; ++i) fs.put("/books/Downloads/Dom Casmurro (" + std::to_string(i) + ").epub", "x");
  Status st;
  path(fs, nullptr, "Dom Casmurro", ".epub", &st);
  TEST_ASSERT_EQUAL(Status::IoError, st);
}

void test_download_path_length_limits() {
  MemFileSystem fs;
  std::string title;
  for (int i = 0; i < 100; ++i) title += "Memórias ";
  std::string coll(200, 'C');
  const std::string p = path(fs, coll.c_str(), title.c_str());
  TEST_ASSERT_TRUE(p.size() <= kMaxBookPath);
  TEST_ASSERT_TRUE(p.size() + std::strlen(".part") + 1 <= 160);
  TEST_ASSERT_TRUE(isValidUtf8(p));
  TEST_ASSERT_EQUAL_INT(0, p.find("/books/" + std::string(kMaxCollection, 'C') + "/Memórias"));
  TEST_ASSERT_EQUAL_STRING(".epub", p.c_str() + p.size() - 5);
  // Com sufixo de colisão, ainda cabe.
  fs.put(p, "x");
  const std::string p2 = path(fs, coll.c_str(), title.c_str());
  TEST_ASSERT_TRUE(p2.size() <= kMaxBookPath);
  TEST_ASSERT_NOT_EQUAL(std::string::npos, p2.find(" (2).epub"));
  // Buffer pequeno demais.
  char small[64];
  TEST_ASSERT_EQUAL(Status::Truncated, makeDownloadPath(fs, nullptr, "x", ".epub", small, sizeof small));
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse_lines_comments_and_search_templates);
  RUN_TEST(test_parse_rejects_bad_lines_and_counts_them);
  RUN_TEST(test_parse_normalizes_urls);
  RUN_TEST(test_parse_truncates_long_names_on_utf8_boundary);
  RUN_TEST(test_parse_caps_catalog_count);
  RUN_TEST(test_parse_arena_never_overflows);
  RUN_TEST(test_defaults);
  RUN_TEST(test_load_from_file_and_fallbacks);
  RUN_TEST(test_load_streams_big_files_and_long_lines);
  RUN_TEST(test_write_default_file_once);
  RUN_TEST(test_write_default_upgrades_untouched_old_default);
  RUN_TEST(test_write_default_upgrades_untouched_1_0_0_default);
  RUN_TEST(test_sanitize_component_fat_rules);
  RUN_TEST(test_download_path_basic_and_collection);
  RUN_TEST(test_download_path_collision_suffix);
  RUN_TEST(test_download_path_length_limits);
  return UNITY_END();
}
