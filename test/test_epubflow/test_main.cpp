// test_epubflow — fase 2c (issue #12): EpubFlow (FlowSource sobre chNNNN.flw), cache do livro no cartão
// (book.idx, flow/<versão>/chNNNN.flw via .tmp), integração layout + fluxo de EPUB sobre o corpus inteiro
// (RF-06, RF-07), estilo por tipo de bloco (título, citação, lista, continuação, régua, imagem) e hifenização
// de Liang no layout.
#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "epub/BookCache.h"
#include "epub/EpubFlow.h"
#include "font/VlwMetrics.h"
#include "hyphen/Liang.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"
#include "layout/PageText.h"
#include "reader/ReaderSession.h"
#include "store/BookFiles.h"
#include "store/MemFileSystem.h"
#include "text/Utf8.h"

using cyd::Status;
using cyd::flow::BlockKind;
using cyd::flow::Item;
using cyd::flow::ItemKind;
using cyd::flow::Offset;
using namespace cyd::layout;
using cyd::epub::EpubFlow;
using cyd::store::MemFileSystem;

void setUp() {}
void tearDown() {}

namespace {
constexpr cyd::store::BookId kId = 0x0123456789ABCDEFull;
NoHyphenation gNoHyph;

std::string readAll(const std::string& path) {
  std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path.c_str());
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

size_t cpCount(const char* s) {
  size_t n = 0;
  for (; *s; ++s)
    if ((static_cast<uint8_t>(*s) & 0xC0) != 0x80) ++n;
  return n;
}

#define ASSERT_OK(x) TEST_ASSERT_EQUAL_MESSAGE(0, static_cast<int>(x), #x)

// ---- fluxo sintético -------------------------------------------------------------------------------------
// Corpo escrito à mão: B(tipo, continuação) abre bloco, S(bits) muda o estilo.
struct Body {
  std::string b;
  Body& B(uint8_t type, bool cont = false) {
    b += char(0x1E);
    b += char(0x40 | type | (cont ? 0x20 : 0));
    return *this;
  }
  Body& S(uint8_t bits) {
    b += char(0x1F);
    b += char(0x40 | bits);
    return *this;
  }
  Body& T(const char* s) {
    b += s;
    return *this;
  }
  Offset at() const { return Offset(cyd::epub::kFlowHeaderSize + b.size()); }  // deslocamento do próximo byte
  std::string file() const {
    cyd::epub::FlowHeader h;
    h.version = cyd::epub::kFlowVersion;
    h.bodySize = static_cast<uint32_t>(b.size());
    h.sourceCrc = 0xCAFEBABE;
    uint8_t hb[cyd::epub::kFlowHeaderSize];
    cyd::epub::writeFlowHeader(h, hb);
    return std::string(reinterpret_cast<const char*>(hb), sizeof hb) + b;
  }
};
constexpr uint8_t P = 1, H1 = 2, H2 = 3, Q = 8, LI = 9, HR = 10, IMG = 11;

// Fluxo aberto sobre um arquivo em memória, com janela de tamanho escolhido.
struct Flow {
  MemFileSystem fs;
  std::unique_ptr<cyd::store::File> file;
  std::vector<uint8_t> win;
  std::unique_ptr<EpubFlow> flow;
  Flow(const std::string& bytes, size_t window = 8192) : win(window) {
    fs.put("/c.flw", bytes);
    file = fs.open("/c.flw", cyd::store::OpenMode::Read);
    TEST_ASSERT_NOT_NULL(file.get());
    flow = std::make_unique<EpubFlow>(*file, win.data(), win.size());
  }
};

std::vector<Item> readAllItems(cyd::flow::FlowSource& f, Offset from = 0) {
  std::vector<Item> v;
  const Status st = f.seek(from);
  TEST_ASSERT_TRUE(st == Status::Ok || st == Status::End);
  for (;;) {
    Item it = f.next();
    v.push_back(it);
    if (it.kind == ItemKind::End) break;
    if (v.size() > 20000000) TEST_FAIL_MESSAGE("laço sem fim");
  }
  ASSERT_OK(f.lastError());
  return v;
}

bool sameItem(const Item& a, const Item& b) {
  return a.kind == b.kind && a.cp == b.cp && a.offset == b.offset && a.nextOffset == b.nextOffset &&
         (a.kind != ItemKind::Char || (a.block == b.block && a.continuation == b.continuation &&
                                       a.style.bold == b.style.bold && a.style.italic == b.style.italic));
}

// seek(offset de qualquer item) reproduz a mesma sequência a partir dele (estado reconstituído: tipo do
// bloco, continuação, estilo, BlockEnd pendente). Testa também seeks fora de ordem (o reaproveitamento de
// estado conhecido não pode mudar o resultado).
void checkSeekReproduces(EpubFlow& f, const std::vector<Item>& all, size_t stride, size_t look) {
  for (size_t i = 0; i + 1 < all.size(); i += stride) {
    const size_t k = (i * 7919) % (all.size() - 1);  // ordem embaralhada
    for (size_t idx : {i, k}) {
      if (all[idx].offset >= f.size()) continue;  // seek(size()) -> End direto (contrato do TxtFlow)
      ASSERT_OK(f.seek(all[idx].offset));
      for (size_t j = idx; j < all.size() && j < idx + look; ++j) {
        const Item it = f.next();
        if (!sameItem(it, all[j])) {
          char msg[160];
          std::snprintf(msg, sizeof msg, "seek(%u) item %u: kind %d/%d cp %u/%u off %u/%u", unsigned(all[idx].offset),
                        unsigned(j), int(it.kind), int(all[j].kind), unsigned(it.cp), unsigned(all[j].cp),
                        unsigned(it.offset), unsigned(all[j].offset));
          TEST_FAIL_MESSAGE(msg);
        }
      }
    }
  }
}

// Contrato do blockStartAtOrBefore: para cada caractere, o 1º caractere do seu bloco (0 antes do 1º).
void checkBlockStarts(EpubFlow& f, const std::vector<Item>& all, size_t stride) {
  Offset blockStart = 0;
  bool atStart = true;
  for (size_t i = 0; i < all.size(); ++i) {
    const Item& it = all[i];
    if (it.kind == ItemKind::Char) {
      if (atStart) {
        blockStart = it.offset;
        atStart = false;
      }
      if (i % stride == 0 || it.offset == blockStart) {
        TEST_ASSERT_EQUAL_UINT32(blockStart, f.blockStartAtOrBefore(it.offset));
        ASSERT_OK(f.lastError());
      }
    } else if (it.kind == ItemKind::BlockEnd) {
      // O marcador (offset do BlockEnd) pertence ao bloco anterior.
      if (it.offset < f.size()) TEST_ASSERT_EQUAL_UINT32(blockStart, f.blockStartAtOrBefore(it.offset));
      atStart = true;
    }
  }
}

// ---- livro inteiro: MemFileSystem + cache -----------------------------------------------------------------
struct Ws {
  uint8_t seg[cyd::inflate::kSegments][cyd::inflate::kSegmentSize];
  cyd::epub::Workspace ws;
  cyd::inflate::Window win() { return cyd::inflate::Window{{seg[0], seg[1], seg[2], seg[3]}}; }
};
Ws& W() {
  static Ws w;
  return w;
}

struct Book {
  MemFileSystem fs;
  std::unique_ptr<cyd::store::File> epub;
  cyd::epub::BookInfo info{};
  cyd::epub::IndexResult res{};
  bool created = false;
  explicit Book(const std::string& name, bool fullPath = false) {
    fs.put("/books/b.epub", readAll(fullPath ? name : "test/fixtures/epub/" + name));
    epub = fs.open("/books/b.epub", cyd::store::OpenMode::Read);
    TEST_ASSERT_NOT_NULL(epub.get());
    res = cyd::epub::ensureIndex(fs, kId, *epub, W().ws, W().win(), info, created);
  }
  cyd::epub::ChapterResult build(uint16_t ch, bool images = false, uint32_t (*clockMs)() = nullptr) {
    cyd::epub::SpineItem it;
    ASSERT_OK(cyd::epub::spineItemOf(fs, kId, ch, it));
    return cyd::epub::buildChapter(fs, kId, *epub, ch, it, W().ws, W().win(), images, clockMs);
  }
  std::string flw(uint16_t ch) {
    char path[cyd::store::kBookPathMax];
    cyd::store::chapterFlowPath(kId, cyd::epub::kFlowVersion, ch, path);
    std::string s;
    TEST_ASSERT_TRUE_MESSAGE(fs.get(path, s), path);
    return s;
  }
};

struct RealFont {
  MemFileSystem fs;
  std::vector<uint32_t> table = std::vector<uint32_t>(16384);
  cyd::font::VlwMetrics metrics;
  RealFont() {
    fs.put("/f.vlw", readAll("test/fixtures/unit/font/teste-16.vlw"));
    auto f = fs.open("/f.vlw", cyd::store::OpenMode::Read);
    ASSERT_OK(metrics.load(*f, reinterpret_cast<uint8_t*>(table.data()), table.size() * 4));
  }
};
RealFont& font() {
  static RealFont f;
  return f;
}

Params screen() {  // 240x320, padrões das configurações
  Params p{};
  p.width = 240;
  p.height = 320;
  p.marginL = p.marginR = 10;
  p.marginT = 8;
  p.marginB = 0;
  p.lineSpacingPct = 120;
  p.indentPx = 16;
  p.paragraphGapPx = 0;
  p.justify = true;
  return p;
}

std::vector<Line> allLines(cyd::flow::FlowSource& f, const cyd::font::FontMetrics& fm, const Params& p,
                           const Hyphenator& hy) {
  std::vector<Line> v;
  Offset cur = 0;
  bool fob = true;
  for (;;) {
    Line l{};
    const Status st = nextLine(f, fm, p, hy, cur, fob, l);
    if (st == Status::End) break;
    ASSERT_OK(st);
    TEST_ASSERT_TRUE_MESSAGE(l.end > cur, "nextLine precisa progredir");
    v.push_back(l);
    cur = l.end;
    fob = l.lastOfBlock;
    if (v.size() > 2000000) TEST_FAIL_MESSAGE("laço sem fim");
  }
  return v;
}

std::string lineUtf8(cyd::flow::FlowSource& f, const Line& l) {
  ASSERT_OK(f.seek(l.start));
  std::string t;
  for (;;) {
    const Item it = f.next();
    if (it.kind == ItemKind::End || it.offset >= l.end) break;
    if (it.kind == ItemKind::Char && it.cp != 0xAD) {
      char b[4];
      t.append(b, cyd::text::encodeUtf8(it.cp, b));
    }
  }
  while (!t.empty() && t.back() == ' ') t.pop_back();
  if (l.hyphenated) t += '-';
  return t;
}

// Avançar a página inteira e voltar exatamente (ADR-0005 §4) — o mesmo critério do test_integration.
size_t checkForwardBackExact(cyd::flow::FlowSource& f, const cyd::font::FontMetrics& fm, const Params& p,
                             const Hyphenator& hy, size_t maxBackChecks) {
  std::vector<Offset> starts;
  Offset cur = 0;
  for (;;) {
    Page pg{};
    const Status st = pageForward(f, fm, p, hy, cur, pg);
    if (st == Status::End) break;
    ASSERT_OK(st);
    starts.push_back(pg.start);
    cur = pg.end;
    if (pg.atEnd) break;
    if (starts.size() > 100000) TEST_FAIL_MESSAGE("laço sem fim");
  }
  TEST_ASSERT_EQUAL_UINT32(f.size(), cur);
  const size_t stride = starts.size() > maxBackChecks ? starts.size() / maxBackChecks : 1;
  for (size_t k = 1; k < starts.size(); k += stride) {
    Page back{};
    ASSERT_OK(pageBackward(f, fm, p, hy, starts[k], back));
    TEST_ASSERT_EQUAL_UINT32(starts[k], back.end);
    TEST_ASSERT_TRUE(back.start <= starts[k - 1]);
    Page fwd{};
    ASSERT_OK(pageFrom(f, fm, p, hy, back.end, back.lines[back.count - 1].lastOfBlock, kNoStop, fwd));
    TEST_ASSERT_EQUAL_UINT32(starts[k], fwd.start);
    TEST_ASSERT_EQUAL_UINT32(k + 1 < starts.size() ? starts[k + 1] : f.size(), fwd.end);
  }
  return starts.size();
}

// Avançar N e voltar N com a sessão do leitor (histórico): as mesmas páginas, na ordem inversa.
void checkSessionRoundTrip(cyd::flow::FlowSource& f, const cyd::font::FontMetrics& fm, const Params& p,
                           const Hyphenator& hy, uint16_t n) {
  cyd::reader::ReaderSession s(f, fm, p, hy);
  ASSERT_OK(s.openAt(0));
  std::vector<Offset> seen{s.page().start};
  for (uint16_t i = 0; i < n; ++i) {
    const Status st = s.next();
    if (st == Status::End) break;
    ASSERT_OK(st);
    seen.push_back(s.page().start);
  }
  for (size_t i = seen.size() - 1; i > 0; --i) {
    ASSERT_OK(s.prev());
    TEST_ASSERT_EQUAL_UINT32(seen[i - 1], s.page().start);
  }
  // Chegar pelo capítulo seguinte (voltar): a última página termina no fim e é marcada como fim.
  ASSERT_OK(s.openAtEnd());
  TEST_ASSERT_EQUAL_UINT32(f.size(), s.page().end);
  TEST_ASSERT_TRUE(s.page().atEnd);
  if (s.page().atStart) TEST_ASSERT_EQUAL(int(Status::End), int(s.prev()));
  else ASSERT_OK(s.prev());
}

struct Case {
  std::string file, category, forbidden;
};
std::string jsonField(const std::string& obj, const char* key) {
  const std::string k = std::string("\"") + key + "\": \"";
  size_t p = obj.find(k);
  if (p == std::string::npos) return std::string();
  p += k.size();
  std::string v;
  while (p < obj.size() && obj[p] != '"') {
    if (obj[p] == '\\' && p + 1 < obj.size()) ++p;
    v += obj[p++];
  }
  return v;
}
std::vector<Case> loadManifest() {
  const std::string s = readAll("test/fixtures/epub/manifest.json");
  std::vector<Case> cases;
  size_t p = 0;
  while ((p = s.find("\"arquivo\"", p)) != std::string::npos) {
    const size_t end = s.find('}', p);
    const std::string obj = s.substr(p, end - p);
    cases.push_back({jsonField(obj, "arquivo"), jsonField(obj, "categoria"), jsonField(obj, "texto_proibido")});
    p = end;
  }
  return cases;
}
}  // namespace

