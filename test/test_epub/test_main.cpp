#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "epub/Book.h"
#include "epub/ChapterConverter.h"
#include "epub/FlowFormat.h"
#include "text/Utf8.h"

using namespace cyd;
using namespace cyd::epub;

// ---------------------------------------------------------------------------------------------------------
// Alocador que conta: os módulos não podem usar heap (arquitetura §3.4). Liga-se só em volta das chamadas.
static bool g_track = false;
static size_t g_allocs = 0;
void* operator new(size_t n) {
  if (g_track) ++g_allocs;
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

namespace {
struct Track {
  Track() {
    g_allocs = 0;
    g_track = true;
  }
  ~Track() { g_track = false; }
};

std::vector<uint8_t> readFile(const std::string& path) {
  std::ifstream in(std::filesystem::u8path(path), std::ios::binary);  // nomes acentuados (v11) no Windows
  TEST_ASSERT_TRUE_MESSAGE(in.good(), path.c_str());
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Arquivo em memória com capacidade fixa (não aloca durante read/write/seek).
class FixedFile : public store::File {
 public:
  explicit FixedFile(size_t cap) : buf_(new uint8_t[cap]), cap_(cap) {}
  explicit FixedFile(const std::vector<uint8_t>& d) : FixedFile(d.size() + 1) {
    std::memcpy(buf_.get(), d.data(), d.size());
    size_ = d.size();
  }
  int32_t read(uint8_t* dst, size_t n) override {
    if (failReads) return -1;
    size_t k = pos_ < size_ ? size_ - pos_ : 0;
    if (k > n) k = n;
    std::memcpy(dst, buf_.get() + pos_, k);
    pos_ += k;
    return static_cast<int32_t>(k);
  }
  int32_t write(const uint8_t* src, size_t n) override {
    if (failWrites || pos_ + n > cap_) return -1;
    std::memcpy(buf_.get() + pos_, src, n);
    pos_ += n;
    if (pos_ > size_) size_ = pos_;
    return static_cast<int32_t>(n);
  }
  bool seek(uint32_t p) override {
    if (p > size_) return false;
    pos_ = p;
    return true;
  }
  uint32_t position() const override { return static_cast<uint32_t>(pos_); }
  uint32_t size() const override { return static_cast<uint32_t>(size_); }
  bool flush() override { return true; }
  void clear() { size_ = pos_ = 0; }
  std::string str() const { return std::string(reinterpret_cast<const char*>(buf_.get()), size_); }
  bool failReads = false, failWrites = false;

 private:
  std::unique_ptr<uint8_t[]> buf_;
  size_t cap_;
  size_t size_ = 0, pos_ = 0;
};

struct Ws {
  uint8_t seg[inflate::kSegments][inflate::kSegmentSize];
  Workspace ws;
  inflate::Window win() { return inflate::Window{{seg[0], seg[1], seg[2], seg[3]}}; }
};
Ws& W() {
  static Ws w;
  return w;
}

const char* kBlockName[] = {"?", "P", "H1", "H2", "H3", "H4", "H5", "H6", "Q", "LI", "HR", "IMG"};

// Fluxo -> texto legível: "[P]" início de bloco, "[+P]" continuação, "{B}" "{I}" "{BI}" "{}" estilos.
std::string render(const std::string& flow, bool checkInvariants = true) {
  TEST_ASSERT_TRUE(flow.size() >= kFlowHeaderSize);
  FlowHeader h;
  const auto* b = reinterpret_cast<const uint8_t*>(flow.data());
  TEST_ASSERT_TRUE(parseFlowHeader(b, flow.size(), h));
  TEST_ASSERT_EQUAL(flow.size() - kFlowHeaderSize, h.bodySize);
  std::string out;
  size_t pos = kFlowHeaderSize;
  size_t sinceBlock = 0;
  bool blockHasChar = true;
  while (pos < flow.size()) {
    Token t = decodeToken(b, flow.size(), pos);
    TEST_ASSERT_TRUE(t.kind != TokenKind::Truncated);
    if (checkInvariants && pos == kFlowHeaderSize) TEST_ASSERT_TRUE(t.kind == TokenKind::Block);
    if (t.kind == TokenKind::Block) {
      if (checkInvariants) TEST_ASSERT_TRUE_MESSAGE(blockHasChar, "bloco vazio");
      blockHasChar = false;
      sinceBlock = 0;
      out += t.continuation ? "[+" : (out.empty() ? "[" : "\n[");
      out += kBlockName[static_cast<int>(t.block)];
      out += "]";
    } else if (t.kind == TokenKind::Style) {
      out += "{";
      if (t.style & kStyleBold) out += "B";
      if (t.style & kStyleItalic) out += "I";
      out += "}";
    } else {
      TEST_ASSERT_TRUE(t.cp >= 0x20 && t.cp != 0x7F);
      blockHasChar = true;
      sinceBlock += t.len;
      if (checkInvariants) TEST_ASSERT_TRUE(sinceBlock <= kMaxBlockBytes);
      char u[4];
      out.append(u, text::encodeUtf8(t.cp, u));
    }
    pos += t.len;
  }
  if (checkInvariants) TEST_ASSERT_TRUE_MESSAGE(blockHasChar, "último bloco vazio");
  return out;
}

FixedFile& outFile() {
  static FixedFile f(64u << 20);
  return f;
}

// Converte um XHTML entregue em pedaços de `chunk` bytes; devolve o fluxo bruto.
std::string convertRaw(const std::string& xhtml, size_t chunk = 8192, uint16_t* flags = nullptr) {
  FixedFile& out = outFile();
  out.clear();
  ChapterConverter& c = W().ws.converter;
  TEST_ASSERT_TRUE(c.begin(out, W().ws.xml, 0xABCD1234u));
  const auto* p = reinterpret_cast<const uint8_t*>(xhtml.data());
  for (size_t i = 0; i < xhtml.size(); i += chunk) TEST_ASSERT_TRUE(c.write(p + i, std::min(chunk, xhtml.size() - i)));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(c.finish(0)));
  if (flags) *flags = c.flags();
  return out.str();
}
std::string convert(const std::string& body, size_t chunk = 8192, uint16_t* flags = nullptr) {
  return render(convertRaw(body, chunk, flags));
}
std::string page(const std::string& inner) {
  return "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!DOCTYPE html>\n<html xmlns=\"http://www.w3.org/1999/xhtml\">"
         "<head><title>Título NAO</title><style>p{x:y}</style></head><body>\n" +
         inner + "\n</body></html>";
}
}  // namespace

// ------------------------------------------------- formato -----------------------------------------------
void test_flow_header_roundtrip_and_rejects_bad_magic() {
  FlowHeader h;
  h.version = kFlowVersion;
  h.flags = 0x0102;
  h.bodySize = 123456;
  h.sourceCrc = 0xDEADBEEF;
  uint8_t b[kFlowHeaderSize];
  writeFlowHeader(h, b);
  TEST_ASSERT_EQUAL_MEMORY("CYDF", b, 4);
  FlowHeader r;
  TEST_ASSERT_TRUE(parseFlowHeader(b, sizeof(b), r));
  TEST_ASSERT_EQUAL(0x0102, r.flags);
  TEST_ASSERT_EQUAL(123456, r.bodySize);
  TEST_ASSERT_EQUAL_HEX32(0xDEADBEEF, r.sourceCrc);
  b[0] = 'X';
  TEST_ASSERT_FALSE(parseFlowHeader(b, sizeof(b), r));
  writeFlowHeader(h, b);
  b[4] = kFlowVersion + 1;
  TEST_ASSERT_FALSE(parseFlowHeader(b, sizeof(b), r));
  TEST_ASSERT_FALSE(parseFlowHeader(b, 10, r));
}

void test_header_carries_source_crc_and_body_size() {
  std::string raw = convertRaw(page("<p>Oi</p>"));
  FlowHeader h;
  TEST_ASSERT_TRUE(parseFlowHeader(reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), h));
  TEST_ASSERT_EQUAL_HEX32(0xABCD1234u, h.sourceCrc);
  TEST_ASSERT_EQUAL(raw.size() - kFlowHeaderSize, h.bodySize);
  // Corpo exato: bloco P + "Oi".
  TEST_ASSERT_EQUAL(4, h.bodySize);
  TEST_ASSERT_EQUAL_HEX8(kMarkBlock, raw[16]);
  TEST_ASSERT_EQUAL_HEX8(0x41, raw[17]);
}

