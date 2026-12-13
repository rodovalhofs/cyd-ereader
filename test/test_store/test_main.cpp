// Testes de lib/store (arquitetura §16.5 item 2): MemFileSystem, troca segura, chave=valor, BookId,
// meta/progresso e configurações. Tudo em memória (MemFileSystem): não depende de fixtures nem de cwd.
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "store/BookId.h"
#include "store/Bookmarks.h"
#include "store/KeyValue.h"
#include "store/LayoutLevels.h"
#include "store/MemFileSystem.h"
#include "store/ReadingSizes.h"
#include "store/Settings.h"

using namespace cyd;
using namespace cyd::store;
using Op = MemFileSystem::Op;

namespace {
const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

Status writeStr(FileSystem& fs, const char* path, const std::string& s) {
  return writeAtomically(fs, path, u8(s), s.size());
}

// Lê com recuperação e devolve o conteúdo; status em st.
std::string readStr(FileSystem& fs, const char* path, Status& st) {
  uint8_t buf[256];
  size_t n = 0;
  st = readWithRecovery(fs, path, buf, sizeof buf, n);
  if (st != Status::Ok) return "";
  return std::string(reinterpret_cast<char*>(buf), n);
}

struct Pairs {
  std::vector<std::pair<std::string, std::string>> v;
};
void collect(const char* k, const char* val, void* ctx) {
  static_cast<Pairs*>(ctx)->v.emplace_back(k, val);
}
Pairs parse(const std::string& text) {
  Pairs p;
  parseKeyValues(text.data(), text.size(), collect, &p);
  return p;
}

BookId idOf(MemFileSystem& fs, const char* path) {
  auto f = fs.open(path, OpenMode::Read);
  TEST_ASSERT_NOT_NULL(f.get());
  BookId id = 0;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)computeBookId(*f, id));
  return id;
}

std::string hex(BookId id) {
  char h[17];
  bookIdToHex(id, h);
  return h;
}

struct ListCtx {
  std::vector<std::string> names;
  std::vector<bool> dirs;
};
bool listCb(const DirEntry& e, void* ctx) {
  auto* c = static_cast<ListCtx*>(ctx);
  c->names.push_back(e.name);
  c->dirs.push_back(e.isDir);
  return true;
}
}  // namespace

// ---- MemFileSystem ----
void test_mem_put_get_exists() {
  MemFileSystem fs;
  TEST_ASSERT_FALSE(fs.exists("/a/b.txt"));
  fs.put("/a/b.txt", "oi");
  TEST_ASSERT_TRUE(fs.exists("/a/b.txt"));
  TEST_ASSERT_TRUE(fs.exists("/a"));  // diretório pai implícito
  std::string out;
  TEST_ASSERT_TRUE(fs.get("/a/b.txt", out));
  TEST_ASSERT_EQUAL_STRING("oi", out.c_str());
  TEST_ASSERT_FALSE(fs.get("/nada", out));
  TEST_ASSERT_EQUAL_size_t(1, fs.fileCount());
}

void test_mem_open_read_missing_is_null() {
  MemFileSystem fs;
  TEST_ASSERT_NULL(fs.open("/x", OpenMode::Read).get());
}

void test_mem_write_read_seek_size() {
  MemFileSystem fs;
  {
    auto f = fs.open("/f", OpenMode::WriteTruncate);
    TEST_ASSERT_NOT_NULL(f.get());
    TEST_ASSERT_EQUAL_INT32(5, f->write(reinterpret_cast<const uint8_t*>("hello"), 5));
    TEST_ASSERT_EQUAL_UINT32(5, f->position());
    TEST_ASSERT_EQUAL_UINT32(5, f->size());
    TEST_ASSERT_TRUE(f->flush());
  }
  auto f = fs.open("/f", OpenMode::Read);
  uint8_t b[8];
  TEST_ASSERT_EQUAL_INT32(2, f->read(b, 2));
  TEST_ASSERT_EQUAL_UINT8_ARRAY("he", b, 2);
  TEST_ASSERT_TRUE(f->seek(3));
  TEST_ASSERT_EQUAL_INT32(2, f->read(b, 8));  // só restam 2
  TEST_ASSERT_EQUAL_UINT8_ARRAY("lo", b, 2);
  TEST_ASSERT_EQUAL_INT32(0, f->read(b, 8));  // fim
  TEST_ASSERT_FALSE(f->seek(99));
  // WriteTruncate zera o conteúdo
  fs.open("/f", OpenMode::WriteTruncate);
  std::string out;
  fs.get("/f", out);
  TEST_ASSERT_EQUAL_size_t(0, out.size());
}

void test_mem_rename_fails_if_target_exists() {
  MemFileSystem fs;
  fs.put("/a", "A");
  fs.put("/b", "B");
  TEST_ASSERT_FALSE(fs.rename("/a", "/b"));
  TEST_ASSERT_FALSE(fs.rename("/nada", "/c"));
  TEST_ASSERT_TRUE(fs.rename("/a", "/c"));
  TEST_ASSERT_FALSE(fs.exists("/a"));
  std::string out;
  fs.get("/c", out);
  TEST_ASSERT_EQUAL_STRING("A", out.c_str());
}

void test_mem_remove_and_mkdirs() {
  MemFileSystem fs;
  fs.put("/a", "A");
  TEST_ASSERT_TRUE(fs.remove("/a"));
  TEST_ASSERT_FALSE(fs.remove("/a"));
  TEST_ASSERT_TRUE(fs.mkdirs("/x/y/z"));
  TEST_ASSERT_TRUE(fs.exists("/x/y"));
  TEST_ASSERT_TRUE(fs.mkdirs("/x/y/z"));  // idempotente
}

void test_mem_list_direct_children() {
  MemFileSystem fs;
  fs.put("/books/a.txt", "1");
  fs.put("/books/sub/b.txt", "22");
  fs.mkdirs("/books/vazia");
  ListCtx c;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)fs.list("/books", listCb, &c));
  TEST_ASSERT_EQUAL_size_t(3, c.names.size());
  int files = 0, dirs = 0;
  for (size_t i = 0; i < c.names.size(); ++i) (c.dirs[i] ? dirs : files)++;
  TEST_ASSERT_EQUAL_INT(1, files);
  TEST_ASSERT_EQUAL_INT(2, dirs);
  ListCtx none;
  TEST_ASSERT_EQUAL((int)Status::NotFound, (int)fs.list("/inexistente", listCb, &none));
}

bool stopAtFirst(const DirEntry&, void* ctx) {
  ++*static_cast<int*>(ctx);
  return false;
}
void test_mem_list_stops_when_callback_returns_false() {
  MemFileSystem fs;
  fs.put("/d/a", "1");
  fs.put("/d/b", "2");
  int n = 0;
  fs.list("/d", stopAtFirst, &n);
  TEST_ASSERT_EQUAL_INT(1, n);
}