// ============================================ EpubFlow ======================================================

void test_items_carry_block_kind_continuation_and_style() {
  Body b;
  b.B(H1).T("Cap").B(P).T("Um ").S(1).T("dois").S(0).T(" tres").B(P, true).T("quatro").B(Q).S(2).T("cit").B(LI).T(
      "– item");
  Flow fl(b.file());
  ASSERT_OK(fl.flow->open());
  auto v = readAllItems(*fl.flow);
  std::string kinds;
  for (const Item& it : v) {
    if (it.kind == ItemKind::BlockEnd) kinds += '|';
    else if (it.kind == ItemKind::End) kinds += '$';
  }
  TEST_ASSERT_EQUAL_STRING("|||||$", kinds.c_str());  // 5 blocos, um BlockEnd cada, End
  // 1º caractere: título (H1), deslocamento logo depois do marcador.
  TEST_ASSERT_EQUAL(int(ItemKind::Char), int(v[0].kind));
  TEST_ASSERT_EQUAL(int(BlockKind::H1), int(v[0].block));
  TEST_ASSERT_EQUAL_UINT32(cyd::epub::kFlowHeaderSize + 2, v[0].offset);
  // BlockEnd no marcador do bloco seguinte.
  TEST_ASSERT_EQUAL(int(ItemKind::BlockEnd), int(v[3].kind));
  TEST_ASSERT_EQUAL_UINT32(cyd::epub::kFlowHeaderSize + 5, v[3].offset);
  bool sawBold = false, sawCont = false, sawItalicQuote = false, sawList = false;
  for (const Item& it : v) {
    if (it.kind != ItemKind::Char) continue;
    if (it.cp == U'd') sawBold = it.style.bold && !it.style.italic && it.block == BlockKind::Paragraph;
    if (it.cp == U't' && it.style.bold) TEST_FAIL_MESSAGE("estilo vazou para depois do 0x1F 0x40");
    if (it.cp == U'q') sawCont = it.continuation && it.block == BlockKind::Paragraph && !it.style.bold;
    if (it.cp == U'c' && it.block == BlockKind::Quote) sawItalicQuote = it.style.italic;
    if (it.cp == U'–') sawList = it.block == BlockKind::ListItem && !it.style.italic;
  }
  TEST_ASSERT_TRUE(sawBold);
  TEST_ASSERT_TRUE(sawCont);
  TEST_ASSERT_TRUE(sawItalicQuote);
  TEST_ASSERT_TRUE(sawList);
  TEST_ASSERT_EQUAL_UINT32(fl.flow->size(), v.back().offset);
}

void test_header_validation_and_empty_chapter() {
  Body b;
  b.B(P).T("abc");
  std::string ok = b.file();
  {
    Flow fl(ok.substr(0, ok.size() - 1));  // arquivo menor que o bodySize declarado: incompleto
    TEST_ASSERT_EQUAL(int(Status::Corrupt), int(fl.flow->open()));
    TEST_ASSERT_EQUAL(int(ItemKind::End), int(fl.flow->next().kind));
  }
  {
    std::string bad = ok;
    bad[0] = 'X';
    Flow fl(bad);
    TEST_ASSERT_EQUAL(int(Status::Corrupt), int(fl.flow->open()));
  }
  {
    std::string zeroBody = ok;  // cabeçalho provisório (bodySize = 0) com corpo: conversão interrompida
    zeroBody[8] = zeroBody[9] = zeroBody[10] = zeroBody[11] = 0;
    Flow fl(zeroBody);
    TEST_ASSERT_EQUAL(int(Status::Corrupt), int(fl.flow->open()));
  }
  {
    Flow fl(Body().file());  // capítulo vazio válido
    ASSERT_OK(fl.flow->open());
    TEST_ASSERT_TRUE(fl.flow->empty());
    TEST_ASSERT_EQUAL(int(ItemKind::End), int(fl.flow->next().kind));
    TEST_ASSERT_EQUAL_UINT32(0, fl.flow->blockStartAtOrBefore(cyd::epub::kFlowHeaderSize));
  }
  {
    std::vector<uint8_t> tiny(8);
    MemFileSystem fs;
    fs.put("/c", ok);
    auto f = fs.open("/c", cyd::store::OpenMode::Read);
    EpubFlow e(*f, tiny.data(), tiny.size());
    TEST_ASSERT_EQUAL(int(Status::NoMemory), int(e.open()));
  }
}