// ------------------------------------------------- conversão ---------------------------------------------
void test_paragraphs_headings_and_whitespace() {
  TEST_ASSERT_EQUAL_STRING("[H1]Capítulo 1\n[P]Primeiro parágrafo com espaços.\n[P]Segundo.",
                           convert(page("<h1 id=\"c1\">Capítulo   1</h1>\n<p>  Primeiro\n parágrafo\tcom   espaços. </p>"
                                        "<p>Segundo.</p><p>   </p>")).c_str());
}

void test_bold_italic_markers_reset_per_block() {
  TEST_ASSERT_EQUAL_STRING("[P]Texto {B}negrito{}, {I}itálico{}, {B}forte{} e {BI}ambos{}.\n[P]{I}começa itálico",
                           convert(page("<p>Texto <b>negrito</b>, <i>itálico</i>, <strong>forte</strong> e "
                                        "<b><em>ambos</em></b>.</p><p><i>começa itálico</i></p>")).c_str());
}

void test_css_style_attribute_bold_italic() {
  TEST_ASSERT_EQUAL_STRING("[P]a {B}b{} {I}c",
                           convert(page("<p>a <span style=\"font-weight: bold\">b</span> "
                                        "<span style='font-style:italic'>c</span></p>")).c_str());
}

void test_br_hr_lists_quote() {
  TEST_ASSERT_EQUAL_STRING(
      "[P]Linha um[+P]linha dois\n[HR]* * *\n[LI]– Item um\n[LI]– Item dois\n[LI]1. Primeiro\n[LI]2. Segundo\n[Q]Citação.",
      convert(page("<p>Linha um<br/>linha dois</p><hr/><ul><li>Item um</li><li>Item dois</li></ul>"
                   "<ol><li>Primeiro</li><li><p>Segundo</p></li></ol><blockquote><p>Citação.</p></blockquote>"))
          .c_str());
}