void test_mem_failure_injection_with_skip() {
  MemFileSystem fs;
  fs.put("/a", "A");
  fs.failNextOp(Op::Open, 1);  // a 2ª chamada falha
  TEST_ASSERT_NOT_NULL(fs.open("/a", OpenMode::Read).get());
  TEST_ASSERT_NULL(fs.open("/a", OpenMode::Read).get());
  TEST_ASSERT_NOT_NULL(fs.open("/a", OpenMode::Read).get());  // só uma falha
  fs.failNextOp(Op::Rename);
  TEST_ASSERT_FALSE(fs.rename("/a", "/b"));
  TEST_ASSERT_TRUE(fs.exists("/a"));
  fs.failNextOp(Op::Remove);
  TEST_ASSERT_FALSE(fs.remove("/a"));
  TEST_ASSERT_TRUE(fs.exists("/a"));
  fs.failNextOp(Op::Mkdirs);
  TEST_ASSERT_FALSE(fs.mkdirs("/q"));
  fs.failNextOp(Op::Write);
  auto w = fs.open("/w", OpenMode::WriteTruncate);
  TEST_ASSERT_EQUAL_INT32(-1, w->write(reinterpret_cast<const uint8_t*>("x"), 1));
  fs.failNextOp(Op::Flush);
  TEST_ASSERT_FALSE(w->flush());
  auto r = fs.open("/a", OpenMode::Read);
  fs.failNextOp(Op::Read);
  uint8_t b[1];
  TEST_ASSERT_TRUE(r->read(b, 1) < 0);
  fs.failNextOp(Op::Seek);
  TEST_ASSERT_FALSE(r->seek(0));
  fs.failNextOp(Op::List);
  ListCtx c;
  TEST_ASSERT_NOT_EQUAL((int)Status::Ok, (int)fs.list("/", listCb, &c));
  fs.failNextOp(Op::Open);
  fs.clearFailures();
  TEST_ASSERT_NOT_NULL(fs.open("/a", OpenMode::Read).get());
}

// ---- writeAtomically / readWithRecovery ----
void test_atomic_write_new_and_overwrite_leaves_no_residue() {
  MemFileSystem fs;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)writeStr(fs, "/s.txt", "v1"));
  Status st;
  TEST_ASSERT_EQUAL_STRING("v1", readStr(fs, "/s.txt", st).c_str());
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)writeStr(fs, "/s.txt", "v2"));
  TEST_ASSERT_EQUAL_STRING("v2", readStr(fs, "/s.txt", st).c_str());
  TEST_ASSERT_EQUAL_size_t(1, fs.fileCount());  // sem .tmp nem .bak
}

void test_read_missing_is_notfound() {
  MemFileSystem fs;
  Status st;
  readStr(fs, "/nada", st);
  TEST_ASSERT_EQUAL((int)Status::NotFound, (int)st);
}

void test_read_recovers_from_bak_when_main_missing() {
  // estado de um corte de energia entre o passo 2 e o 3 do protocolo
  MemFileSystem fs;
  fs.put("/s.txt.bak", "velho");
  fs.put("/s.txt.tmp", "novo-completo");
  Status st;
  TEST_ASSERT_EQUAL_STRING("velho", readStr(fs, "/s.txt", st).c_str());
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)st);
}

void test_read_ignores_tmp_when_main_exists() {
  MemFileSystem fs;
  fs.put("/s.txt", "bom");
  fs.put("/s.txt.tmp", "parc");  // corte no passo 1
  Status st;
  TEST_ASSERT_EQUAL_STRING("bom", readStr(fs, "/s.txt", st).c_str());
}

void test_read_recovers_from_bak_when_main_unreadable() {
  MemFileSystem fs;
  fs.put("/s.txt", "bom?");
  fs.put("/s.txt.bak", "bak");
  fs.failNextOp(Op::Open);  // falha ao abrir o principal
  Status st;
  TEST_ASSERT_EQUAL_STRING("bak", readStr(fs, "/s.txt", st).c_str());
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)st);
}

void test_read_truncated_reports_real_size() {
  MemFileSystem fs;
  fs.put("/s", "0123456789");
  uint8_t buf[4];
  size_t n = 0;
  TEST_ASSERT_EQUAL((int)Status::Truncated, (int)readWithRecovery(fs, "/s", buf, sizeof buf, n));
  TEST_ASSERT_EQUAL_size_t(10, n);
  TEST_ASSERT_EQUAL_UINT8_ARRAY("0123", buf, 4);
}

// Varre uma falha em cada passo (operação x ocorrência): a leitura nunca vê arquivo parcial.
void test_atomic_write_failure_at_every_step_recovers_old_or_new() {
  const Op ops[] = {Op::Open,   Op::Write,  Op::Flush, Op::Rename,
                    Op::Remove, Op::Mkdirs, Op::Read,  Op::ShortWrite, Op::CorruptWrite};
  for (Op op : ops) {
    for (uint32_t skip = 0; skip < 3; ++skip) {
      for (int hadOld = 0; hadOld < 2; ++hadOld) {
        MemFileSystem fs;
        if (hadOld) writeStr(fs, "/s.txt", "OLD");
        fs.failNextOp(op, skip);
        Status w = writeStr(fs, "/s.txt", "NEW-CONTENT");
        fs.clearFailures();
        Status st;
        std::string got = readStr(fs, "/s.txt", st);
        char msg[96];
        snprintf(msg, sizeof msg, "op=%d skip=%u hadOld=%d w=%d", (int)op, (unsigned)skip, hadOld, (int)w);
        if (w == Status::Ok) {
          TEST_ASSERT_EQUAL_MESSAGE((int)Status::Ok, (int)st, msg);
          TEST_ASSERT_EQUAL_STRING_MESSAGE("NEW-CONTENT", got.c_str(), msg);
        } else if (hadOld) {
          TEST_ASSERT_EQUAL_MESSAGE((int)Status::Ok, (int)st, msg);
          TEST_ASSERT_EQUAL_STRING_MESSAGE("OLD", got.c_str(), msg);
        } else {
          TEST_ASSERT_EQUAL_MESSAGE((int)Status::NotFound, (int)st, msg);
        }
      }
    }
  }
}

// Cartão cheio por trás do buffer: o write devolve sucesso, mas o arquivo fica menor (ou com lixo).
// A troca segura confere o X.tmp relendo antes de promover: o antigo X (e o .bak) não podem se perder.
void test_atomic_write_detects_silent_short_or_corrupt_write() {
  for (Op op : {Op::ShortWrite, Op::CorruptWrite}) {
    for (int hadOld = 0; hadOld < 2; ++hadOld) {
      MemFileSystem fs;
      if (hadOld) writeStr(fs, "/s.txt", "OLD");
      fs.failNextOp(op);
      char msg[48];
      snprintf(msg, sizeof msg, "op=%d hadOld=%d", (int)op, hadOld);
      TEST_ASSERT_EQUAL_MESSAGE((int)Status::IoError, (int)writeStr(fs, "/s.txt", "NEW-CONTENT"), msg);
      Status st;
      const std::string got = readStr(fs, "/s.txt", st);
      if (hadOld) {
        TEST_ASSERT_EQUAL_MESSAGE((int)Status::Ok, (int)st, msg);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("OLD", got.c_str(), msg);
      } else {
        TEST_ASSERT_EQUAL_MESSAGE((int)Status::NotFound, (int)st, msg);
      }
      TEST_ASSERT_FALSE_MESSAGE(fs.exists("/s.txt.tmp"), msg);
      TEST_ASSERT_EQUAL_size_t_MESSAGE(hadOld ? 1 : 0, fs.fileCount(), msg);
    }
  }
}

void test_atomic_write_failure_reports_error_status() {
  MemFileSystem fs;
  fs.failNextOp(Op::Write);
  TEST_ASSERT_NOT_EQUAL((int)Status::Ok, (int)writeStr(fs, "/s", "x"));
  fs.failNextOp(Op::Open);
  TEST_ASSERT_NOT_EQUAL((int)Status::Ok, (int)writeStr(fs, "/s", "x"));
}