void test_seek_and_block_start_on_synthetic_flow_with_small_windows() {
  Body b;
  std::string longText;
  for (int i = 0; i < 300; ++i) longText += "palavra ação ";
  longText.pop_back();
  b.B(H2).T("Título").B(P).T(longText.c_str()).B(P, true).S(3).T("depois do br").S(0).T(" normal").B(HR).T("* * *");
  b.B(IMG).T("[imagem: um farol]").B(P).S(2).T("fim");
  for (size_t w : {size_t(64), size_t(257), size_t(8192)}) {
    Flow fl(b.file(), w);
    ASSERT_OK(fl.flow->open());
    auto all = readAllItems(*fl.flow);
    checkSeekReproduces(*fl.flow, all, 1, 24);
    checkBlockStarts(*fl.flow, all, 1);
    // Antes do 1º caractere: 0; seek(0) começa no corpo.
    TEST_ASSERT_EQUAL_UINT32(0, fl.flow->blockStartAtOrBefore(cyd::epub::kFlowHeaderSize + 1));
    TEST_ASSERT_EQUAL_UINT32(0, fl.flow->blockStartAtOrBefore(3));
    ASSERT_OK(fl.flow->seek(0));
    TEST_ASSERT_TRUE(sameItem(all[0], fl.flow->next()));
    // Além do fim: End.
    TEST_ASSERT_EQUAL(int(Status::End), int(fl.flow->seek(fl.flow->size() + 10)));
    TEST_ASSERT_EQUAL(int(ItemKind::End), int(fl.flow->next().kind));
  }
}

void test_io_error_is_reported_and_stops() {
  Body b;
  std::string t;
  for (int i = 0; i < 2000; ++i) t += "abc ";
  b.B(P).T(t.c_str());
  Flow fl(b.file(), 256);
  ASSERT_OK(fl.flow->open());
  fl.fs.failNextOp(MemFileSystem::Op::Read);
  Item last{};
  for (int i = 0; i < 100000; ++i) {
    last = fl.flow->next();
    if (last.kind == ItemKind::End) break;
  }
  TEST_ASSERT_EQUAL(int(ItemKind::End), int(last.kind));
  TEST_ASSERT_EQUAL(int(Status::IoError), int(fl.flow->lastError()));
  // seek limpa o erro e volta a ler (o cartão "voltou").
  ASSERT_OK(fl.flow->seek(cyd::epub::kFlowHeaderSize));
  TEST_ASSERT_EQUAL(int(ItemKind::Char), int(fl.flow->next().kind));
}

// ============================================ cache no cartão ===============================================

void test_cache_paths() {
  char p[cyd::store::kBookPathMax];
  cyd::store::bookIndexPath(kId, p);
  TEST_ASSERT_EQUAL_STRING("/.cyd/books/0123456789abcdef/book.idx", p);
  cyd::store::chapterFlowPath(kId, 1, 7, p);
  TEST_ASSERT_EQUAL_STRING("/.cyd/books/0123456789abcdef/flow/1/ch0007.flw", p);
  cyd::store::chapterFlowPath(kId, 1, 1023, p);
  TEST_ASSERT_EQUAL_STRING("/.cyd/books/0123456789abcdef/flow/1/ch1023.flw", p);
  cyd::store::bookThumbPath(kId, p);
  TEST_ASSERT_EQUAL_STRING("/.cyd/books/0123456789abcdef/thumb.565", p);
  cyd::store::chapterImagesPath(kId, 1, 7, p);
  TEST_ASSERT_EQUAL_STRING("/.cyd/books/0123456789abcdef/flow/1/ch0007.img", p);
  cyd::store::bookImagePath(kId, 0x00AB12CDu, p);
  TEST_ASSERT_EQUAL_STRING("/.cyd/books/0123456789abcdef/img/00ab12cd.bin", p);
}

void test_index_and_chapter_cache_use_tmp_and_rename() {
  Book bk("v01_epub2_ncx.epub");
  ASSERT_OK(bk.res.status);
  TEST_ASSERT_TRUE(bk.created);
  char idx[cyd::store::kBookPathMax];
  cyd::store::bookIndexPath(kId, idx);
  TEST_ASSERT_TRUE(bk.fs.exists(idx));
  TEST_ASSERT_FALSE(bk.fs.exists((std::string(idx) + ".tmp").c_str()));
  // 2ª abertura: lê o índice, não reindexa.
  cyd::epub::BookInfo again{};
  bool created = true;
  ASSERT_OK(cyd::epub::ensureIndex(bk.fs, kId, *bk.epub, W().ws, W().win(), again, created).status);
  TEST_ASSERT_FALSE(created);
  TEST_ASSERT_EQUAL_STRING(bk.info.title, again.title);

  cyd::epub::SpineItem it;
  ASSERT_OK(cyd::epub::spineItemOf(bk.fs, kId, 0, it));
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 0, it));
  // Falha de escrita no meio: nada definitivo, nenhum .tmp sobrando.
  bk.fs.failNextOp(MemFileSystem::Op::Write, 1);
  auto r = bk.build(0);
  TEST_ASSERT_NOT_EQUAL(int(Status::Ok), int(r.status));
  char flw[cyd::store::kBookPathMax];
  cyd::store::chapterFlowPath(kId, cyd::epub::kFlowVersion, 0, flw);
  TEST_ASSERT_FALSE(bk.fs.exists(flw));
  TEST_ASSERT_FALSE(bk.fs.exists((std::string(flw) + ".tmp").c_str()));
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 0, it));
  // Sucesso: pronto e válido.
  r = bk.build(0);
  ASSERT_OK(r.status);
  TEST_ASSERT_TRUE(cyd::epub::chapterReady(bk.fs, kId, 0, it));
  TEST_ASSERT_FALSE(bk.fs.exists((std::string(flw) + ".tmp").c_str()));
  // Reconverter por cima (versão antiga presente) também funciona.
  ASSERT_OK(bk.build(0).status);
  // Arquivo truncado (cartão arrancado sem o protocolo): não está pronto.
  std::string s = bk.flw(0);
  bk.fs.put(flw, s.substr(0, s.size() - 3));
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 0, it));
  // Tamanhos do spine para o percentual.
  uint32_t sizes[8] = {};
  ASSERT_OK(cyd::epub::spineSizes(bk.fs, kId, sizes, bk.info.spineCount));
  uint32_t total = 0;
  for (uint16_t i = 0; i < bk.info.spineCount; ++i) total += sizes[i];
  TEST_ASSERT_EQUAL_UINT32(bk.info.totalUncompressed, total);
}

void test_failed_index_leaves_nothing_and_drm_is_reported() {
  Book drm("r11_drm_adobe_adept.epub");
  TEST_ASSERT_EQUAL(int(cyd::epub::Problem::Drm), int(drm.res.problem));
  char idx[cyd::store::kBookPathMax];
  cyd::store::bookIndexPath(kId, idx);
  TEST_ASSERT_FALSE(drm.fs.exists(idx));
  TEST_ASSERT_FALSE(drm.fs.exists((std::string(idx) + ".tmp").c_str()));
  Book bad("r09_nao_e_zip.epub");
  TEST_ASSERT_NOT_EQUAL(int(Status::Ok), int(bad.res.status));
  TEST_ASSERT_FALSE(bad.fs.exists(idx));
}

void test_unavailable_chapters_report_issue() {
  Book bomb("d12_zip_bomb_30mb.epub");
  ASSERT_OK(bomb.res.status);
  bool tooLarge = false;
  for (uint16_t i = 0; i < bomb.info.spineCount; ++i) {
    auto r = bomb.build(i);
    if (r.status != Status::Ok) tooLarge = tooLarge || r.issue == cyd::epub::ChapterIssue::TooLarge;
  }
  TEST_ASSERT_TRUE(tooLarge);
  Book lzma("d13_metodo_compressao_desconhecido.epub");
  bool unsupported = false;
  for (uint16_t i = 0; i < lzma.info.spineCount; ++i) {
    auto r = lzma.build(i);
    if (r.status != Status::Ok) unsupported = unsupported || r.issue == cyd::epub::ChapterIssue::UnsupportedMethod;
  }
  TEST_ASSERT_TRUE(unsupported);
  Book missing("d02_manifest_arquivo_ausente.epub");
  bool sawMissing = false;
  for (uint16_t i = 0; i < missing.info.spineCount; ++i) {
    auto r = missing.build(i);
    if (r.status != Status::Ok) sawMissing = sawMissing || r.issue == cyd::epub::ChapterIssue::Missing;
  }
  TEST_ASSERT_TRUE(sawMissing);
}