void test_entities_unknown_tags_script_style_table() {
  TEST_ASSERT_EQUAL_STRING(
      "[P]& < > \" é ç — … \xC2\xA0x\n[P]Texto dentro de tag desconhecida.\n[P]Coluna A Coluna B\n[P]célula 1 célula 2",
      convert(page("<p>&amp; &lt; &gt; &quot; &#233; &#x00E7; &mdash; &hellip; &nbsp;x</p>"
                   "<p><desconhecida>Texto dentro de tag desconhecida.</desconhecida></p>"
                   "<script>var x = \"NAO_DEVE_APARECER\";</script><style>/* NAO_DEVE_APARECER */</style>"
                   "<table><tr><th>Coluna A</th><th>Coluna B</th></tr><tr><td>célula 1</td><td>célula 2</td></tr></table>"))
          .c_str());
}

void test_images_become_placeholder_blocks() {
  TEST_ASSERT_EQUAL_STRING("[P]Antes da imagem\n[IMG][imagem: ilustração][+P]depois.\n[IMG][imagem]",
                           convert(page("<p>Antes da imagem <img src=\"a.png\" alt=\" ilustração \"/> depois.</p>"
                                        "<div><img src=\"capa.png\"/></div>"))
                               .c_str());
  TEST_ASSERT_EQUAL_STRING("[IMG][imagem]\n[P]x", convert(page("<svg><image href=\"c.jpg\"/><title>NAO</title></svg><p>x</p>")).c_str());
}

// Issue #45: cada <img> com src resolvível vira uma ImageRef (início do bloco no fluxo, chave do caminho
// resolvido relativo ao capítulo) e a <figcaption> logo depois da imagem é a legenda dela. O fluxo não muda.
void test_image_refs_resolve_src_and_figcaption() {
  const std::string xhtml = page(
      "<p>a</p><figure><img src=\"../imagens/f%C3%A9.png#x\" alt=\"x\"/>\n<figcaption>Legenda <i>um</i></figcaption>"
      "</figure><p>b <img src=\"http://x/y.png\"/> c</p><div><img src=\"z.gif\"/></div><p>texto</p>"
      "<figcaption>solta</figcaption><img src=\"../../../fora.png\"/><figure><img src=\"w.jpg\"/><figcaption>"
      "<img src=\"w.jpg\"/>dentro</figcaption></figure>");
  const std::string plain = convertRaw(xhtml);
  ImageRef refs[8] = {};
  char path[kMaxPath];
  ChapterConverter& c = W().ws.converter;
  c.setImages(refs, 8, "OEBPS/texto/", path);
  const std::string raw = convertRaw(xhtml);
  c.setImages(nullptr, 0, nullptr, nullptr);
  TEST_ASSERT_TRUE(plain == raw);  // mesmos bytes: posições salvas continuam valendo
  TEST_ASSERT_EQUAL_UINT16(4, c.imageCount());  // http: e fora da raiz não entram
  const size_t img = raw.find("[imagem: x]");
  TEST_ASSERT_EQUAL_UINT32(img, refs[0].start);
  const size_t um = raw.find("um");
  TEST_ASSERT_EQUAL_UINT32(um + 2, refs[0].capEnd);
  TEST_ASSERT_EQUAL_UINT8(kMarkBlock, static_cast<uint8_t>(raw[um + 2]));  // o bloco seguinte começa ali
  const char* fe = "OEBPS/imagens/f\xC3\xA9.png";
  TEST_ASSERT_EQUAL_UINT32(pathHash(fe, std::strlen(fe)), refs[0].key);
  const char* z = "OEBPS/texto/z.gif";
  TEST_ASSERT_EQUAL_UINT32(pathHash(z, std::strlen(z)), refs[1].key);
  TEST_ASSERT_EQUAL_UINT32(0, refs[1].capEnd);  // texto entre a imagem e a figcaption: não é legenda
  TEST_ASSERT_EQUAL_UINT32(0, refs[2].capEnd);  // outra imagem dentro da legenda: fica texto comum
  TEST_ASSERT_EQUAL_UINT32(refs[2].key, refs[3].key);
  // Limite: o que passa de cap fica só no texto "[imagem]".
  c.setImages(refs, 1, "OEBPS/texto/", path);
  convertRaw(xhtml);
  c.setImages(nullptr, 0, nullptr, nullptr);
  TEST_ASSERT_EQUAL_UINT16(1, c.imageCount());
}