void test_atomic_write_succeeds_after_crash_leftovers() {
  // sobras de um corte anterior: .tmp parcial e .bak velho com o principal presente
  MemFileSystem fs;
  fs.put("/s", "atual");
  fs.put("/s.tmp", "lixo");
  fs.put("/s.bak", "bakvelho");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)writeStr(fs, "/s", "novo"));
  Status st;
  TEST_ASSERT_EQUAL_STRING("novo", readStr(fs, "/s", st).c_str());
  TEST_ASSERT_EQUAL_size_t(1, fs.fileCount());
}

// ---- parseKeyValues ----
void test_kv_basic_pairs_and_crlf() {
  Pairs p = parse("versao=1\r\nfonte.leitura=a.vlw\nbrilho.nivel=80");
  TEST_ASSERT_EQUAL_size_t(3, p.v.size());
  TEST_ASSERT_EQUAL_STRING("versao", p.v[0].first.c_str());
  TEST_ASSERT_EQUAL_STRING("1", p.v[0].second.c_str());
  TEST_ASSERT_EQUAL_STRING("a.vlw", p.v[1].second.c_str());
  TEST_ASSERT_EQUAL_STRING("80", p.v[2].second.c_str());  // sem \n final
}

void test_kv_bad_lines_ignored() {
  Pairs p = parse("versao=1\nlixo sem igual\n=semchave\n\n# comentario\nok=2\n=\nvazio=\n");
  TEST_ASSERT_EQUAL_size_t(3, p.v.size());
  TEST_ASSERT_EQUAL_STRING("versao", p.v[0].first.c_str());
  TEST_ASSERT_EQUAL_STRING("ok", p.v[1].first.c_str());
  TEST_ASSERT_EQUAL_STRING("vazio", p.v[2].first.c_str());
  TEST_ASSERT_EQUAL_STRING("", p.v[2].second.c_str());
}

void test_kv_value_may_contain_equals_and_is_trimmed() {
  Pairs p = parse("  chave  =  a=b c  \n");
  TEST_ASSERT_EQUAL_size_t(1, p.v.size());
  TEST_ASSERT_EQUAL_STRING("chave", p.v[0].first.c_str());
  TEST_ASSERT_EQUAL_STRING("a=b c", p.v[0].second.c_str());
}

void test_kv_huge_line_and_embedded_nul_are_skipped_not_fatal() {
  std::string big = "k=" + std::string(5000, 'x') + "\nok=1\n";
  Pairs p = parse(big);
  TEST_ASSERT_EQUAL_size_t(1, p.v.size());
  TEST_ASSERT_EQUAL_STRING("ok", p.v[0].first.c_str());
  std::string nul("a=b\0c\nz=1\n", 10);
  Pairs q = parse(nul);
  TEST_ASSERT_EQUAL_size_t(1, q.v.size());
  TEST_ASSERT_EQUAL_STRING("z", q.v[0].first.c_str());
}

void test_kv_empty_text() {
  Pairs p;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)parseKeyValues("", 0, collect, &p));
  TEST_ASSERT_EQUAL_size_t(0, p.v.size());
}

// ---- BookId ----
void test_bookid_known_vectors() {
  // Valores calculados à parte (Python): FNV-1a 64 sobre tamanho (8 bytes LE) + primeiros 4096 bytes.
  MemFileSystem fs;
  fs.put("/hello", "hello");
  fs.put("/empty", "");
  TEST_ASSERT_EQUAL_STRING("ff7a61ff11320f78", hex(idOf(fs, "/hello")).c_str());
  TEST_ASSERT_EQUAL_STRING("a8c7f832281a39c5", hex(idOf(fs, "/empty")).c_str());
  std::string big;
  for (int i = 0; i < 10000; ++i) big.push_back(static_cast<char>((i * 7 + 3) % 256));
  fs.put("/big", big);
  TEST_ASSERT_EQUAL_STRING("30f42b95f6277338", hex(idOf(fs, "/big")).c_str());
}

void test_bookid_ignores_name_and_content_after_4096_but_not_size() {
  MemFileSystem fs;
  std::string head(4096, 'a');
  fs.put("/x/um.txt", head + "tail1");
  fs.put("/y/outro-nome.txt", head + "tail1");
  TEST_ASSERT_TRUE(idOf(fs, "/x/um.txt") == idOf(fs, "/y/outro-nome.txt"));  // igual depois de renomear
  fs.put("/z.txt", head + "tail2");  // mesmo tamanho, difere só depois de 4096 B
  TEST_ASSERT_TRUE(idOf(fs, "/x/um.txt") == idOf(fs, "/z.txt"));
  fs.put("/w.txt", head + "tail22");  // tamanho diferente
  TEST_ASSERT_TRUE(idOf(fs, "/x/um.txt") != idOf(fs, "/w.txt"));
  fs.put("/v.txt", "b" + head.substr(1) + "tail1");  // conteúdo diferente dentro dos 4096
  TEST_ASSERT_TRUE(idOf(fs, "/x/um.txt") != idOf(fs, "/v.txt"));
}

void test_bookid_seeks_to_start_and_reports_io_error() {
  MemFileSystem fs;
  fs.put("/a", "hello");
  auto f = fs.open("/a", OpenMode::Read);
  uint8_t b[3];
  f->read(b, 3);  // desloca a posição
  BookId id = 0;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)computeBookId(*f, id));
  TEST_ASSERT_EQUAL_STRING("ff7a61ff11320f78", hex(id).c_str());
  fs.failNextOp(Op::Read);
  TEST_ASSERT_EQUAL((int)Status::IoError, (int)computeBookId(*f, id));
}

// Abertura do livro (issue #3): o BookId sai dos mesmos 4 KB já lidos para detectar a codificação.
void test_bookid_from_prefix_matches_file_hash() {
  const uint8_t hello[] = {'h', 'e', 'l', 'l', 'o'};
  TEST_ASSERT_EQUAL_STRING("ff7a61ff11320f78", hex(bookIdFromPrefix(hello, 5, 5)).c_str());
  MemFileSystem fs;
  std::string big(6000, 'q');
  big[100] = 'z';
  fs.put("/b.txt", big);
  // Só os primeiros kBookIdPrefixBytes contam; mais bytes no buffer são ignorados.
  TEST_ASSERT_TRUE(idOf(fs, "/b.txt") ==
                   bookIdFromPrefix(reinterpret_cast<const uint8_t*>(big.data()), big.size(), big.size()));
  TEST_ASSERT_TRUE(idOf(fs, "/b.txt") ==
                   bookIdFromPrefix(reinterpret_cast<const uint8_t*>(big.data()), kBookIdPrefixBytes, big.size()));
}

void test_bookid_hex_is_16_lowercase_digits() {
  char h[17];
  bookIdToHex(0xABCDEF0123456789ull, h);
  TEST_ASSERT_EQUAL_STRING("abcdef0123456789", h);
  bookIdToHex(0x1ull, h);
  TEST_ASSERT_EQUAL_STRING("0000000000000001", h);
}