// Gancho do HookedFile: devolver false cancela a conversão (tarefa em segundo plano parada).
void test_hooked_file_cancels_conversion() {
  Book bk("v06_epub3_sumario_aninhado_12cap.epub");
  ASSERT_OK(bk.res.status);
  struct Ctx {
    int calls = 0;
    int stopAt = 3;
  } ctx;
  cyd::epub::HookedFile hf(
      *bk.epub, [](void* c, uint32_t, bool) { return ++static_cast<Ctx*>(c)->calls < static_cast<Ctx*>(c)->stopAt; },
      &ctx);
  cyd::epub::SpineItem it;
  ASSERT_OK(cyd::epub::spineItemOf(bk.fs, kId, 1, it));
  auto r = cyd::epub::buildChapter(bk.fs, kId, hf, 1, it, W().ws, W().win());
  TEST_ASSERT_NOT_EQUAL(int(Status::Ok), int(r.status));
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 1, it));
  ctx.stopAt = 1 << 30;
  ASSERT_OK(cyd::epub::buildChapter(bk.fs, kId, hf, 1, it, W().ws, W().win()).status);
  TEST_ASSERT_TRUE(cyd::epub::chapterReady(bk.fs, kId, 1, it));
}

void test_jpeg_probe() {
  // Capa JPEG real do corpus (48x72, baseline).
  Book bk("v05_epub2_capa_jpeg.epub");
  ASSERT_OK(bk.res.status);
  TEST_ASSERT_EQUAL(int(cyd::epub::CoverType::Jpeg), int(bk.info.coverType));
  struct Collect : cyd::inflate::Sink {
    std::string s;
    bool write(const uint8_t* d, size_t n) override {
      s.append(reinterpret_cast<const char*>(d), n);
      return true;
    }
  } col;
  cyd::epub::JpegProbe probe(&col);
  ASSERT_OK(cyd::epub::extractCover(*bk.epub, bk.info, W().ws, W().win(), probe));
  TEST_ASSERT_TRUE(probe.usable());
  TEST_ASSERT_EQUAL_UINT16(48, probe.width());
  TEST_ASSERT_EQUAL_UINT16(72, probe.height());
  TEST_ASSERT_EQUAL_UINT32(bk.info.cover.uncompressedSize, col.s.size());
  // Dimensão absurda (d19, SOF0 65000x65000): recusada antes de decodificar.
  {
    const uint8_t huge[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 0x4A, 0x46, 0xFF, 0xC0, 0x00, 0x11,
                            0x08, 0xFD, 0xE8, 0xFD, 0xE8, 0x03, 0x01, 0x22, 0x00};
    cyd::epub::JpegProbe p(nullptr);
    TEST_ASSERT_FALSE(p.write(huge, sizeof huge));
    TEST_ASSERT_TRUE(p.done());
    TEST_ASSERT_FALSE(p.usable());
  }
  // Progressivo (SOF2): o decodificador da LovyanGFX não suporta.
  {
    const uint8_t prog[] = {0xFF, 0xD8, 0xFF, 0xC2, 0x00, 0x11, 0x08, 0x00, 0x10, 0x00, 0x20, 0x03};
    cyd::epub::JpegProbe p(nullptr);
    TEST_ASSERT_FALSE(p.write(prog, sizeof prog));
    TEST_ASSERT_FALSE(p.baseline());
  }
  // Não é JPEG (PNG).
  {
    const uint8_t png[] = {0x89, 'P', 'N', 'G'};
    cyd::epub::JpegProbe p(nullptr);
    TEST_ASSERT_FALSE(p.write(png, sizeof png));
  }
  // Byte a byte (pedaços de qualquer tamanho).
  {
    cyd::epub::JpegProbe p(nullptr);
    for (char c : col.s) {
      const uint8_t b = static_cast<uint8_t>(c);
      if (!p.write(&b, 1)) break;
      if (p.done()) break;
    }
    TEST_ASSERT_TRUE(p.usable());
  }
}

// ============================================ layout + fluxo de EPUB ========================================

// Corpus inteiro: todo capítulo convertido pagina para a frente e para trás exatamente (RF-07), nenhuma
// linha passa da área do seu bloco (RF-06), o texto proibido nunca aparece e o seek reproduz o fluxo.
void test_corpus_layout_roundtrip() {
  const RealFont& rf = font();
  const Params p = screen();
  cyd::hyphen::LiangHyphenator pt(cyd::hyphen::patternsForLanguage("pt"));
  auto cases = loadManifest();
  TEST_ASSERT_EQUAL(61, cases.size());
  size_t chapters = 0, pages = 0;
  for (const Case& c : cases) {
    if (c.category == "REJEITAR") continue;
    Book bk(c.file);
    TEST_ASSERT_EQUAL_MESSAGE(0, int(bk.res.status), c.file.c_str());
    for (uint16_t ch = 0; ch < bk.info.spineCount; ++ch) {
      if (bk.build(ch).status != Status::Ok) continue;
      Flow fl(bk.flw(ch));
      ASSERT_OK(fl.flow->open());
      if (fl.flow->empty()) continue;
      ++chapters;
      const bool big = fl.flow->size() > 200000;
      auto items = readAllItems(*fl.flow);
      checkSeekReproduces(*fl.flow, items, big ? 997 : 3, 40);
      checkBlockStarts(*fl.flow, items, big ? 101 : 1);
      auto lines = allLines(*fl.flow, rf.metrics, p, pt);
      TEST_ASSERT_TRUE_MESSAGE(!lines.empty(), c.file.c_str());
      TEST_ASSERT_EQUAL_UINT32(fl.flow->size(), lines.back().end);
      for (size_t i = 0; i < lines.size(); i += big ? 37 : 1) {
        const Line& l = lines[i];
        const LineBox b = lineBox(p, l.block, l.firstOfBlock, l.continuation);
        if (l.width > b.avail) {
          // Só um glifo mais largo que a área inteira pode passar (RF-06, garantia de progresso).
          TEST_ASSERT_TRUE_MESSAGE(cpCount(lineUtf8(*fl.flow, l).c_str()) <= 2, c.file.c_str());
        }
        if (!c.forbidden.empty())
          TEST_ASSERT_TRUE_MESSAGE(lineUtf8(*fl.flow, l).find(c.forbidden) == std::string::npos, c.file.c_str());
      }
      pages += checkForwardBackExact(*fl.flow, rf.metrics, p, pt, big ? 40 : 100000);
      checkSessionRoundTrip(*fl.flow, rf.metrics, p, pt, big ? 30 : 400);
    }
  }
  std::printf("corpus: %u capitulos, %u paginas\n", unsigned(chapters), unsigned(pages));
  TEST_ASSERT_TRUE(chapters >= 80);
}

// Estilo por tipo de bloco: título centralizado e em negrito sintético, citação com recuo dos dois lados,
// item de lista com recuo, continuação sem recuo de 1ª linha, régua e imagem centralizadas, espaço antes
// do título.
void test_block_styles_in_layout_and_page_text() {
  Body b;
  b.B(H1).T("Titulo").B(P).T("aaaa bbbb cccc dddd").B(P, true).T("eeee ffff").B(Q).T("gggg hhhh iiii jjjj kkkk");
  b.B(LI).T("– llll").B(HR).T("* * *").B(IMG).T("[imagem: x]").B(P).S(1).T("negr").S(2).T(" ital");
  Flow fl(b.file());
  ASSERT_OK(fl.flow->open());
  cyd::font::FixedMetrics mono(10, 20, 15);
  Params p{};
  p.width = 220;  // área útil 200 px = 20 colunas
  p.height = 600;
  p.marginL = p.marginR = 10;
  p.marginT = 0;
  p.lineSpacingPct = 100;
  p.indentPx = 30;
  p.justify = false;
  Page pg{};
  ASSERT_OK(pageForward(*fl.flow, mono, p, gNoHyph, 0, pg));
  std::vector<std::string> t;
  for (uint8_t i = 0; i < pg.count; ++i) t.push_back(lineUtf8(*fl.flow, pg.lines[i]));
  // Linhas: título; parágrafo (recuo 30 => 17 colunas na 1ª); continuação; citação (área 168 px);
  // lista; régua; imagem; parágrafo com estilos.
  TEST_ASSERT_EQUAL_STRING("Titulo", t[0].c_str());
  TEST_ASSERT_EQUAL(int(BlockKind::H1), int(pg.lines[0].block));
  TEST_ASSERT_EQUAL_UINT16(6 * 11, pg.lines[0].width);  // negrito sintético: +1 px por glifo
  TEST_ASSERT_EQUAL_STRING("aaaa bbbb cccc", t[1].c_str());
  TEST_ASSERT_EQUAL_STRING("dddd", t[2].c_str());
  TEST_ASSERT_EQUAL_STRING("eeee ffff", t[3].c_str());
  TEST_ASSERT_TRUE(pg.lines[3].firstOfBlock);
  TEST_ASSERT_TRUE(pg.lines[3].continuation);
  TEST_ASSERT_EQUAL_STRING("gggg hhhh", t[4].c_str());  // 168 px - recuo 30 = 138 px: 13 colunas
  size_t li = 0;
  for (size_t i = 0; i < t.size(); ++i)
    if (pg.lines[i].block == BlockKind::ListItem) li = i;
  TEST_ASSERT_EQUAL_STRING("– llll", t[li].c_str());
  TEST_ASSERT_EQUAL_STRING("* * *", t[li + 1].c_str());
  TEST_ASSERT_EQUAL_STRING("[imagem: x]", t[li + 2].c_str());
  TEST_ASSERT_EQUAL_STRING("negr ital", t[li + 3].c_str());

  // Espaçamento vertical: 1ª linha do parágrafo depois do título ganha meia linha; a continuação nenhuma; a
  // régua meia linha.
  TEST_ASSERT_EQUAL_UINT16(pg.lines[0].y + 20 + 10, pg.lines[1].y);
  TEST_ASSERT_EQUAL_UINT16(pg.lines[2].y + 20, pg.lines[3].y);
  TEST_ASSERT_EQUAL_UINT16(pg.lines[3].y + 20 + 5, pg.lines[4].y);  // entra na citação: 1/4 de linha
  TEST_ASSERT_EQUAL_UINT16(pg.lines[li].y + 20 + 10, pg.lines[li + 1].y);

  // Posição horizontal dos glifos (cache da página).
  static PageText pt;
  ASSERT_OK(buildPageText(*fl.flow, mono, p, pg, pt));
  const auto firstX = [&](size_t line) { return pt.x[pt.lines[line].first]; };
  const auto firstStyle = [&](size_t line) { return pt.style[pt.lines[line].first]; };
  TEST_ASSERT_EQUAL_UINT8(10 + (200 - 66) / 2, firstX(0));  // título centralizado
  TEST_ASSERT_EQUAL_UINT8(kGlyphBold, firstStyle(0));
  TEST_ASSERT_EQUAL_UINT8(10 + 30, firstX(1));  // recuo de 1ª linha
  TEST_ASSERT_EQUAL_UINT8(10, firstX(2));
  TEST_ASSERT_EQUAL_UINT8(10, firstX(3));       // continuação: sem recuo
  TEST_ASSERT_EQUAL_UINT8(10 + 16 + 30, firstX(4));  // citação: recuo do bloco + 1ª linha
  TEST_ASSERT_EQUAL_UINT8(10 + 12, firstX(li));      // lista
  TEST_ASSERT_EQUAL_UINT8(10 + (200 - 50) / 2, firstX(li + 1));  // régua centralizada
  const uint16_t last = pt.lines[li + 3].first;
  TEST_ASSERT_EQUAL_UINT8(kGlyphBold, pt.style[last]);
  TEST_ASSERT_EQUAL_UINT8(10 + 30 + 4 * 11 + 10, pt.x[last + 4]);  // recuo + "negr" em negrito (11 px) + espaço
  TEST_ASSERT_EQUAL_UINT8(kGlyphItalic, pt.style[last + 4]);
  TEST_ASSERT_EQUAL_UINT8(0, firstStyle(1));

  // Voltar a partir do fim reproduz a mesma janela (mesma conta de espaçamento na ida e na volta).
  Page back{};
  ASSERT_OK(pageBackward(*fl.flow, mono, p, gNoHyph, pg.lines[li + 2].start, back));
  TEST_ASSERT_EQUAL_UINT32(pg.lines[li + 2].start, back.end);
  TEST_ASSERT_EQUAL_UINT32(pg.start, back.start);
  for (uint8_t i = 0; i < back.count; ++i) TEST_ASSERT_EQUAL_UINT16(pg.lines[i].y, back.lines[i].y);
}