void test_soft_hyphen_and_nbsp_preserved() {
  TEST_ASSERT_EQUAL_STRING("[P]para\xC2\xADle\xC2\xADle", convert(page("<p>para&shy;le\xC2\xADle</p>")).c_str());
}

void test_unclosed_paragraphs_and_truncated_tag() {
  uint16_t flags = 0;
  TEST_ASSERT_EQUAL_STRING("[P]um\n[P]dois\n[P]três",
                           convert("<html><body><p>um<p>dois<div><span>três<p class=\"trunc", 8192, &flags).c_str());
  TEST_ASSERT_TRUE(flags & kFlagMarkupRecovered);
}

void test_text_outside_blocks_and_mixed_content() {
  TEST_ASSERT_EQUAL_STRING("[P]solto\n[P]dentro\n[P]depois",
                           convert("<body>solto<p>dentro</p>depois</body>").c_str());
}

void test_invalid_utf8_becomes_replacement_and_flag() {
  uint16_t flags = 0;
  TEST_ASSERT_EQUAL_STRING("[P]a\xEF\xBF\xBD" "b\xEF\xBF\xBD", convert(page("<p>a\xE9" "b\xC3</p>"), 8192, &flags).c_str());
  TEST_ASSERT_TRUE(flags & kFlagBadEncoding);
}

void test_utf8_split_across_chunks() {
  const std::string doc = page("<p>Coração ação — “aspas” 😀</p>");
  const std::string whole = convert(doc);
  for (size_t c : {size_t(1), size_t(2), size_t(3), size_t(5)}) TEST_ASSERT_EQUAL_STRING(whole.c_str(), convert(doc, c).c_str());
  TEST_ASSERT_EQUAL_STRING("[P]Coração ação — “aspas” 😀", whole.c_str());
}

void test_latin1_declared_is_transcoded() {
  uint16_t flags = 0;
  std::string doc = "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><html><body><p>Cora\xE7\xE3o \x93" "cp\x94</p></body></html>";
  TEST_ASSERT_EQUAL_STRING("[P]Coração “cp”", convert(doc, 8192, &flags).c_str());
  TEST_ASSERT_TRUE(flags & kFlagTranscoded);
  TEST_ASSERT_FALSE(flags & kFlagBadEncoding);
  TEST_ASSERT_EQUAL_STRING("[P]Coração “cp”", convert(doc, 3).c_str());  // declaração fatiada
}

void test_control_chars_dropped() {
  TEST_ASSERT_EQUAL_STRING("[P]ab c", convert(page("<p>a\x01" "b\x7F c&#x1F;</p>")).c_str());
}

void test_deep_nesting_is_flattened() {
  std::string doc = "<html><body>";
  for (int i = 0; i < 20000; ++i) doc += "<div>";
  doc += "<p>fundo";
  for (int i = 0; i < 5000; ++i) doc += "<span>";
  doc += " mais</p>";
  for (int i = 0; i < 20000; ++i) doc += "</div>";
  doc += "<p>fim</p></body></html>";
  uint16_t flags = 0;
  std::string out = convert(doc, 8192, &flags);
  TEST_ASSERT_TRUE(out.find("fundo mais") != std::string::npos);
  TEST_ASSERT_TRUE(out.find("fim") != std::string::npos);
  TEST_ASSERT_TRUE(flags & kFlagDepthClipped);
}

void test_giant_paragraph_is_cut_in_bounded_blocks() {
  std::string doc = "<html><body><p>";
  std::string word = "palavra ";
  while (doc.size() < 300000) doc += word;
  doc += "fim</p><p>";
  doc += std::string(20000, 'x');  // sem espaços: corte à força
  doc += "</p></body></html>";
  std::string out = convert(doc);  // render() confere kMaxBlockBytes e blocos não vazios
  TEST_ASSERT_TRUE(out.find("[+P]") != std::string::npos);
  TEST_ASSERT_TRUE(out.find("fim") != std::string::npos);
  TEST_ASSERT_TRUE(out.find("  ") == std::string::npos);
}

void test_style_restated_after_continuation() {
  std::string doc = "<p><b>negrito<br/>continua</b></p>";
  TEST_ASSERT_EQUAL_STRING("[P]{B}negrito[+P]{B}continua", convert(doc).c_str());
}