// ---- Meta / Progress ----
void test_meta_roundtrip_and_path() {
  MemFileSystem fs;
  BookMeta m{text::Encoding::Cp1252, 1};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveMeta(fs, 0xABCDEF0123456789ull, m));
  TEST_ASSERT_TRUE(fs.exists("/.cyd/books/abcdef0123456789/meta.txt"));
  BookMeta out{text::Encoding::Utf8, 0};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadMeta(fs, 0xABCDEF0123456789ull, out));
  TEST_ASSERT_EQUAL((int)text::Encoding::Cp1252, (int)out.encoding);
  TEST_ASSERT_EQUAL_UINT8(1, out.paragraphMode);
  m = {text::Encoding::Utf8, 0};
  saveMeta(fs, 0xABCDEF0123456789ull, m);
  loadMeta(fs, 0xABCDEF0123456789ull, out);
  TEST_ASSERT_EQUAL((int)text::Encoding::Utf8, (int)out.encoding);
}

void test_meta_missing_and_corrupt() {
  MemFileSystem fs;
  BookMeta out{};
  TEST_ASSERT_EQUAL((int)Status::NotFound, (int)loadMeta(fs, 1, out));
  fs.put("/.cyd/books/0000000000000001/meta.txt", "isto nao e um meta\n");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadMeta(fs, 1, out));
  fs.put("/.cyd/books/0000000000000001/meta.txt", "versao=1\ncodificacao=klingon\nmodo_paragrafo=0\n");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadMeta(fs, 1, out));
}

void test_progress_roundtrip_extremes() {
  MemFileSystem fs;
  BookProgress p{65535, 4294967295u, 1000, 4294967295u, true};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveProgress(fs, 7, p));
  BookProgress o{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadProgress(fs, 7, o));
  TEST_ASSERT_EQUAL_UINT16(65535, o.chapter);
  TEST_ASSERT_EQUAL_UINT32(4294967295u, o.offset);
  TEST_ASSERT_EQUAL_UINT16(1000, o.permille);
  TEST_ASSERT_EQUAL_UINT32(4294967295u, o.flowVersion);
  TEST_ASSERT_TRUE(o.problem);
  BookProgress q{0, 0, 0, 1, false};
  saveProgress(fs, 7, q);
  loadProgress(fs, 7, o);
  TEST_ASSERT_EQUAL_UINT32(0, o.offset);
  TEST_ASSERT_FALSE(o.problem);
  TEST_ASSERT_EQUAL_UINT32(1, o.flowVersion);
}

void test_progress_missing_corrupt_and_recovery() {
  MemFileSystem fs;
  BookProgress o{};
  TEST_ASSERT_EQUAL((int)Status::NotFound, (int)loadProgress(fs, 9, o));
  const char* path = "/.cyd/books/0000000000000009/progress.txt";
  fs.put(path, "versao=1\ncapitulo=abc\noffset=1\npermille=1\nversao_fluxo=1\nproblema=0\n");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadProgress(fs, 9, o));
  fs.put(path, "versao=1\ncapitulo=1\noffset=99999999999\npermille=1\nversao_fluxo=1\nproblema=0\n");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadProgress(fs, 9, o));  // estoura uint32
  fs.put(path, "versao=1\ncapitulo=1\noffset=1\npermille=1001\nversao_fluxo=1\nproblema=0\n");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadProgress(fs, 9, o));  // permille > 1000
  // principal ausente, .bak íntegro (corte entre os passos 2 e 3): recupera
  fs.remove(path);
  fs.put(std::string(path) + ".bak", "versao=1\ncapitulo=2\noffset=300\npermille=250\nversao_fluxo=3\nproblema=0\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadProgress(fs, 9, o));
  TEST_ASSERT_EQUAL_UINT16(2, o.chapter);
  TEST_ASSERT_EQUAL_UINT32(300, o.offset);
}

// ADR-0012 §4: "se X falta ou está inválido, usa X.bak" — X legível mas que não interpreta também vale.
void test_progress_and_meta_corrupt_main_falls_back_to_bak() {
  MemFileSystem fs;
  const char* prog = "/.cyd/books/000000000000000a/progress.txt";
  fs.put(prog, "versao=1\ncapitulo=1\n");  // corte no meio de uma gravação fora do protocolo
  fs.put(std::string(prog) + ".bak", "versao=1\ncapitulo=4\noffset=777\npermille=40\nversao_fluxo=1\nproblema=1\n");
  BookProgress o{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadProgress(fs, 10, o));
  TEST_ASSERT_EQUAL_UINT16(4, o.chapter);
  TEST_ASSERT_EQUAL_UINT32(777, o.offset);
  TEST_ASSERT_TRUE(o.problem);
  const char* meta = "/.cyd/books/000000000000000a/meta.txt";
  fs.put(meta, "lixo");
  fs.put(std::string(meta) + ".bak", "versao=1\ncodificacao=cp1252\nmodo_paragrafo=1\n");
  BookMeta m{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadMeta(fs, 10, m));
  TEST_ASSERT_EQUAL((int)text::Encoding::Cp1252, (int)m.encoding);
  // Os dois inválidos: Corrupt.
  fs.put(std::string(prog) + ".bak", "lixo");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadProgress(fs, 10, o));
}

void test_settings_corrupt_main_falls_back_to_bak() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt", "brilho.nivel=5\n");  // sem versao=: inválido
  fs.put("/.cyd/settings.txt.bak", "versao=1\nbrilho.nivel=42\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(42, s.brightness);
}

void test_progress_save_failure_keeps_previous() {
  MemFileSystem fs;
  BookProgress a{1, 100, 10, 1, false}, b{2, 200, 20, 1, false};
  saveProgress(fs, 5, a);
  fs.failNextOp(Op::Rename, 1);  // falha ao promover o .tmp
  TEST_ASSERT_NOT_EQUAL((int)Status::Ok, (int)saveProgress(fs, 5, b));
  BookProgress o{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadProgress(fs, 5, o));
  TEST_ASSERT_EQUAL_UINT32(100, o.offset);
}

// ---- Settings ----
void test_settings_defaults() {
  Settings d = defaultSettings();
  TEST_ASSERT_EQUAL_STRING("literata-20.vlw", d.readingFont);
  TEST_ASSERT_EQUAL_UINT8(10, d.marginPx);
  TEST_ASSERT_EQUAL_UINT8(120, d.lineSpacingPct);
  TEST_ASSERT_EQUAL_UINT8(16, d.indentPx);
  TEST_ASSERT_FALSE(d.justify);
  TEST_ASSERT_EQUAL_UINT8(80, d.brightness);
  TEST_ASSERT_EQUAL_UINT32(60, d.dimAfterS);
  TEST_ASSERT_EQUAL_UINT32(120, d.offAfterS);
  TEST_ASSERT_EQUAL_UINT32(600, d.sleepAfterS);  // ADR-0010 §8: 10 min
  TEST_ASSERT_FALSE(d.batteryInstalled);
  TEST_ASSERT_EQUAL_UINT16(2000, d.batteryDividerX1000);
  TEST_ASSERT_FALSE(d.openLastBook);
  TEST_ASSERT_TRUE(d.soundOn && d.vibeOn);  // eventos raros avisam de fábrica
  TEST_ASSERT_EQUAL_UINT8(60, d.soundVolume);
  TEST_ASSERT_EQUAL_UINT8(3, d.vibeStrength);
  TEST_ASSERT_EQUAL((int)ReadingCue::None, (int)d.pageCue);  // virar página e tocar: calados
  TEST_ASSERT_EQUAL((int)ReadingCue::None, (int)d.tapCue);
}