// Hifenização de Liang no layout (ADR-0007): com coluna estreita, palavras portuguesas se partem nos pontos
// do hyph-pt (2 letras antes, 3 depois), o '-' entra na largura, nenhuma linha estoura e o texto se recompõe.
void test_liang_hyphenation_in_layout() {
  const char* text =
      "A extraordinária responsabilidade da administração municipal exigia procedimentos "
      "excepcionalmente cuidadosos, desburocratização imediata e transparência inquestionável.";
  Body b;
  b.B(P).T(text);
  Flow fl(b.file());
  ASSERT_OK(fl.flow->open());
  const RealFont& rf = font();
  Params p = screen();
  p.width = 140;
  p.indentPx = 0;
  cyd::hyphen::LiangHyphenator pt(cyd::hyphen::patternsForLanguage("pt-BR"));
  auto withHy = allLines(*fl.flow, rf.metrics, p, pt);
  auto without = allLines(*fl.flow, rf.metrics, p, gNoHyph);
  size_t hyphenated = 0;
  std::string joined;
  for (const Line& l : withHy) {
    const LineBox box = lineBox(p, l.block, l.firstOfBlock, l.continuation);
    TEST_ASSERT_TRUE_MESSAGE(l.width <= box.avail, "linha hifenizada estoura a largura");
    std::string s = lineUtf8(*fl.flow, l);
    if (l.hyphenated) {
      ++hyphenated;
      TEST_ASSERT_EQUAL_CHAR('-', s.back());
      s.pop_back();
      // Mínimos do português: >= 2 letras antes da quebra e >= 3 depois.
      const size_t sp = s.rfind(' ');
      const std::string left = sp == std::string::npos ? s : s.substr(sp + 1);
      TEST_ASSERT_TRUE(cpCount(left.c_str()) >= 2);
      joined += s;
    } else {
      joined += s + " ";
    }
  }
  if (!joined.empty()) joined.pop_back();
  TEST_ASSERT_TRUE_MESSAGE(hyphenated >= 3, "esperava palavras hifenizadas");
  TEST_ASSERT_EQUAL_STRING(text, joined.c_str());
  TEST_ASSERT_TRUE(withHy.size() <= without.size());
  // Ida e volta exatas também com hifenização.
  checkForwardBackExact(*fl.flow, rf.metrics, p, pt, 1000);
}

// Desempenho da virada (proxy no PC): paginar um capítulo inteiro + montar o cache de cada página, com a
// janela de 8 KB do firmware, não relê o arquivo à toa (meta: virada no EPUB equivalente à do TXT).
void test_turn_reads_bounded() {
  Book bk("d08_paragrafo_gigante_3mb.epub");
  ASSERT_OK(bk.res.status);
  uint16_t ch = 0;
  std::string flw;
  for (uint16_t i = 0; i < bk.info.spineCount; ++i) {
    if (bk.build(i).status != Status::Ok) continue;
    std::string s = bk.flw(i);
    if (s.size() > flw.size()) {
      flw = s;
      ch = i;
    }
  }
  (void)ch;
  TEST_ASSERT_TRUE(flw.size() > 1000000);
  Flow fl(flw, 8192);
  ASSERT_OK(fl.flow->open());
  const RealFont& rf = font();
  const Params p = screen();
  cyd::hyphen::LiangHyphenator pt(cyd::hyphen::patternsForLanguage("pt"));
  cyd::reader::ReaderSession s(*fl.flow, rf.metrics, p, pt);
  ASSERT_OK(s.openAt(0));
  static PageText ptxt;
  const uint32_t before = fl.flow->bytesRead();
  uint32_t turns = 0;
  for (; turns < 400; ++turns) {
    ASSERT_OK(buildPageText(*fl.flow, rf.metrics, p, s.page(), ptxt));
    if (s.next() != Status::Ok) break;
  }
  const uint32_t covered = s.page().end - cyd::epub::kFlowHeaderSize;
  const uint32_t read = fl.flow->bytesRead() - before;
  std::printf("400 viradas: %u bytes de texto, %u lidos (%u recargas)\n", unsigned(covered), unsigned(read),
              unsigned(fl.flow->loads()));
  TEST_ASSERT_TRUE_MESSAGE(read <= 2 * covered + 16384, "janela relendo o arquivo demais");
}

// ---- sumário: âncoras (#fragmento) e entrada corrente ------------------------------------------------------
std::vector<cyd::epub::TocEntry> tocOf(Book& bk) {
  char path[cyd::store::kBookPathMax];
  cyd::store::bookIndexPath(kId, path);
  auto f = bk.fs.open(path, cyd::store::OpenMode::Read);
  cyd::epub::BookIndex bi;
  cyd::epub::BookInfo info;
  ASSERT_OK(bi.open(*f, info));
  std::vector<cyd::epub::TocEntry> v;
  ASSERT_OK(bi.forEachToc(
      [](const cyd::epub::TocEntry& e, void* p) {
        static_cast<std::vector<cyd::epub::TocEntry>*>(p)->push_back(e);
        return true;
      },
      &v));
  return v;
}

int32_t locate(Book& bk, uint16_t ch, uint32_t pos) {
  std::vector<cyd::epub::Anchor> a(cyd::epub::kMaxAnchors);
  uint16_t n = 0;
  ASSERT_OK(cyd::epub::loadAnchors(bk.fs, kId, ch, a.data(), uint16_t(a.size()), n));
  char path[cyd::store::kBookPathMax];
  cyd::store::bookIndexPath(kId, path);
  auto f = bk.fs.open(path, cyd::store::OpenMode::Read);
  cyd::epub::BookIndex bi;
  cyd::epub::BookInfo info;
  ASSERT_OK(bi.open(*f, info));
  return cyd::epub::locateToc(bi, ch, pos, a.data(), n);
}

// Salto pelo sumário: a página aberta na âncora e as primeiras linhas dela.
struct Jump {
  Offset start = 0;
  std::vector<std::string> lines;
};
Jump jumpTo(Book& bk, const cyd::epub::TocEntry& e, const Hyphenator& hy, bool exact = true) {
  uint32_t off = 0;
  ASSERT_OK(cyd::epub::anchorOffset(bk.fs, kId, e.spineIndex, e.fragment, off));
  Flow fl(bk.flw(e.spineIndex));
  ASSERT_OK(fl.flow->open());
  const Params p = screen();
  cyd::reader::ReaderSession s(*fl.flow, font().metrics, p, hy);
  ASSERT_OK(s.openAt(off));
  Jump j;
  j.start = s.page().start;
  if (exact) TEST_ASSERT_EQUAL_UINT32_MESSAGE(off, j.start, e.title);  // a página COMEÇA na âncora
  else TEST_ASSERT_TRUE_MESSAGE(j.start <= off, e.title);               // ... ou na linha dela
  for (uint16_t i = 0; i < s.page().count && i < 3; ++i) j.lines.push_back(lineUtf8(*fl.flow, s.page().lines[i]));
  return j;
}