void test_write_error_is_reported() {
  FixedFile out(1u << 20);
  ChapterConverter& c = W().ws.converter;
  TEST_ASSERT_TRUE(c.begin(out, W().ws.xml, 0));
  out.failWrites = true;
  std::string doc = page("<p>" + std::string(5000, 'a') + "</p>");
  bool ok = c.write(reinterpret_cast<const uint8_t*>(doc.data()), doc.size());
  Status st = c.finish(0);
  TEST_ASSERT_TRUE(!ok || st == Status::IoError);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::IoError), static_cast<int>(st));
}

// ------------------------------------------------- livro -------------------------------------------------
namespace {
struct Opened {
  std::unique_ptr<FixedFile> epub;
  FixedFile idx{4u << 20};
  BookInfo info;
  IndexResult res;
};
std::unique_ptr<Opened> openBook(const std::string& name) {
  auto o = std::make_unique<Opened>();
  o->epub = std::make_unique<FixedFile>(readFile("test/fixtures/epub/" + name));
  Track t;
  o->res = indexBook(*o->epub, o->idx, W().ws, W().win(), o->info);
  TEST_ASSERT_EQUAL_MESSAGE(0, g_allocs, "indexBook alocou heap");
  return o;
}

std::string chapterText(Opened& o, uint16_t i, ChapterResult* res = nullptr) {
  BookIndex bi;
  BookInfo info;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(bi.open(o.idx, info)));
  SpineItem item;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(bi.spineItem(i, item)));
  FixedFile& out = outFile();
  out.clear();
  ChapterResult r;
  {
    Track t;
    r = convertChapter(*o.epub, item, out, W().ws, W().win());
    TEST_ASSERT_EQUAL_MESSAGE(0, g_allocs, "convertChapter alocou heap");
  }
  if (res) *res = r;
  if (r.status != Status::Ok) return std::string();
  return render(out.str());
}

struct TocList {
  std::vector<TocEntry> e;
  std::vector<std::string> titles;
};
bool onToc(const TocEntry& t, void* ctx) {
  auto* l = static_cast<TocList*>(ctx);
  l->e.push_back(t);
  l->titles.emplace_back(t.title);
  return true;
}
TocList toc(Opened& o) {
  BookIndex bi;
  BookInfo info;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(bi.open(o.idx, info)));
  TocList l;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(bi.forEachToc(onToc, &l)));
  return l;
}
}  // namespace

void test_index_epub2_with_ncx() {
  auto o = openBook("v01_epub2_ncx.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(o->res.status));
  TEST_ASSERT_EQUAL_STRING("O Farol da Ilha", o->info.title);
  TEST_ASSERT_EQUAL_STRING("Projeto cyd-ereader", o->info.author);
  TEST_ASSERT_EQUAL_STRING("pt-BR", o->info.language);
  TEST_ASSERT_EQUAL(3, o->info.spineCount);
  TEST_ASSERT_EQUAL(3, o->info.tocCount);
  TEST_ASSERT_EQUAL(static_cast<int>(TocSource::Ncx), static_cast<int>(o->info.tocSource));
  TEST_ASSERT_EQUAL(static_cast<int>(CoverType::None), static_cast<int>(o->info.coverType));
  TEST_ASSERT_TRUE(o->info.totalUncompressed > 3000);
  TocList l = toc(*o);
  TEST_ASSERT_EQUAL(3, l.e.size());
  TEST_ASSERT_EQUAL_STRING("Capítulo 2", l.titles[1].c_str());
  TEST_ASSERT_EQUAL(1, l.e[1].spineIndex);
  TEST_ASSERT_EQUAL(0, l.e[1].level);
  std::string c1 = chapterText(*o, 0);
  TEST_ASSERT_EQUAL_STRING("[H1]Capítulo 1\n[P]Naquela manhã", c1.substr(0, std::strlen("[H1]Capítulo 1\n[P]Naquela manhã")).c_str());
  TEST_ASSERT_TRUE(c1.find("Título NAO") == std::string::npos);
}

void test_index_epub3_nav_preferred_and_nested_toc() {
  auto o = openBook("v03_epub3_nav_e_ncx.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(TocSource::Nav), static_cast<int>(o->info.tocSource));
  auto o6 = openBook("v06_epub3_sumario_aninhado_12cap.epub");
  TEST_ASSERT_EQUAL(12, o6->info.spineCount);
  TocList l = toc(*o6);
  TEST_ASSERT_EQUAL(36, l.e.size());
  TEST_ASSERT_EQUAL_STRING("Seção 1.2", l.titles[2].c_str());
  TEST_ASSERT_EQUAL(1, l.e[2].level);
  TEST_ASSERT_EQUAL(0, l.e[2].spineIndex);
  TEST_ASSERT_EQUAL(11, l.e[35].spineIndex);
}

void test_covers_epub3_png_and_epub2_jpeg() {
  auto o = openBook("v04_epub3_capa_png.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(CoverType::Png), static_cast<int>(o->info.coverType));
  struct Collect : inflate::Sink {
    std::string s;
    bool write(const uint8_t* d, size_t n) override {
      s.append(reinterpret_cast<const char*>(d), n);
      return true;
    }
  } png;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(extractCover(*o->epub, o->info, W().ws, W().win(), png)));
  TEST_ASSERT_EQUAL_MEMORY("\x89PNG", png.s.data(), 4);
  auto o5 = openBook("v05_epub2_capa_jpeg.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(CoverType::Jpeg), static_cast<int>(o5->info.coverType));
  Collect jpg;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(extractCover(*o5->epub, o5->info, W().ws, W().win(), jpg)));
  TEST_ASSERT_EQUAL_MEMORY("\xFF\xD8", jpg.s.data(), 2);
  auto none = openBook("v01_epub2_ncx.epub");
  Collect nothing;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::NotFound),
                    static_cast<int>(extractCover(*none->epub, none->info, W().ws, W().win(), nothing)));
}