void test_settings_missing_gives_defaults_and_notfound() {
  MemFileSystem fs;
  Settings s{};
  s.marginPx = 99;
  TEST_ASSERT_EQUAL((int)Status::NotFound, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(10, s.marginPx);
  TEST_ASSERT_EQUAL_STRING("literata-20.vlw", s.readingFont);
}

void test_settings_roundtrip() {
  MemFileSystem fs;
  Settings a = defaultSettings();
  std::strcpy(a.readingFont, "outra-fonte-16.vlw");
  a.marginPx = 20;
  a.lineSpacingPct = 150;
  a.indentPx = 0;
  a.justify = true;
  a.brightness = 100;
  a.dimAfterS = 30;
  a.offAfterS = 90;
  a.sleepAfterS = 600;
  a.batteryInstalled = true;
  a.batteryDividerX1000 = 1987;
  a.openLastBook = true;
  a.soundOn = false;
  a.soundVolume = 25;
  a.vibeOn = false;
  a.vibeStrength = 1;
  a.pageCue = ReadingCue::Vibe;
  a.tapCue = ReadingCue::Both;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveSettings(fs, a));
  TEST_ASSERT_TRUE(fs.exists("/.cyd/settings.txt"));
  Settings b{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL_STRING("outra-fonte-16.vlw", b.readingFont);
  TEST_ASSERT_EQUAL_UINT8(20, b.marginPx);
  TEST_ASSERT_EQUAL_UINT8(150, b.lineSpacingPct);
  TEST_ASSERT_EQUAL_UINT8(0, b.indentPx);
  TEST_ASSERT_TRUE(b.justify);
  TEST_ASSERT_EQUAL_UINT8(100, b.brightness);
  TEST_ASSERT_EQUAL_UINT32(30, b.dimAfterS);
  TEST_ASSERT_EQUAL_UINT32(90, b.offAfterS);
  TEST_ASSERT_EQUAL_UINT32(600, b.sleepAfterS);
  TEST_ASSERT_TRUE(b.batteryInstalled);
  TEST_ASSERT_EQUAL_UINT16(1987, b.batteryDividerX1000);
  TEST_ASSERT_TRUE(b.openLastBook);
  TEST_ASSERT_FALSE(b.soundOn || b.vibeOn);
  TEST_ASSERT_EQUAL_UINT8(25, b.soundVolume);
  TEST_ASSERT_EQUAL_UINT8(1, b.vibeStrength);
  TEST_ASSERT_EQUAL((int)ReadingCue::Vibe, (int)b.pageCue);
  TEST_ASSERT_EQUAL((int)ReadingCue::Both, (int)b.tapCue);
  fs.put("/.cyd/settings.txt", "versao=1\nvibra.forca=muita\nsom.pagina=talvez\nsom.volume=101\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));  // inválidos: padrão
  TEST_ASSERT_EQUAL_UINT8(3, b.vibeStrength);
  TEST_ASSERT_EQUAL((int)ReadingCue::None, (int)b.pageCue);
  TEST_ASSERT_EQUAL_UINT8(60, b.soundVolume);
}

// Fase 3: servidor NTP do relógio — padrão, ida e volta e valores inválidos ignorados. O fuso não é
// configurável (core::kTimezone): uma linha rede.fuso antiga é ignorada.
void test_settings_clock_keys() {
  const Settings d = defaultSettings();
  TEST_ASSERT_EQUAL_STRING("pool.ntp.org", d.ntpServer);
  MemFileSystem fs;
  Settings a = defaultSettings();
  std::strcpy(a.ntpServer, "a.st1.ntp.br");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveSettings(fs, a));
  Settings b{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL_STRING("a.st1.ntp.br", b.ntpServer);
  fs.put("/.cyd/settings.txt", "versao=1\nrede.ntp=tem espaco\nrede.fuso=EST5EDT\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL_STRING("pool.ntp.org", b.ntpServer);
  fs.put("/.cyd/settings.txt", "versao=1\nrede.ntp=\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL_STRING("pool.ntp.org", b.ntpServer);
}

// Issue #45: leitura.ilustracoes — padrão sim; ida e volta; valor inválido fica no padrão.
void test_settings_illustrations_key() {
  TEST_ASSERT_TRUE(defaultSettings().illustrations);
  MemFileSystem fs;
  Settings a = defaultSettings();
  a.illustrations = false;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveSettings(fs, a));
  Settings b{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_FALSE(b.illustrations);
  fs.put("/.cyd/settings.txt", "versao=1\nleitura.ilustracoes=talvez\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_TRUE(b.illustrations);
  fs.put("/.cyd/settings.txt", "versao=1\nleitura.ilustracoes=0\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_FALSE(b.illustrations);
}

void test_settings_unknown_keys_ignored_missing_keys_default() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt", "versao=1\nfuturo.chave=9\nbrilho.nivel=55\nlinha ruim\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(55, s.brightness);
  TEST_ASSERT_EQUAL_UINT8(10, s.marginPx);  // ausente -> padrão
  TEST_ASSERT_EQUAL_UINT32(60, s.dimAfterS);
}

void test_settings_invalid_values_keep_default() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt",
         "versao=1\nbrilho.nivel=101\nlayout.margem_px=300\nenergia.dormir_s=-5\nlayout.justificar=talvez\n"
         "bateria.divisor_x1000=70000\nlayout.recuo_px=12\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(80, s.brightness);
  TEST_ASSERT_EQUAL_UINT8(10, s.marginPx);
  TEST_ASSERT_EQUAL_UINT32(600, s.sleepAfterS);
  TEST_ASSERT_FALSE(s.justify);
  TEST_ASSERT_EQUAL_UINT16(2000, s.batteryDividerX1000);
  TEST_ASSERT_EQUAL_UINT8(12, s.indentPx);  // válido no mesmo arquivo continua valendo
}

// Tempos de energia limitados a 1 dia (86.400 s): acima disso a linha é ignorada (padrão), e s*1000 nunca
// estoura o uint32 de milissegundos da PowerPolicy (4.294.968 s * 1000 dá a volta e escureceria na hora).
void test_settings_energy_timeouts_limited_to_one_day() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt",
         "versao=1\nenergia.escurecer_s=86400\nenergia.apagar_s=86401\nenergia.dormir_s=4294968\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT32(86400, s.dimAfterS);
  TEST_ASSERT_EQUAL_UINT32(120, s.offAfterS);   // fora da faixa -> padrão
  TEST_ASSERT_EQUAL_UINT32(600, s.sleepAfterS);  // fora da faixa -> padrão (10 min)
}

// settings.txt editado à mão com mais de 1 KB: vale o que coube no buffer, menos a linha cortada no limite
// (antes tudo voltava ao padrão e a próxima gravação apagava os ajustes do arquivo).
void test_settings_over_1kb_keeps_what_fits_and_drops_cut_line() {
  std::string t = "versao=1\nbrilho.nivel=42\n#" + std::string(985, 'x') + "\n";
  TEST_ASSERT_EQUAL_size_t(1012, t.size());
  t += "som.volume=77\nlayout.margem_px=33\n";  // byte 1023 cai em "som.volume=7"; a margem fica de fora
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt", t);
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(42, s.brightness);
  TEST_ASSERT_EQUAL_UINT8(60, s.soundVolume);  // linha cortada descartada (não vira 7)
  TEST_ASSERT_EQUAL_UINT8(10, s.marginPx);
}

void test_settings_corrupt_gives_defaults_and_corrupt_status() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt", std::string("\x01\x02\xFF binario sem chave valor"));
  Settings s{};
  s.brightness = 3;
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(80, s.brightness);
}

void test_settings_font_too_long_is_ignored() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt", "versao=1\nfonte.leitura=" + std::string(100, 'f') + "\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_STRING("literata-20.vlw", s.readingFont);
}

void test_settings_save_failure_returns_error_and_keeps_old() {
  MemFileSystem fs;
  Settings a = defaultSettings();
  a.brightness = 40;
  saveSettings(fs, a);
  a.brightness = 90;
  fs.failNextOp(Op::Write);
  TEST_ASSERT_NOT_EQUAL((int)Status::Ok, (int)saveSettings(fs, a));
  Settings b{};
  loadSettings(fs, b);
  TEST_ASSERT_EQUAL_UINT8(40, b.brightness);
}

// ---- Configurações da fase 2b (0.3.0) ----
void test_settings_2b_defaults() {
  Settings d = defaultSettings();
  TEST_ASSERT_EQUAL_UINT8(15, d.fontPx);
  TEST_ASSERT_FALSE(d.fontInRam);
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Theme), static_cast<int>(d.readingColors));
  TEST_ASSERT_EQUAL_STRING("classico", d.theme);
  TEST_ASSERT_FALSE(d.autoBrightness);
  TEST_ASSERT_EQUAL_UINT8(10, d.autoMinPct);
  TEST_ASSERT_EQUAL_UINT16(100, d.ldrBright);
  TEST_ASSERT_EQUAL_UINT16(2500, d.ldrDark);
}