void test_toc_anchor_starts_page_at_chapter_title() {
  Book bk("v24_ancoras_em_titulos.epub");
  ASSERT_OK(bk.res.status);
  TEST_ASSERT_EQUAL(3, bk.info.spineCount);
  for (uint16_t ch = 0; ch < bk.info.spineCount; ++ch) ASSERT_OK(bk.build(ch).status);
  auto toc = tocOf(bk);
  TEST_ASSERT_EQUAL(8, toc.size());
  struct Want {
    const char* first;
    const char* second;
  } want[] = {{"I", "Do título."},    {"II", "Do livro."},  {"III", "A denúncia."}, {"Capítulo IV", nullptr},
              {"Capítulo V", nullptr}, {"Capítulo VI", nullptr}};
  for (size_t k = 0; k < 6; ++k) {
    const Jump j = jumpTo(bk, toc[k], gNoHyph);
    TEST_ASSERT_TRUE(j.lines.size() >= 2);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want[k].first, j.lines[0].c_str(), toc[k].title);
    if (want[k].second) TEST_ASSERT_EQUAL_STRING_MESSAGE(want[k].second, j.lines[1].c_str(), toc[k].title);
    // Na página aberta pelo salto, a entrada corrente do sumário é a do salto.
    TEST_ASSERT_EQUAL_INT32_MESSAGE(int32_t(k), locate(bk, toc[k].spineIndex, j.start), toc[k].title);
  }
  const Jump mid = jumpTo(bk, toc[6], gNoHyph, false);  // âncora no meio do parágrafo: a página começa na linha dela
  TEST_ASSERT_TRUE(mid.lines[0].find("deste") != std::string::npos);
  uint32_t off = 0;
  TEST_ASSERT_EQUAL(int(Status::NotFound), int(cyd::epub::anchorOffset(bk.fs, kId, 2, toc[7].fragment, off)));
  // Entrada corrente: na capa, nenhuma; no início do arquivo 2 (continuação do capítulo II), "Do livro.".
  TEST_ASSERT_EQUAL_INT32(-1, locate(bk, 0, 0));
  TEST_ASSERT_EQUAL_INT32(1, locate(bk, 2, 0));
  TEST_ASSERT_EQUAL_INT32(-1, locate(bk, 1, 0));  // antes do 1º caractere (a 1ª página começa nele)
  // Sem o .anc (cache de antes desta versão), o capítulo não está pronto: reconverte.
  cyd::epub::SpineItem it;
  ASSERT_OK(cyd::epub::spineItemOf(bk.fs, kId, 1, it));
  TEST_ASSERT_TRUE(cyd::epub::chapterReady(bk.fs, kId, 1, it));
  char anc[cyd::store::kBookPathMax];
  cyd::store::chapterAnchorPath(kId, cyd::epub::kFlowVersion, 1, anc);
  TEST_ASSERT_TRUE(bk.fs.remove(anc));
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 1, it));
}

void test_image_only_chapter_is_flagged() {
  Book bk("v24_ancoras_em_titulos.epub");
  ASSERT_OK(bk.res.status);
  auto r0 = bk.build(0);  // capa: <div><img alt="Capa"/></div>
  ASSERT_OK(r0.status);
  TEST_ASSERT_TRUE(r0.flags & cyd::epub::kFlagImageOnly);
  auto r1 = bk.build(1);
  ASSERT_OK(r1.status);
  TEST_ASSERT_FALSE(r1.flags & cyd::epub::kFlagImageOnly);
  // v22: imagem no meio do texto não é "só imagem".
  Book f("v22_formatacao_rf14.epub");
  for (uint16_t ch = 0; ch < f.info.spineCount; ++ch) {
    auto r = f.build(ch);
    ASSERT_OK(r.status);
    TEST_ASSERT_FALSE(r.flags & cyd::epub::kFlagImageOnly);
  }
}

// ---- ilustrações no texto (issue #45) ------------------------------------------------------------------
// Regra de tamanho: largura do texto, nunca mais que 2x o natural, proporção mantida; mais alta que a página:
// reduz até caber.
void test_fit_image_rule() {
  ImageFit f = fitImage(400, 200, 220, 300);  // larga: ocupa a largura do texto
  TEST_ASSERT_EQUAL_UINT16(220, f.w);
  TEST_ASSERT_EQUAL_UINT16(110, f.h);
  f = fitImage(50, 30, 220, 300);  // pequena: no máximo 2x
  TEST_ASSERT_EQUAL_UINT16(100, f.w);
  TEST_ASSERT_EQUAL_UINT16(60, f.h);
  f = fitImage(100, 1000, 220, 300);  // alta: cabe na altura, proporção mantida
  TEST_ASSERT_EQUAL_UINT16(300, f.h);
  TEST_ASSERT_EQUAL_UINT16(30, f.w);
  f = fitImage(4000, 1, 220, 300);  // fina demais: nunca 0 px
  TEST_ASSERT_EQUAL_UINT16(220, f.w);
  TEST_ASSERT_EQUAL_UINT16(1, f.h);
  f = fitImage(0, 10, 220, 300);
  TEST_ASSERT_EQUAL_UINT16(0, f.w);
  f = fitImage(10, 10, 220, 0);  // a legenda não deixa espaço
  TEST_ASSERT_EQUAL_UINT16(0, f.h);
}

namespace {
struct FakeSizer : ImageSizer {
  struct Unit {
    Offset start;
    ImageBox box;
  };
  std::vector<Unit> units;
  bool boxAt(Offset start, ImageBox& out) const override {
    for (const Unit& u : units)
      if (u.start == start) {
        out = u.box;
        return true;
      }
    return false;
  }
  Offset ownerOf(Offset b) const override {
    for (const Unit& u : units)
      if (b > u.start && b < u.box.capEnd) return u.start;
    return b;
  }
};
struct CountSink : GlyphSink {
  int n = 0;
  void glyph(uint16_t, int16_t, int16_t, uint8_t) override { ++n; }
};
}  // namespace