void test_accented_and_percent_encoded_hrefs_resolve() {
  auto o = openBook("v10_nomes_internos_acentuados.epub");
  TEST_ASSERT_EQUAL(3, o->info.spineCount);
  for (uint16_t i = 0; i < 3; ++i) {
    ChapterResult r;
    chapterText(*o, i, &r);
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(r.status));
  }
}

void test_metadata_missing_and_truncated() {
  auto o = openBook("v18_sem_metadados.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(o->res.status));
  TEST_ASSERT_EQUAL_STRING("", o->info.title);
  TEST_ASSERT_EQUAL_STRING("", o->info.author);
  auto g = openBook("v19_titulo_gigante_latinA.epub");
  TEST_ASSERT_TRUE(std::strlen(g->info.title) < kMaxTitle);
  TEST_ASSERT_TRUE(std::strlen(g->info.title) > 200);
  // Corte numa fronteira de code point: o título continua UTF-8 válido.
  const auto* t = reinterpret_cast<const uint8_t*>(g->info.title);
  size_t len = std::strlen(g->info.title), pos = 0;
  while (pos < len) TEST_ASSERT_TRUE(text::decodeUtf8(t, len, pos) != text::kReplacement);
  TEST_ASSERT_TRUE(std::strstr(g->info.author, "Ł") != nullptr);
}

void test_rejections_carry_problem() {
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::Drm), static_cast<int>(openBook("r11_drm_adobe_adept.epub")->res.problem));
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::None), static_cast<int>(openBook("v21_ofuscacao_fonte_idpf.epub")->res.problem));
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::NotZip), static_cast<int>(openBook("r10_arquivo_zero_bytes.epub")->res.problem));
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::NoContainer), static_cast<int>(openBook("r01_sem_container_xml.epub")->res.problem));
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::NoPackage), static_cast<int>(openBook("r02_container_opf_inexistente.epub")->res.problem));
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::NoSpine), static_cast<int>(openBook("r06_spine_vazio.epub")->res.problem));
  TEST_ASSERT_EQUAL(static_cast<int>(Problem::Encrypted), static_cast<int>(openBook("r12_zip_criptografado.epub")->res.problem));
}

void test_missing_and_ghost_spine_items() {
  auto d1 = openBook("d01_spine_item_inexistente.epub");
  TEST_ASSERT_EQUAL(3, d1->info.spineCount);  // o itemref "fantasma" some
  TEST_ASSERT_TRUE(d1->res.warnings & kWarnSpineDropped);
  auto d2 = openBook("d02_manifest_arquivo_ausente.epub");
  TEST_ASSERT_TRUE(d2->res.warnings & kWarnSpineMissing);
  bool sawMissing = false;
  for (uint16_t i = 0; i < d2->info.spineCount; ++i) {
    ChapterResult r;
    chapterText(*d2, i, &r);
    if (r.status == Status::NotFound) sawMissing = true;
  }
  TEST_ASSERT_TRUE(sawMissing);
}

void test_toc_falls_back_when_nav_broken() {
  auto o = openBook("d16_nav_quebrado.epub");
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(o->res.status));
  TEST_ASSERT_EQUAL(0, o->info.tocCount);
  TEST_ASSERT_EQUAL(static_cast<int>(TocSource::None), static_cast<int>(o->info.tocSource));
}