void test_settings_2b_roundtrip() {
  MemFileSystem fs;
  Settings a = defaultSettings();
  a.fontPx = 22;
  a.fontInRam = true;
  a.readingColors = ReadingColors::Sepia;
  std::strcpy(a.theme, "noturno");
  a.autoBrightness = true;
  a.autoMinPct = 3;
  a.ldrBright = 0;
  a.ldrDark = 4095;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveSettings(fs, a));
  Settings b{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL_UINT8(22, b.fontPx);
  TEST_ASSERT_TRUE(b.fontInRam);
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Sepia), static_cast<int>(b.readingColors));
  TEST_ASSERT_EQUAL_STRING("noturno", b.theme);
  TEST_ASSERT_TRUE(b.autoBrightness);
  TEST_ASSERT_EQUAL_UINT8(3, b.autoMinPct);
  TEST_ASSERT_EQUAL_UINT16(0, b.ldrBright);
  TEST_ASSERT_EQUAL_UINT16(4095, b.ldrDark);
  // O arquivo continua com a chave obsoleta (volta para a 0.2.0) e com os nomes legíveis.
  auto f = fs.open("/.cyd/settings.txt", OpenMode::Read);
  char text[1024] = {0};
  f->read(reinterpret_cast<uint8_t*>(text), sizeof text - 1);
  TEST_ASSERT_NOT_NULL(std::strstr(text, "versao=1\n"));
  TEST_ASSERT_NOT_NULL(std::strstr(text, "fonte.leitura=literata-20.vlw\n"));
  TEST_ASSERT_NOT_NULL(std::strstr(text, "leitura.cores=sepia\n"));
  TEST_ASSERT_NOT_NULL(std::strstr(text, "fonte.memoria=ram\n"));
}

void test_settings_2b_invalid_values_keep_default() {
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt",
         "versao=1\nfonte.tamanho=16\nfonte.memoria=sd\nleitura.cores=roxo\ntema=Win 7!\nbrilho.auto=2\n"
         "brilho.auto_min=101\nbrilho.ldr_claro=4096\nbrilho.ldr_escuro=-1\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(15, s.fontPx);  // 16 não é um tamanho embutido
  TEST_ASSERT_FALSE(s.fontInRam);
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Theme), static_cast<int>(s.readingColors));
  TEST_ASSERT_EQUAL_STRING("classico", s.theme);
  TEST_ASSERT_FALSE(s.autoBrightness);
  TEST_ASSERT_EQUAL_UINT8(10, s.autoMinPct);
  TEST_ASSERT_EQUAL_UINT16(100, s.ldrBright);
  TEST_ASSERT_EQUAL_UINT16(2500, s.ldrDark);
}

void test_settings_02_file_still_loads_with_new_defaults() {
  // settings.txt gravado pela 0.2.0 (sem as chaves novas): carrega e as chaves novas ficam no padrão.
  MemFileSystem fs;
  fs.put("/.cyd/settings.txt",
         "versao=1\nfonte.leitura=literata-20.vlw\nlayout.margem_px=12\nbrilho.nivel=60\n");
  Settings s{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, s));
  TEST_ASSERT_EQUAL_UINT8(12, s.marginPx);
  TEST_ASSERT_EQUAL_UINT8(60, s.brightness);
  TEST_ASSERT_EQUAL_UINT8(15, s.fontPx);
  TEST_ASSERT_EQUAL_STRING("classico", s.theme);
}

void test_reading_sizes_table_and_steps() {
  TEST_ASSERT_EQUAL_UINT32(5, kReadingSizeCount);
  TEST_ASSERT_EQUAL_UINT8(15, kDefaultReadingSize);
  TEST_ASSERT_EQUAL_INT(1, readingSizeIndex(15));
  TEST_ASSERT_EQUAL_INT(-1, readingSizeIndex(16));
  TEST_ASSERT_EQUAL_UINT8(17, stepReadingSize(15, +1));
  TEST_ASSERT_EQUAL_UINT8(13, stepReadingSize(15, -1));
  TEST_ASSERT_EQUAL_UINT8(13, stepReadingSize(13, -1));  // para na ponta
  TEST_ASSERT_EQUAL_UINT8(22, stepReadingSize(22, +1));
  TEST_ASSERT_EQUAL_UINT8(22, stepReadingSize(19, +1));
  TEST_ASSERT_EQUAL_UINT8(19, nearestReadingSize(20));  // 20 px (fonte da 0.2.0) -> 19
  TEST_ASSERT_EQUAL_UINT8(17, stepReadingSize(16, +1));  // fora da tabela: parte do mais próximo (15)
  TEST_ASSERT_EQUAL_UINT8(13, nearestReadingSize(0));
  TEST_ASSERT_EQUAL_UINT8(22, nearestReadingSize(200));
}

void setUp() {}
void tearDown() {}

// ---- Fase 5 (issue #21): ordem da biblioteca, níveis de margem/entrelinha, marcadores ----
void test_settings_library_sort_roundtrip_and_default() {
  TEST_ASSERT_EQUAL(static_cast<int>(LibrarySort::Title), static_cast<int>(defaultSettings().librarySort));
  MemFileSystem fs;
  Settings a = defaultSettings();
  a.librarySort = LibrarySort::Recent;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveSettings(fs, a));
  std::string text;
  TEST_ASSERT_TRUE(fs.get("/.cyd/settings.txt", text));
  TEST_ASSERT_NOT_NULL(std::strstr(text.c_str(), "biblioteca.ordem=recentes\n"));
  Settings b{};
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL(static_cast<int>(LibrarySort::Recent), static_cast<int>(b.librarySort));
  fs.put("/.cyd/settings.txt", "versao=1\nbiblioteca.ordem=autor\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL(static_cast<int>(LibrarySort::Author), static_cast<int>(b.librarySort));
  fs.put("/.cyd/settings.txt", "versao=1\nbiblioteca.ordem=data\n");  // inválido -> padrão
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadSettings(fs, b));
  TEST_ASSERT_EQUAL(static_cast<int>(LibrarySort::Title), static_cast<int>(b.librarySort));
}