// O bloco de imagem vira UMA linha da altura da imagem (+ legenda absorvida); imagem que não cabe no que sobra
// vai inteira para a página seguinte; ida, volta, histórico e abrir numa posição concordam.
void test_image_units_paginate() {
  Body b;
  b.B(P).T("aaaa").B(P).T("bbbb").B(P).T("cccc");
  b.B(IMG);
  const Offset img1 = b.at();
  b.T("[imagem: um]").B(P);
  const Offset cap = b.at();
  b.T("legenda");
  const Offset capEnd = b.at();
  b.B(P);
  const Offset d = b.at();
  b.T("dddd").B(P).T("eeee").B(P).T("ffff").B(P).T("gggg").B(P).T("hhhh").B(IMG);
  const Offset img2 = b.at();
  b.T("[imagem]").B(P).T("iiii").B(IMG);
  const Offset img3 = b.at();
  b.T("[imagem: alta]").B(P).T("jjjj").B(IMG).T("[imagem: x]");
  Flow fl(b.file());
  ASSERT_OK(fl.flow->open());
  cyd::font::FixedMetrics mono(10, 20, 15);
  Params p{};
  p.width = 220;
  p.height = 200;
  p.marginL = p.marginR = 10;
  p.lineSpacingPct = 100;
  p.justify = false;

  // Sem unidades (ilustrações desligadas ou nenhuma imagem desenhável): a paginação é a de sempre.
  FakeSizer none;
  std::vector<Offset> plain, withNone;
  for (const ImageSizer* s : {static_cast<const ImageSizer*>(nullptr), static_cast<const ImageSizer*>(&none)}) {
    p.images = s;
    Offset cur = 0;
    for (Page pg{}; pageForward(*fl.flow, mono, p, gNoHyph, cur, pg) == Status::Ok && !pg.atEnd; cur = pg.end)
      (s ? withNone : plain).push_back(pg.end);
  }
  TEST_ASSERT_TRUE(plain == withNone);

  FakeSizer sz;
  sz.units = {{img1, {120, 100, capEnd}}, {img2, {200, 150, 0}}, {img3, {50, 200, 0}}};
  p.images = &sz;
  Page pg{};
  ASSERT_OK(pageForward(*fl.flow, mono, p, gNoHyph, 0, pg));
  TEST_ASSERT_EQUAL_UINT8(5, pg.count);  // aaaa bbbb cccc [imagem+legenda] dddd
  const Line& u = pg.lines[3];
  TEST_ASSERT_EQUAL(int(BlockKind::Image), int(u.block));
  TEST_ASSERT_EQUAL_UINT32(img1, u.start);
  TEST_ASSERT_EQUAL_UINT32(d, u.end);  // a legenda é parte da unidade
  TEST_ASSERT_EQUAL_UINT16(100, u.height);
  TEST_ASSERT_EQUAL_UINT16(120, u.width);
  TEST_ASSERT_TRUE(u.firstOfBlock && u.lastOfBlock);
  TEST_ASSERT_EQUAL_UINT16(60 + 10, u.y);             // meia linha antes da imagem
  TEST_ASSERT_EQUAL_UINT16(70 + 100 + 10, pg.lines[4].y);  // e meia linha depois
  // Glifos: só o texto; a imagem e a legenda absorvida não viram letras.
  static PageText pt;
  ASSERT_OK(buildPageText(*fl.flow, mono, p, pg, pt));
  TEST_ASSERT_EQUAL_UINT16(0, pt.lines[3].count);
  CountSink cached, direct;
  ASSERT_OK(drawBand(pg, &pt, *fl.flow, mono, p, 0, 200, cached));
  ASSERT_OK(drawBand(pg, nullptr, *fl.flow, mono, p, 0, 200, direct));
  TEST_ASSERT_EQUAL(16, cached.n);
  TEST_ASSERT_EQUAL(16, direct.n);

  // Página 2: eeee..hhhh; a imagem 2 (150 px) não cabe no que sobra e vai inteira para a página 3.
  Page p2{};
  ASSERT_OK(pageForward(*fl.flow, mono, p, gNoHyph, pg.end, p2));
  TEST_ASSERT_EQUAL_UINT8(4, p2.count);
  TEST_ASSERT_EQUAL_UINT32(img2, p2.end);
  Page p3{};
  ASSERT_OK(pageForward(*fl.flow, mono, p, gNoHyph, p2.end, p3));
  TEST_ASSERT_EQUAL_UINT32(img2, p3.lines[0].start);
  TEST_ASSERT_EQUAL_UINT16(0, p3.lines[0].y);
  TEST_ASSERT_EQUAL_UINT32(img3, p3.end);
  Page p4{};  // da altura da página: sozinha
  ASSERT_OK(pageForward(*fl.flow, mono, p, gNoHyph, p3.end, p4));
  TEST_ASSERT_EQUAL_UINT8(1, p4.count);
  TEST_ASSERT_EQUAL_UINT16(200, p4.lines[0].height);
  Page p5{};  // sem unidade (o sizer não a conhece): o texto "[imagem: x]" de hoje
  ASSERT_OK(pageForward(*fl.flow, mono, p, gNoHyph, p4.end, p5));
  TEST_ASSERT_EQUAL_UINT8(2, p5.count);
  TEST_ASSERT_EQUAL_UINT16(0, p5.lines[1].height);
  TEST_ASSERT_EQUAL_STRING("[imagem: x]", lineUtf8(*fl.flow, p5.lines[1]).c_str());

  // Voltar a partir de cada página, histórico do leitor e abrir numa posição dentro da unidade.
  checkForwardBackExact(*fl.flow, mono, p, gNoHyph, 100);
  checkSessionRoundTrip(*fl.flow, mono, p, gNoHyph, 20);
  Offset ls = 0;
  ASSERT_OK(lineStartContaining(*fl.flow, mono, p, gNoHyph, cap + 3, ls));  // posição salva na legenda
  TEST_ASSERT_EQUAL_UINT32(img1, ls);
  ASSERT_OK(lineStartContaining(*fl.flow, mono, p, gNoHyph, img1 + 4, ls));
  TEST_ASSERT_EQUAL_UINT32(img1, ls);
  Page back{};
  ASSERT_OK(pageBackward(*fl.flow, mono, p, gNoHyph, d, back));  // termina logo depois da unidade
  TEST_ASSERT_EQUAL_UINT32(pg.start, back.start);
  TEST_ASSERT_EQUAL_UINT32(img1, back.lines[back.count - 1].start);
}