void test_corrupted_index_is_rejected() {
  auto o = openBook("v01_epub2_ncx.epub");
  std::string idx = o->idx.str();
  idx[0] = 'X';
  FixedFile bad(std::vector<uint8_t>(idx.begin(), idx.end()));
  BookIndex bi;
  BookInfo info;
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(bi.open(bad, info)));
  FixedFile cut(std::vector<uint8_t>(idx.begin(), idx.begin() + 100));
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Corrupt), static_cast<int>(bi.open(cut, info)));
}

// Diretório central hostil: capítulos de 2 GiB declarados somam mais de 4 GiB; o total satura (antes dava a volta).
void test_total_uncompressed_saturates() {
  std::vector<uint8_t> d = readFile("test/fixtures/epub/v01_epub2_ncx.epub");
  int patched = 0;
  for (size_t i = 0; i + 46 <= d.size(); ++i) {
    if (d[i] != 'P' || d[i + 1] != 'K' || d[i + 2] != 1 || d[i + 3] != 2) continue;  // registro central
    const size_t nameLen = size_t(d[i + 28] | d[i + 29] << 8);
    if (i + 46 + nameLen > d.size()) continue;
    if (std::string(reinterpret_cast<const char*>(&d[i + 46]), nameLen).find("capitulo") == std::string::npos) continue;
    const uint8_t twoGiB[4] = {0, 0, 0, 0x80};
    std::memcpy(&d[i + 24], twoGiB, 4);  // tamanho descomprimido
    ++patched;
  }
  TEST_ASSERT_EQUAL(3, patched);
  FixedFile epub(d), idx(1u << 20);
  BookInfo info;
  const IndexResult r = indexBook(epub, idx, W().ws, W().win(), info);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, info.totalUncompressed);
}

void test_chapter_degradations() {
  auto bomb = openBook("d12_zip_bomb_30mb.epub");
  ChapterResult r;
  chapterText(*bomb, 1, &r);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Unsupported), static_cast<int>(r.status));
  TEST_ASSERT_EQUAL(static_cast<int>(ChapterIssue::TooLarge), static_cast<int>(r.issue));
  auto crc = openBook("d11_crc_errado.epub");
  std::string t = chapterText(*crc, 1, &r);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(r.flags & kFlagCrcMismatch);
  TEST_ASSERT_TRUE(t.size() > 100);
  auto lzma = openBook("d13_metodo_compressao_desconhecido.epub");
  chapterText(*lzma, 1, &r);
  TEST_ASSERT_EQUAL(static_cast<int>(ChapterIssue::UnsupportedMethod), static_cast<int>(r.issue));
  auto liar = openBook("d15_tamanho_declarado_mentiroso.epub");
  chapterText(*liar, 1, &r);
  TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok), static_cast<int>(r.status));
  TEST_ASSERT_TRUE(r.flags & kFlagTruncated);
}

// ---------------------------------------- corpus inteiro (manifest.json) ---------------------------------
namespace {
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
  auto raw = readFile("test/fixtures/epub/manifest.json");
  std::string s(raw.begin(), raw.end());
  std::vector<Case> cases;
  size_t p = 0;
  while ((p = s.find("\"arquivo\"", p)) != std::string::npos) {
    size_t end = s.find('}', p);
    std::string obj = s.substr(p, end - p);
    cases.push_back({jsonField(obj, "arquivo"), jsonField(obj, "categoria"), jsonField(obj, "texto_proibido")});
    p = end;
  }
  return cases;
}
}  // namespace

void test_corpus_outcomes_match_manifest() {
  auto cases = loadManifest();
  TEST_ASSERT_EQUAL(61, cases.size());
  int abrir = 0, degradado = 0, rejeitar = 0;
  size_t peakFlow = 0;
  for (auto& c : cases) {
    auto o = openBook(c.file);
    const bool indexed = o->res.status == Status::Ok;
    int okChapters = 0, failedChapters = 0;
    uint16_t degradedFlags = 0;
    if (indexed) {
      for (uint16_t i = 0; i < o->info.spineCount; ++i) {
        ChapterResult r;
        std::string t = chapterText(*o, i, &r);
        if (r.status == Status::Ok) {
          ++okChapters;
          degradedFlags |= r.flags;
          if (r.flowBytes > peakFlow) peakFlow = r.flowBytes;
          if (!c.forbidden.empty()) TEST_ASSERT_TRUE_MESSAGE(t.find(c.forbidden) == std::string::npos, c.file.c_str());
        } else {
          ++failedChapters;
        }
      }
    }
    if (c.category == "ABRIR") {
      TEST_ASSERT_TRUE_MESSAGE(indexed, c.file.c_str());
      TEST_ASSERT_EQUAL_MESSAGE(0, failedChapters, c.file.c_str());
      TEST_ASSERT_TRUE_MESSAGE(okChapters > 0, c.file.c_str());
      ++abrir;
    } else if (c.category == "DEGRADADO") {
      TEST_ASSERT_TRUE_MESSAGE(indexed, c.file.c_str());
      TEST_ASSERT_TRUE_MESSAGE(okChapters > 0, c.file.c_str());
      ++degradado;
    } else {
      TEST_ASSERT_EQUAL_STRING("REJEITAR", c.category.c_str());
      TEST_ASSERT_FALSE_MESSAGE(indexed, c.file.c_str());
      TEST_ASSERT_TRUE_MESSAGE(o->res.problem != Problem::None, c.file.c_str());
      if (c.file.find("drm") != std::string::npos) TEST_ASSERT_EQUAL(static_cast<int>(Problem::Drm), static_cast<int>(o->res.problem));
      ++rejeitar;
    }
    printf("%-52s %-9s idx=%d prob=%d spine=%u toc=%u ok=%d falhas=%d flags=0x%02X\n", c.file.c_str(), c.category.c_str(),
           static_cast<int>(o->res.status), static_cast<int>(o->res.problem), o->info.spineCount, o->info.tocCount, okChapters,
           failedChapters, degradedFlags);
  }
  printf("ABRIR %d / DEGRADADO %d / REJEITAR %d; maior fluxo %u bytes\n", abrir, degradado, rejeitar, static_cast<unsigned>(peakFlow));
  TEST_ASSERT_EQUAL(28, abrir);
  TEST_ASSERT_EQUAL(20, degradado);
  TEST_ASSERT_EQUAL(13, rejeitar);
}