void test_layout_levels_steps_and_nearest() {
  // O nível do meio é o padrão de sempre.
  TEST_ASSERT_EQUAL_UINT8(defaultSettings().marginPx, kMarginLevels[1]);
  TEST_ASSERT_EQUAL_UINT8(defaultSettings().lineSpacingPct, kSpacingLevels[1]);
  TEST_ASSERT_EQUAL_UINT8(18, stepLevel(kMarginLevels, 10, +1));
  TEST_ASSERT_EQUAL_UINT8(18, stepLevel(kMarginLevels, 18, +1));  // para na ponta
  TEST_ASSERT_EQUAL_UINT8(4, stepLevel(kMarginLevels, 10, -1));
  TEST_ASSERT_EQUAL_UINT8(4, stepLevel(kMarginLevels, 4, -1));
  // Valor fora da tabela (arquivo antigo): vai ao vizinho daquele lado.
  TEST_ASSERT_EQUAL_UINT8(18, stepLevel(kMarginLevels, 12, +1));
  TEST_ASSERT_EQUAL_UINT8(10, stepLevel(kMarginLevels, 12, -1));
  TEST_ASSERT_EQUAL_UINT8(140, stepLevel(kSpacingLevels, 160, +1));
  TEST_ASSERT_EQUAL_UINT8(140, stepLevel(kSpacingLevels, 160, -1));
  TEST_ASSERT_EQUAL_UINT32(1, nearestLevel(kMarginLevels, 12));
  TEST_ASSERT_EQUAL_UINT32(2, nearestLevel(kMarginLevels, 24));
  TEST_ASSERT_EQUAL_UINT32(0, nearestLevel(kSpacingLevels, 100));
  TEST_ASSERT_EQUAL_UINT32(2, nearestLevel(kSpacingLevels, 180));
}

static Bookmark mark(uint16_t ch, uint32_t off, uint32_t ver, uint16_t pm, const char* label, const char* snip) {
  Bookmark b;
  b.chapter = ch;
  b.offset = off;
  b.flowVersion = ver;
  b.permille = pm;
  std::snprintf(b.label, sizeof b.label, "%s", label);
  std::snprintf(b.snippet, sizeof b.snippet, "%s", snip);
  return b;
}

void test_bookmarks_missing_is_empty_notfound() {
  MemFileSystem fs;
  BookmarkList l;
  l.count = 3;
  TEST_ASSERT_EQUAL((int)Status::NotFound, (int)loadBookmarks(fs, 7, l));
  TEST_ASSERT_EQUAL_UINT8(0, l.count);
}

void test_bookmarks_roundtrip_sorted_next_to_progress() {
  MemFileSystem fs;
  BookmarkList l;
  TEST_ASSERT_TRUE(l.add(mark(3, 500, 2, 400, "Capítulo III", "Era uma vez")));
  TEST_ASSERT_TRUE(l.add(mark(1, 9000, 2, 120, "Capítulo I", "No começo")));
  TEST_ASSERT_TRUE(l.add(mark(3, 100, 2, 390, "Capítulo III", "Antes")));
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveBookmarks(fs, 0xABCDEFull, l));
  TEST_ASSERT_TRUE(fs.exists("/.cyd/books/0000000000abcdef/bookmarks.txt"));
  TEST_ASSERT_FALSE(fs.exists("/.cyd/books/0000000000abcdef/bookmarks.txt.tmp"));
  BookmarkList r;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadBookmarks(fs, 0xABCDEFull, r));
  TEST_ASSERT_EQUAL_UINT8(3, r.count);
  // Ordem de posição no livro: (capítulo, offset).
  TEST_ASSERT_EQUAL_UINT16(1, r.items[0].chapter);
  TEST_ASSERT_EQUAL_UINT32(100, r.items[1].offset);
  TEST_ASSERT_EQUAL_UINT32(500, r.items[2].offset);
  TEST_ASSERT_EQUAL_UINT32(2, r.items[2].flowVersion);
  TEST_ASSERT_EQUAL_UINT16(400, r.items[2].permille);
  TEST_ASSERT_EQUAL_STRING("Capítulo III", r.items[2].label);
  TEST_ASSERT_EQUAL_STRING("Era uma vez", r.items[2].snippet);
}

void test_bookmarks_find_in_page_and_flow_version_rule() {
  BookmarkList l;
  l.add(mark(0, 1000, 0, 10, "", "a"));
  l.add(mark(0, 2500, 0, 20, "", "b"));
  TEST_ASSERT_EQUAL_INT(0, l.findInPage(0, 1000, 2000, 0));
  TEST_ASSERT_EQUAL_INT(0, l.findInPage(0, 900, 1001, 0));   // dentro da página (repaginou)
  TEST_ASSERT_EQUAL_INT(-1, l.findInPage(0, 1001, 2500, 0));  // fim exclusivo
  TEST_ASSERT_EQUAL_INT(1, l.findInPage(0, 2500, 2500, 0));   // página sem largura: só o início
  TEST_ASSERT_EQUAL_INT(-1, l.findInPage(1, 0, 5000, 0));     // outro capítulo
  // EPUB: versão do fluxo diferente -> vale o começo do capítulo (como o progress.txt).
  BookmarkList e;
  e.add(mark(4, 7000, 1, 300, "IV", "x"));
  TEST_ASSERT_EQUAL_UINT32(7000, BookmarkList::effectiveOffset(e.items[0], 1));
  TEST_ASSERT_EQUAL_UINT32(0, BookmarkList::effectiveOffset(e.items[0], 2));
  TEST_ASSERT_EQUAL_INT(-1, e.findInPage(4, 6000, 8000, 2));
  TEST_ASSERT_EQUAL_INT(0, e.findInPage(4, 0, 900, 2));
  TEST_ASSERT_EQUAL_INT(0, e.findInPage(4, 6000, 8000, 1));
}

void test_bookmarks_remove_in_page_and_limit() {
  BookmarkList l;
  for (uint32_t i = 0; i < kMaxBookmarks; ++i) TEST_ASSERT_TRUE(l.add(mark(0, i * 100, 0, 0, "", "")));
  TEST_ASSERT_FALSE(l.add(mark(0, 99999, 0, 0, "", "")));  // cheio
  TEST_ASSERT_EQUAL_UINT8(kMaxBookmarks, l.count);
  TEST_ASSERT_EQUAL_UINT8(3, l.removeInPage(0, 100, 400, 0));  // 100, 200, 300
  TEST_ASSERT_EQUAL_UINT8(kMaxBookmarks - 3, l.count);
  TEST_ASSERT_EQUAL_UINT32(0, l.items[0].offset);
  TEST_ASSERT_EQUAL_UINT32(400, l.items[1].offset);
  l.removeAt(0);
  TEST_ASSERT_EQUAL_UINT32(400, l.items[0].offset);
  l.removeAt(200);  // fora da lista: nada
  TEST_ASSERT_EQUAL_UINT8(kMaxBookmarks - 4, l.count);
}