// Legenda (issue #45): a <figcaption> absorvida vence o alt; sem ela (ou vazia), o alt; "[imagem]" sem nada.
void test_image_caption_text() {
  Body b;
  b.B(P).T("antes").B(IMG);
  const Offset a = b.at();
  b.T("[imagem: O farol]").B(P).T("Legenda  ").S(2).T("um").B(P, true).T("dois");
  const Offset aEnd = b.at();
  b.B(IMG);
  const Offset c = b.at();
  b.T("[imagem]").B(P);
  const Offset cEnd = b.at();
  b.B(IMG);
  const Offset e = b.at();
  b.T("[imagem: s\xC3\xB3 alt]").B(P).T("depois");
  Flow fl(b.file());
  ASSERT_OK(fl.flow->open());
  char out[64];
  TEST_ASSERT_EQUAL_size_t(15, cyd::epub::imageCaption(*fl.flow, a, aEnd, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("Legenda um dois", out);
  cyd::epub::imageCaption(*fl.flow, a, 0, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("O farol", out);
  TEST_ASSERT_EQUAL_size_t(0, cyd::epub::imageCaption(*fl.flow, c, cEnd, out, sizeof out));  // vazia, sem alt
  TEST_ASSERT_EQUAL_STRING("", out);
  cyd::epub::imageCaption(*fl.flow, e, 0, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("s\xC3\xB3 alt", out);
  cyd::epub::imageCaption(*fl.flow, a, aEnd, out, 11);  // corta sem quebrar caractere nem deixar espaço no fim
  TEST_ASSERT_EQUAL_STRING("Legenda um", out);
  cyd::epub::imageCaption(*fl.flow, e, 0, out, 5);
  TEST_ASSERT_EQUAL_STRING("s\xC3\xB3", out);
}

// Cabeçalho das ilustrações (issue #45): JPEG baseline e PNG (assinatura + IHDR); o resto é recusado cedo.
void test_image_probe_headers() {
  using cyd::epub::ImageFormat;
  using cyd::epub::ImageProbe;
  const auto png = [](uint32_t w, uint32_t h) {
    std::string s("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16);
    for (uint32_t v : {w, h})
      for (int k = 3; k >= 0; --k) s += char((v >> (8 * k)) & 0xFF);
    return s + std::string("\x08\x02\0\0\0CRC!\0\0\0\0IEND", 17);
  };
  struct Collect : cyd::inflate::Sink {
    std::string s;
    bool write(const uint8_t* d, size_t n) override {
      s.append(reinterpret_cast<const char*>(d), n);
      return true;
    }
  };
  const auto feed = [](ImageProbe& p, const std::string& s, size_t chunk) {
    bool ok = true;
    for (size_t i = 0; ok && i < s.size(); i += chunk)
      ok = p.write(reinterpret_cast<const uint8_t*>(s.data() + i), std::min(chunk, s.size() - i));
    return ok;
  };
  for (size_t chunk : {size_t(1), size_t(7), size_t(4096)}) {
    Collect col;
    ImageProbe p(&col);
    const std::string ok = png(300, 200);
    TEST_ASSERT_TRUE(feed(p, ok, chunk));
    TEST_ASSERT_TRUE(p.done() && p.usable());
    TEST_ASSERT_EQUAL(int(ImageFormat::Png), int(p.format()));
    TEST_ASSERT_EQUAL_UINT16(300, p.width());
    TEST_ASSERT_EQUAL_UINT16(200, p.height());
    TEST_ASSERT_TRUE(col.s == ok);  // repassa tudo ao próximo
  }
  {
    ImageProbe p(nullptr);  // IHDR de 30000 px: recusado antes de decodificar
    TEST_ASSERT_FALSE(feed(p, png(30000, 30000), 4096));
    TEST_ASSERT_FALSE(p.usable());
  }
  {
    std::string bad = png(10, 10);
    bad[3] = 'X';  // assinatura corrompida
    ImageProbe p(nullptr);
    TEST_ASSERT_FALSE(feed(p, bad, 4096));
    TEST_ASSERT_FALSE(p.usable());
  }
  {
    ImageProbe p(nullptr);  // PNG truncado no cabeçalho
    TEST_ASSERT_TRUE(feed(p, png(10, 10).substr(0, 10), 4096));
    TEST_ASSERT_FALSE(p.done() || p.usable());
  }
  {
    ImageProbe p(nullptr);  // GIF (e SVG, texto...): placeholder
    TEST_ASSERT_FALSE(feed(p, "GIF89a\x01\0\x01\0", 4096));
    TEST_ASSERT_FALSE(p.usable());
  }
  {
    const std::string jpg("\xFF\xD8\xFF\xC0\x00\x11\x08\x00\x60\x00\xA0\x03", 12);
    ImageProbe p(nullptr);
    TEST_ASSERT_TRUE(feed(p, jpg, 1));
    TEST_ASSERT_TRUE(p.usable());
    TEST_ASSERT_EQUAL(int(ImageFormat::Jpeg), int(p.format()));
    TEST_ASSERT_EQUAL_UINT16(160, p.width());
    TEST_ASSERT_EQUAL_UINT16(96, p.height());
    std::string prog = jpg;
    prog[3] = '\xC2';  // progressivo: a LovyanGFX não decodifica
    ImageProbe q(nullptr);
    TEST_ASSERT_FALSE(feed(q, prog, 4096));
    TEST_ASSERT_FALSE(q.usable());
  }
}

namespace {
uint32_t gFakeMs = 0;
uint32_t fakeClock() { return gFakeMs += 7; }
bool listNoTmp(const cyd::store::DirEntry& e, void* ctx) {
  const std::string n(e.name);
  if (n.size() > 4 && n.compare(n.size() - 4, 4, ".tmp") == 0) *static_cast<bool*>(ctx) = false;
  return true;
}
}  // namespace

// Conversão com ilustrações: chNNNN.img (ordem do fluxo, legenda, formato e tamanho natural), imagens
// desenháveis extraídas uma vez para img/<chave>.bin; o fluxo é o mesmo com e sem ilustrações.
void test_build_chapter_extracts_illustrations() {
  using cyd::epub::ImageFormat;
  Book bk("v25_ilustracoes_no_texto.epub");
  ASSERT_OK(bk.res.status);
  cyd::epub::SpineItem it;
  ASSERT_OK(cyd::epub::spineItemOf(bk.fs, kId, 0, it));
  ASSERT_OK(bk.build(0).status);
  const std::string plain = bk.flw(0);
  TEST_ASSERT_TRUE(cyd::epub::chapterReady(bk.fs, kId, 0, it));
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 0, it, true));  // cache da 1.0.0: falta o .img

  ASSERT_OK(bk.build(0, true, fakeClock).status);
  TEST_ASSERT_TRUE(plain == bk.flw(0));
  TEST_ASSERT_TRUE(cyd::epub::chapterReady(bk.fs, kId, 0, it, true));
  cyd::epub::ChapterImage im[16];
  uint16_t n = 0;
  ASSERT_OK(cyd::epub::loadImages(bk.fs, kId, 0, im, 16, n));
  TEST_ASSERT_EQUAL_UINT16(10, n);
  struct Want {
    ImageFormat f;
    uint16_t w, h;
    bool cap;
  } const want[] = {{ImageFormat::Jpeg, 160, 96, true}, {ImageFormat::Jpeg, 32, 24, false},
                    {ImageFormat::Jpeg, 64, 400, false}, {ImageFormat::Png, 120, 80, true},
                    {ImageFormat::None, 0, 0, false},    {ImageFormat::None, 0, 0, false},  // GIF, SVG
                    {ImageFormat::None, 0, 0, false},    {ImageFormat::None, 0, 0, false},  // ausente, gigante
                    {ImageFormat::Jpeg, 64, 64, false},  {ImageFormat::Jpeg, 32, 24, false}};
  for (uint16_t i = 0; i < n; ++i) {
    char msg[32];
    std::snprintf(msg, sizeof msg, "imagem %u", unsigned(i));
    TEST_ASSERT_EQUAL_MESSAGE(int(want[i].f), int(im[i].fmt), msg);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(want[i].w, im[i].w, msg);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(want[i].h, im[i].h, msg);
    TEST_ASSERT_EQUAL_MESSAGE(want[i].cap, im[i].capEnd != 0, msg);
    TEST_ASSERT_TRUE_MESSAGE(plain.compare(im[i].start, 7, "[imagem") == 0, msg);
    if (i) TEST_ASSERT_TRUE(im[i].start > im[i - 1].start);
    char path[cyd::store::kBookPathMax];
    cyd::store::bookImagePath(kId, im[i].key, path);
    TEST_ASSERT_EQUAL_MESSAGE(want[i].f != ImageFormat::None, bk.fs.exists(path), msg);
  }
  TEST_ASSERT_EQUAL_UINT32(im[1].key, im[9].key);  // a mesma imagem duas vezes: um arquivo só
  TEST_ASSERT_TRUE(im[0].extMs > 0);
  TEST_ASSERT_EQUAL_UINT16(0, im[9].extMs);
  bool clean = true;
  char dir[cyd::store::kBookPathMax];
  cyd::store::bookDirPath(kId, dir);
  ASSERT_OK(bk.fs.list((std::string(dir) + "/img").c_str(), listNoTmp, &clean));
  TEST_ASSERT_TRUE(clean);

  // Reconverter com o cache de imagens presente: nada é extraído de novo, os tamanhos são os mesmos.
  ASSERT_OK(bk.build(0, true, fakeClock).status);
  cyd::epub::ChapterImage again[16];
  uint16_t n2 = 0;
  ASSERT_OK(cyd::epub::loadImages(bk.fs, kId, 0, again, 16, n2));
  TEST_ASSERT_EQUAL_UINT16(n, n2);
  for (uint16_t i = 0; i < n; ++i) {
    TEST_ASSERT_EQUAL_UINT16(0, again[i].extMs);
    TEST_ASSERT_EQUAL_UINT16(im[i].w, again[i].w);
    TEST_ASSERT_EQUAL(int(im[i].fmt), int(again[i].fmt));
  }
  // Ilustrações desligadas: o .img antigo sai (ligar de novo reconverte, com o fluxo de sempre).
  ASSERT_OK(bk.build(0).status);
  TEST_ASSERT_FALSE(cyd::epub::chapterReady(bk.fs, kId, 0, it, true));
  // Capítulo sem imagens: .img vazio, pronto.
  ASSERT_OK(bk.build(1, true).status);
  ASSERT_OK(cyd::epub::spineItemOf(bk.fs, kId, 1, it));
  TEST_ASSERT_TRUE(cyd::epub::chapterReady(bk.fs, kId, 1, it, true));
  ASSERT_OK(cyd::epub::loadImages(bk.fs, kId, 1, im, 16, n));
  TEST_ASSERT_EQUAL_UINT16(0, n);
}

// O EPUB real que falhou na placa (Dom Casmurro, Gutenberg #55752) — fora do repositório: só roda se existir.
void test_toc_on_real_dom_casmurro_if_present() {
  const char* path = "P:/Projetos/cyd-downloads/epub-real/dom-casmurro.epub";
  if (!std::filesystem::exists(std::filesystem::u8path(path))) TEST_IGNORE_MESSAGE("dom-casmurro.epub ausente");
  Book bk(std::string(path), true);
  ASSERT_OK(bk.res.status);
  for (uint16_t ch = 0; ch < bk.info.spineCount; ++ch) ASSERT_OK(bk.build(ch).status);
  auto c0 = bk.build(0);
  TEST_ASSERT_TRUE(c0.flags & cyd::epub::kFlagImageOnly);  // a capa
  cyd::hyphen::LiangHyphenator pt(cyd::hyphen::patternsForLanguage("pt"));
  auto toc = tocOf(bk);
  size_t checked = 0;
  for (size_t k = 0; k < toc.size(); ++k) {
    if (!toc[k].fragment) continue;
    const Jump j = jumpTo(bk, toc[k], pt);
    // O título do sumário está nas primeiras linhas da página (depois do número do capítulo, se houver).
    std::string head;
    for (auto& l : j.lines) head += l + " ";
    const std::string t(toc[k].title);
    const std::string want = t.substr(0, t.size() < 10 ? t.size() : 10);
    if (head.find(want) == std::string::npos) std::printf("salto %u '%s' -> '%s'\n", unsigned(k), toc[k].title, head.c_str());
    TEST_ASSERT_TRUE_MESSAGE(head.find(want) != std::string::npos, toc[k].title);
    // Entrada corrente = a do salto (ou uma posterior com a MESMA âncora: título do livro + 1º capítulo).
    const int32_t cur = locate(bk, toc[k].spineIndex, j.start);
    TEST_ASSERT_TRUE_MESSAGE(cur >= int32_t(k), toc[k].title);
    uint32_t curOff = 0;
    ASSERT_OK(cyd::epub::anchorOffset(bk.fs, kId, toc[cur].spineIndex, toc[cur].fragment, curOff));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(toc[k].spineIndex, toc[cur].spineIndex, toc[k].title);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(j.start, curOff, toc[k].title);
    if (std::strstr(toc[k].title, "Mil padre-nossos"))
      std::printf("'%s' -> 1a linha '%s', 2a '%s'\n", toc[k].title, j.lines[0].c_str(), j.lines[1].c_str());
    ++checked;
  }
  std::printf("dom casmurro: %u entradas conferidas de %u\n", unsigned(checked), unsigned(toc.size()));
  TEST_ASSERT_TRUE(checked > 100);
  // Lendo o capítulo I (logo depois do cabeçalho): a entrada corrente é a do capítulo I, não a última do arquivo.
  for (size_t k = 0; k < 4; ++k) {
    const Jump jk = jumpTo(bk, toc[k], pt);
    std::printf("  [%u] '%s' spine=%u inicio=%u 1a='%s' corrente=%d\n", unsigned(k), toc[k].title,
                unsigned(toc[k].spineIndex),
                unsigned(jk.start), jk.lines[0].c_str(), int(locate(bk, toc[k].spineIndex, jk.start)));
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_items_carry_block_kind_continuation_and_style);
  RUN_TEST(test_header_validation_and_empty_chapter);
  RUN_TEST(test_seek_and_block_start_on_synthetic_flow_with_small_windows);
  RUN_TEST(test_io_error_is_reported_and_stops);
  RUN_TEST(test_cache_paths);
  RUN_TEST(test_index_and_chapter_cache_use_tmp_and_rename);
  RUN_TEST(test_failed_index_leaves_nothing_and_drm_is_reported);
  RUN_TEST(test_unavailable_chapters_report_issue);
  RUN_TEST(test_hooked_file_cancels_conversion);
  RUN_TEST(test_jpeg_probe);
  RUN_TEST(test_corpus_layout_roundtrip);
  RUN_TEST(test_block_styles_in_layout_and_page_text);
  RUN_TEST(test_liang_hyphenation_in_layout);
  RUN_TEST(test_turn_reads_bounded);
  RUN_TEST(test_toc_anchor_starts_page_at_chapter_title);
  RUN_TEST(test_image_only_chapter_is_flagged);
  RUN_TEST(test_fit_image_rule);
  RUN_TEST(test_image_units_paginate);
  RUN_TEST(test_image_caption_text);
  RUN_TEST(test_image_probe_headers);
  RUN_TEST(test_build_chapter_extracts_illustrations);
  RUN_TEST(test_toc_on_real_dom_casmurro_if_present);
  return UNITY_END();
}