void test_memory_budget() {
  // Pico de RAM do pipeline = Workspace + janela de 4 × 8 KB (nada de heap: conferido por Track nos testes).
  printf("sizeof(Workspace)=%u (Inflater %u, Archive %u, Tokenizer %u, ChapterConverter %u, IndexScratch %u); "
         "janela %u; BookInfo %u\n",
         static_cast<unsigned>(sizeof(Workspace)), static_cast<unsigned>(sizeof(inflate::Inflater)),
         static_cast<unsigned>(sizeof(zip::Archive)), static_cast<unsigned>(sizeof(xml::Tokenizer)),
         static_cast<unsigned>(sizeof(ChapterConverter)), static_cast<unsigned>(sizeof(IndexScratch)),
         static_cast<unsigned>(inflate::kWindowSize), static_cast<unsigned>(sizeof(BookInfo)));
  // Orçamento §5.2 sem a janela: estado do inflate (~1 KB) + expat (16 KB) + buffers (4 KB) = ~21 KB.
  TEST_ASSERT_TRUE(sizeof(Workspace) <= 12 * 1024);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_flow_header_roundtrip_and_rejects_bad_magic);
  RUN_TEST(test_header_carries_source_crc_and_body_size);
  RUN_TEST(test_paragraphs_headings_and_whitespace);
  RUN_TEST(test_bold_italic_markers_reset_per_block);
  RUN_TEST(test_css_style_attribute_bold_italic);
  RUN_TEST(test_br_hr_lists_quote);
  RUN_TEST(test_entities_unknown_tags_script_style_table);
  RUN_TEST(test_images_become_placeholder_blocks);
  RUN_TEST(test_image_refs_resolve_src_and_figcaption);
  RUN_TEST(test_soft_hyphen_and_nbsp_preserved);
  RUN_TEST(test_unclosed_paragraphs_and_truncated_tag);
  RUN_TEST(test_text_outside_blocks_and_mixed_content);
  RUN_TEST(test_invalid_utf8_becomes_replacement_and_flag);
  RUN_TEST(test_utf8_split_across_chunks);
  RUN_TEST(test_latin1_declared_is_transcoded);
  RUN_TEST(test_control_chars_dropped);
  RUN_TEST(test_deep_nesting_is_flattened);
  RUN_TEST(test_giant_paragraph_is_cut_in_bounded_blocks);
  RUN_TEST(test_style_restated_after_continuation);
  RUN_TEST(test_write_error_is_reported);
  RUN_TEST(test_index_epub2_with_ncx);
  RUN_TEST(test_index_epub3_nav_preferred_and_nested_toc);
  RUN_TEST(test_covers_epub3_png_and_epub2_jpeg);
  RUN_TEST(test_accented_and_percent_encoded_hrefs_resolve);
  RUN_TEST(test_metadata_missing_and_truncated);
  RUN_TEST(test_rejections_carry_problem);
  RUN_TEST(test_missing_and_ghost_spine_items);
  RUN_TEST(test_toc_falls_back_when_nav_broken);
  RUN_TEST(test_corrupted_index_is_rejected);
  RUN_TEST(test_total_uncompressed_saturates);
  RUN_TEST(test_chapter_degradations);
  RUN_TEST(test_corpus_outcomes_match_manifest);
  RUN_TEST(test_memory_budget);
  return UNITY_END();
}