void test_bookmarks_fields_sanitized_and_truncated_on_code_point() {
  char out[8];
  copyField(out, sizeof out, "  a\tb\n\nc  ");
  TEST_ASSERT_EQUAL_STRING("a b c", out);
  copyField(out, sizeof out, "abcdeçã");  // "abcde" + ç (2 B) não cabe inteiro com o NUL em 8 B? cabe: 7 B
  TEST_ASSERT_EQUAL_STRING("abcdeç", out);
  copyField(out, sizeof out, "abcdefçã");  // o ç ficaria pela metade: sai inteiro
  TEST_ASSERT_EQUAL_STRING("abcdef", out);
  // Rótulo/trecho com TAB/LF não quebram o arquivo.
  MemFileSystem fs;
  BookmarkList l;
  l.add(mark(0, 5, 0, 1, "rot\tulo", "linha1\nlinha2"));
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveBookmarks(fs, 1, l));
  BookmarkList r;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadBookmarks(fs, 1, r));
  TEST_ASSERT_EQUAL_UINT8(1, r.count);
  TEST_ASSERT_EQUAL_STRING("rot ulo", r.items[0].label);
  TEST_ASSERT_EQUAL_STRING("linha1 linha2", r.items[0].snippet);
}

void test_bookmarks_bad_lines_ignored_and_bak_recovery() {
  MemFileSystem fs;
  const char* path = "/.cyd/books/0000000000000002/bookmarks.txt";
  fs.put(path, "versao=1\n0\t10\t0\t5\t\tok\nlixo\n0\tx\t0\t5\t\t\n1\t20\t3\t1001\t\t\n0\t30\t0\t7\n");
  BookmarkList r;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadBookmarks(fs, 2, r));
  TEST_ASSERT_EQUAL_UINT8(2, r.count);  // permille > 1000 e offset não numérico saem
  TEST_ASSERT_EQUAL_STRING("ok", r.items[0].snippet);
  TEST_ASSERT_EQUAL_UINT32(30, r.items[1].offset);
  // Principal sem cabeçalho: vale o .bak.
  fs.put(path, "lixo sem cabecalho\n");
  fs.put(std::string(path) + ".bak", "versao=1\n2\t40\t1\t50\tII\tdo bak\n");
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadBookmarks(fs, 2, r));
  TEST_ASSERT_EQUAL_UINT8(1, r.count);
  TEST_ASSERT_EQUAL_STRING("do bak", r.items[0].snippet);
  fs.put(std::string(path) + ".bak", "outro lixo");
  TEST_ASSERT_EQUAL((int)Status::Corrupt, (int)loadBookmarks(fs, 2, r));
  TEST_ASSERT_EQUAL_UINT8(0, r.count);
}

void test_bookmarks_save_failure_keeps_previous() {
  MemFileSystem fs;
  BookmarkList a;
  a.add(mark(0, 1, 0, 0, "", "um"));
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)saveBookmarks(fs, 3, a));
  a.add(mark(0, 2, 0, 0, "", "dois"));
  fs.failNextOp(Op::Write);
  TEST_ASSERT_NOT_EQUAL((int)Status::Ok, (int)saveBookmarks(fs, 3, a));
  BookmarkList r;
  TEST_ASSERT_EQUAL((int)Status::Ok, (int)loadBookmarks(fs, 3, r));
  TEST_ASSERT_EQUAL_UINT8(1, r.count);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_mem_put_get_exists);
  RUN_TEST(test_mem_open_read_missing_is_null);
  RUN_TEST(test_mem_write_read_seek_size);
  RUN_TEST(test_mem_rename_fails_if_target_exists);
  RUN_TEST(test_mem_remove_and_mkdirs);
  RUN_TEST(test_mem_list_direct_children);
  RUN_TEST(test_mem_list_stops_when_callback_returns_false);
  RUN_TEST(test_mem_failure_injection_with_skip);
  RUN_TEST(test_atomic_write_new_and_overwrite_leaves_no_residue);
  RUN_TEST(test_read_missing_is_notfound);
  RUN_TEST(test_read_recovers_from_bak_when_main_missing);
  RUN_TEST(test_read_ignores_tmp_when_main_exists);
  RUN_TEST(test_read_recovers_from_bak_when_main_unreadable);
  RUN_TEST(test_read_truncated_reports_real_size);
  RUN_TEST(test_atomic_write_failure_at_every_step_recovers_old_or_new);
  RUN_TEST(test_atomic_write_detects_silent_short_or_corrupt_write);
  RUN_TEST(test_atomic_write_failure_reports_error_status);
  RUN_TEST(test_atomic_write_succeeds_after_crash_leftovers);
  RUN_TEST(test_kv_basic_pairs_and_crlf);
  RUN_TEST(test_kv_bad_lines_ignored);
  RUN_TEST(test_kv_value_may_contain_equals_and_is_trimmed);
  RUN_TEST(test_kv_huge_line_and_embedded_nul_are_skipped_not_fatal);
  RUN_TEST(test_kv_empty_text);
  RUN_TEST(test_bookid_known_vectors);
  RUN_TEST(test_bookid_ignores_name_and_content_after_4096_but_not_size);
  RUN_TEST(test_bookid_seeks_to_start_and_reports_io_error);
  RUN_TEST(test_bookid_hex_is_16_lowercase_digits);
  RUN_TEST(test_bookid_from_prefix_matches_file_hash);
  RUN_TEST(test_meta_roundtrip_and_path);
  RUN_TEST(test_meta_missing_and_corrupt);
  RUN_TEST(test_progress_roundtrip_extremes);
  RUN_TEST(test_progress_missing_corrupt_and_recovery);
  RUN_TEST(test_progress_and_meta_corrupt_main_falls_back_to_bak);
  RUN_TEST(test_settings_corrupt_main_falls_back_to_bak);
  RUN_TEST(test_progress_save_failure_keeps_previous);
  RUN_TEST(test_settings_defaults);
  RUN_TEST(test_settings_missing_gives_defaults_and_notfound);
  RUN_TEST(test_settings_roundtrip);
  RUN_TEST(test_settings_clock_keys);
  RUN_TEST(test_settings_illustrations_key);
  RUN_TEST(test_settings_unknown_keys_ignored_missing_keys_default);
  RUN_TEST(test_settings_invalid_values_keep_default);
  RUN_TEST(test_settings_energy_timeouts_limited_to_one_day);
  RUN_TEST(test_settings_over_1kb_keeps_what_fits_and_drops_cut_line);
  RUN_TEST(test_settings_corrupt_gives_defaults_and_corrupt_status);
  RUN_TEST(test_settings_font_too_long_is_ignored);
  RUN_TEST(test_settings_save_failure_returns_error_and_keeps_old);
  RUN_TEST(test_settings_2b_defaults);
  RUN_TEST(test_settings_2b_roundtrip);
  RUN_TEST(test_settings_2b_invalid_values_keep_default);
  RUN_TEST(test_settings_02_file_still_loads_with_new_defaults);
  RUN_TEST(test_reading_sizes_table_and_steps);
  RUN_TEST(test_settings_library_sort_roundtrip_and_default);
  RUN_TEST(test_layout_levels_steps_and_nearest);
  RUN_TEST(test_bookmarks_missing_is_empty_notfound);
  RUN_TEST(test_bookmarks_roundtrip_sorted_next_to_progress);
  RUN_TEST(test_bookmarks_find_in_page_and_flow_version_rule);
  RUN_TEST(test_bookmarks_remove_in_page_and_limit);
  RUN_TEST(test_bookmarks_fields_sanitized_and_truncated_on_code_point);
  RUN_TEST(test_bookmarks_bad_lines_ignored_and_bak_recovery);
  RUN_TEST(test_bookmarks_save_failure_keeps_previous);
  return UNITY_END();
}
