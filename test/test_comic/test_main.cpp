// test_comic — issue #54: formato .cydq (ComicFile), linha RGB565, navegação, terços do mangá, miniatura.
// Arquivos sintéticos montados na memória (MemFileSystem): nenhuma imagem real.
#include <unity.h>
#include <memory>
#include <string>
#include <vector>
#include "comic/ComicFile.h"
#include "store/MemFileSystem.h"

using namespace cyd;
using namespace cyd::comic;
using cyd::reader::TapZone;

void setUp() {}
void tearDown() {}

namespace {
void put16(std::string& s, size_t at, uint16_t v) {
  s[at] = char(v & 0xFF);
  s[at + 1] = char(v >> 8);
}
void put32(std::string& s, size_t at, uint32_t v) {
  put16(s, at, uint16_t(v));
  put16(s, at + 2, uint16_t(v >> 16));
}

struct TileSpec {
  uint16_t page;
  Rect hl;
};
// Monta um .cydq: cabeçalho | pedaços | páginas | miniatura 2x3 | telas dos pedaços | telas das páginas.
// A tela n (pedaços, depois páginas) é toda preenchida com o byte 0x10 + n.
struct Spec {
  Color color = Color::Gray4;
  Direction dir = Direction::Rtl;
  std::vector<TileSpec> tiles{{0, {10, 20, 100, 80}}, {0, {110, 20, 100, 80}}, {1, {0, 0, 320, 240}}};
  uint16_t pages = 2;
  bool thumb = true;
};
constexpr size_t kTilesAt = 32;
constexpr uint8_t kThumbPx[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

std::string build(const Spec& sp) {
  const uint32_t screen = sp.color == Color::Gray4 ? kGray4Bytes : kPal8Bytes;
  const uint32_t nt = uint32_t(sp.tiles.size());
  const uint32_t pagesAt = kTilesAt + 16 * nt;
  const uint32_t thumbAt = pagesAt + 4u * sp.pages;
  const uint32_t dataAt = thumbAt + (sp.thumb ? 8 + sizeof kThumbPx : 0);
  std::string s(dataAt, '\0');
  s.replace(0, 4, "CYDQ");
  s[4] = char(kVersion);
  s[5] = char(sp.color);
  s[6] = char(sp.dir);
  put16(s, 8, kScreenW);
  put16(s, 10, kScreenH);
  put32(s, 12, nt);
  put16(s, 16, sp.pages);
  put32(s, 20, kTilesAt);
  put32(s, 24, pagesAt);
  put32(s, 28, sp.thumb ? thumbAt : 0);
  for (uint32_t i = 0; i < nt; ++i) {
    const size_t r = kTilesAt + 16 * i;
    put32(s, r, dataAt + i * screen);
    put16(s, r + 4, sp.tiles[i].page);
    put16(s, r + 8, sp.tiles[i].hl.x);
    put16(s, r + 10, sp.tiles[i].hl.y);
    put16(s, r + 12, sp.tiles[i].hl.w);
    put16(s, r + 14, sp.tiles[i].hl.h);
  }
  for (uint32_t p = 0; p < sp.pages; ++p) put32(s, pagesAt + 4 * p, dataAt + (nt + p) * screen);
  if (sp.thumb) {
    s.replace(thumbAt, 4, "T565");
    put16(s, thumbAt + 4, 2);
    put16(s, thumbAt + 6, 3);
    s.replace(thumbAt + 8, sizeof kThumbPx, reinterpret_cast<const char*>(kThumbPx), sizeof kThumbPx);
  }
  for (uint32_t n = 0; n < nt + sp.pages; ++n) s.append(screen, char(0x10 + n));
  return s;
}

// Abre `bytes` como /c.cydq; o arquivo fica em `file` (precisa viver enquanto o ComicFile é usado).
Status openBytes(const std::string& bytes, store::MemFileSystem& fs, std::unique_ptr<store::File>& file,
                 ComicFile& c) {
  fs.put("/c.cydq", bytes);
  file = fs.open("/c.cydq", store::OpenMode::Read);
  return c.open(*file);
}
Status openStatus(const std::string& bytes) {
  store::MemFileSystem fs;
  std::unique_ptr<store::File> f;
  ComicFile c;
  return openBytes(bytes, fs, f, c);
}
}  // namespace

static void test_open_valid() {
  Spec sp;
  sp.dir = Direction::Vertical;
  store::MemFileSystem fs;
  std::unique_ptr<store::File> f;
  ComicFile c;
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(build(sp), fs, f, c));
  TEST_ASSERT_EQUAL(Color::Gray4, c.color());
  TEST_ASSERT_EQUAL(Direction::Vertical, c.direction());
  TEST_ASSERT_EQUAL_UINT32(3, c.tileCount());
  TEST_ASSERT_EQUAL_UINT16(2, c.pageCount());
  TEST_ASSERT_EQUAL_UINT32(38400, c.screenBytes());
  sp.color = Color::Pal8;
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(build(sp), fs, f, c));
  TEST_ASSERT_EQUAL(Color::Pal8, c.color());
  TEST_ASSERT_EQUAL_UINT32(512 + 76800, c.screenBytes());
}

static void test_open_rejects_bad_header() {
  const std::string ok = build(Spec{});
  std::string s = ok;
  s[3] = 'X';
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));  // magic
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(ok.substr(0, 31)));  // cabeçalho incompleto
  s = ok;
  s[4] = 2;
  TEST_ASSERT_EQUAL(Status::Unsupported, openStatus(s));  // versão
  s = ok;
  s[5] = 2;
  TEST_ASSERT_EQUAL(Status::Unsupported, openStatus(s));  // cor
  s = ok;
  s[6] = 3;
  TEST_ASSERT_EQUAL(Status::Unsupported, openStatus(s));  // sentido
  s = ok;
  put16(s, 8, 240);
  put16(s, 10, 320);
  TEST_ASSERT_EQUAL(Status::Unsupported, openStatus(s));  // em pé: só deitado na v1
  s = ok;
  put32(s, 12, 0);
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));  // sem pedaços
  s = ok;
  put32(s, 12, kMaxTiles + 1);
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));
  s = ok;
  put16(s, 16, 0);
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));  // sem páginas
}

static void test_open_rejects_tables_outside_file() {
  const std::string ok = build(Spec{});
  std::string s = ok;
  put32(s, 20, uint32_t(ok.size()) - 16 * 3 + 1);  // a tabela de pedaços passa 1 byte do fim
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));
  s = ok;
  put32(s, 20, 0xFFFFFFF0u);  // deslocamento + tamanho dá a volta no u32
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));
  s = ok;
  put32(s, 24, uint32_t(ok.size()) - 4 * 2 + 1);
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));
  s = ok;
  put32(s, 12, 20000);  // contagem dentro do teto, mas a tabela (320 KB) não cabe no arquivo
  TEST_ASSERT_EQUAL(Status::Corrupt, openStatus(s));
}

static void test_tile_overview_and_screen_round_trip() {
  store::MemFileSystem fs;
  std::unique_ptr<store::File> f;
  ComicFile c;
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(build(Spec{}), fs, f, c));
  ScreenRef s{};
  std::vector<uint8_t> buf(c.screenBytes());
  TEST_ASSERT_EQUAL(Status::Ok, c.tile(1, s));
  TEST_ASSERT_EQUAL_UINT16(0, s.page);
  TEST_ASSERT_EQUAL_UINT16(110, s.highlight.x);
  TEST_ASSERT_EQUAL_UINT16(80, s.highlight.h);
  TEST_ASSERT_EQUAL(Status::Ok, c.readScreen(s, buf.data()));
  TEST_ASSERT_EQUAL_HEX8(0x11, buf.front());  // tela 1 = pedaço 1
  TEST_ASSERT_EQUAL_HEX8(0x11, buf.back());

  // Tocar e segurar no pedaço 2: página 1 inteira (tela 3 + 1 = 4), realce = o pedaço.
  TEST_ASSERT_EQUAL(Status::Ok, c.overview(2, s));
  TEST_ASSERT_EQUAL_UINT16(1, s.page);
  TEST_ASSERT_EQUAL_UINT16(320, s.highlight.w);
  TEST_ASSERT_EQUAL(Status::Ok, c.readScreen(s, buf.data()));
  TEST_ASSERT_EQUAL_HEX8(0x14, buf.front());
  TEST_ASSERT_EQUAL_HEX8(0x14, buf.back());

  TEST_ASSERT_EQUAL(Status::NotFound, c.tile(3, s));
  TEST_ASSERT_EQUAL(Status::NotFound, c.overview(3, s));
}

static void test_tile_record_validation() {
  const std::string ok = build(Spec{});
  const size_t rec = kTilesAt + 16;  // registro do pedaço 1
  auto tileStatus = [](const std::string& bytes, bool overview) {
    store::MemFileSystem fs;
    std::unique_ptr<store::File> f;
    ComicFile c;
    TEST_ASSERT_EQUAL(Status::Ok, openBytes(bytes, fs, f, c));
    ScreenRef s{};
    TEST_ASSERT_EQUAL(Status::Ok, c.tile(0, s));  // o pedaço 0 continua bom
    return overview ? c.overview(1, s) : c.tile(1, s);
  };
  std::string s = ok;
  put32(s, rec, uint32_t(ok.size()) - kGray4Bytes + 1);  // tela passa 1 byte do fim
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, false));
  s = ok;
  put32(s, rec, 0xFFFFFFFFu);
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, false));
  s = ok;
  put16(s, rec + 4, 2);  // página inexistente
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, false));
  s = ok;
  put16(s, rec + 8, 221);  // x + w = 321
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, false));
  s = ok;
  put16(s, rec + 10, 161);  // y + h = 241
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, false));
  s = ok;
  put16(s, rec + 12, 0xFFFF);  // x + w dá a volta no u16
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, false));
  s = ok;
  put32(s, kTilesAt + 16 * 3, uint32_t(ok.size()) - kGray4Bytes + 1);  // visão geral da página 0 fora
  TEST_ASSERT_EQUAL(Status::Corrupt, tileStatus(s, true));
}

// Pixel x de uma linha, como bytes na memória (o painel recebe o 1º byte primeiro).
static void assertPanelBytes(const uint16_t* row, int x, uint8_t first, uint8_t second) {
  const auto* b = reinterpret_cast<const uint8_t*>(row + x);
  TEST_ASSERT_EQUAL_HEX8(first, b[0]);
  TEST_ASSERT_EQUAL_HEX8(second, b[1]);
}

static void test_gray4_row() {
  std::vector<uint8_t> screen(kGray4Bytes, 0x00);
  uint8_t* row7 = &screen[7 * kScreenW / 2];
  row7[0] = 0x0F;  // x=0 nível 0 (preto), x=1 nível 15 (branco)
  row7[1] = 0x80;  // x=2 nível 8 = cinza 136 = RGB565 0x8C51
  row7[159] = 0xF0;  // x=318 branco, x=319 preto
  uint16_t out[kScreenW];
  screenRow(Color::Gray4, screen.data(), 7, out);
  assertPanelBytes(out, 0, 0x00, 0x00);
  assertPanelBytes(out, 1, 0xFF, 0xFF);
  assertPanelBytes(out, 2, 0x8C, 0x51);
  assertPanelBytes(out, 3, 0x00, 0x00);
  assertPanelBytes(out, 318, 0xFF, 0xFF);
  assertPanelBytes(out, 319, 0x00, 0x00);
}

static void test_pal8_row() {
  std::vector<uint8_t> screen(kPal8Bytes, 0x00);
  screen[2 * 7] = 0x00;  // paleta[7] = 0xF800 (vermelho), u16 LE
  screen[2 * 7 + 1] = 0xF8;
  screen[2 * 255] = 0x1F;  // paleta[255] = 0x001F (azul)
  screen[2 * 255 + 1] = 0x00;
  uint8_t* row239 = &screen[kPaletteBytes + 239 * kScreenW];
  row239[0] = 7;
  row239[319] = 255;
  uint16_t out[kScreenW];
  screenRow(Color::Pal8, screen.data(), 239, out);
  assertPanelBytes(out, 0, 0xF8, 0x00);
  assertPanelBytes(out, 1, 0x00, 0x00);  // índice 0 = paleta[0] = preto
  assertPanelBytes(out, 319, 0x00, 0x1F);
}

static void test_tap_follows_reading_direction() {
  // Mangá: o terço esquerdo avança, o direito volta.
  TEST_ASSERT_EQUAL(TapZone::Next, tapAction(Direction::Rtl, TapZone::Prev));
  TEST_ASSERT_EQUAL(TapZone::Prev, tapAction(Direction::Rtl, TapZone::Next));
  TEST_ASSERT_EQUAL(TapZone::Menu, tapAction(Direction::Rtl, TapZone::Menu));
  for (Direction d : {Direction::Ltr, Direction::Vertical}) {
    TEST_ASSERT_EQUAL(TapZone::Prev, tapAction(d, TapZone::Prev));
    TEST_ASSERT_EQUAL(TapZone::Next, tapAction(d, TapZone::Next));
    TEST_ASSERT_EQUAL(TapZone::Menu, tapAction(d, TapZone::Menu));
  }
}

static void test_step_clamps_at_ends() {
  uint32_t t = 0;
  TEST_ASSERT_EQUAL(Status::End, stepTile(t, false, 3));
  TEST_ASSERT_EQUAL_UINT32(0, t);
  TEST_ASSERT_EQUAL(Status::Ok, stepTile(t, true, 3));
  TEST_ASSERT_EQUAL(Status::Ok, stepTile(t, true, 3));
  TEST_ASSERT_EQUAL_UINT32(2, t);
  TEST_ASSERT_EQUAL(Status::End, stepTile(t, true, 3));
  TEST_ASSERT_EQUAL_UINT32(2, t);
  TEST_ASSERT_EQUAL(Status::Ok, stepTile(t, false, 3));
  TEST_ASSERT_EQUAL_UINT32(1, t);
}

static void test_permille() {
  TEST_ASSERT_EQUAL_UINT16(0, tilePermille(0, 5));
  TEST_ASSERT_EQUAL_UINT16(500, tilePermille(2, 5));
  TEST_ASSERT_EQUAL_UINT16(1000, tilePermille(4, 5));
  TEST_ASSERT_EQUAL_UINT16(999, tilePermille(1998, 2000));  // 1000 só no último
  TEST_ASSERT_EQUAL_UINT16(1000, tilePermille(0, 1));       // um pedaço só: já é o fim
}

static void test_thumb() {
  const std::string ok = build(Spec{});
  store::MemFileSystem fs;
  std::unique_ptr<store::File> f;
  ComicFile c;
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(ok, fs, f, c));
  uint16_t buf[26 * 34];
  uint16_t w = 0, h = 0;
  TEST_ASSERT_EQUAL(Status::Ok, c.readThumb(buf, 26, 34, w, h));
  TEST_ASSERT_EQUAL_UINT16(2, w);
  TEST_ASSERT_EQUAL_UINT16(3, h);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kThumbPx, reinterpret_cast<const uint8_t*>(buf), sizeof kThumbPx);
  TEST_ASSERT_EQUAL(Status::Corrupt, c.readThumb(buf, 26, 2, w, h));  // maior que o espaço do chamador

  Spec none;
  none.thumb = false;
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(build(none), fs, f, c));
  TEST_ASSERT_EQUAL(Status::NotFound, c.readThumb(buf, 26, 34, w, h));

  const uint32_t thumbAt = kTilesAt + 16 * 3 + 4 * 2;
  std::string s = ok;
  s[thumbAt] = 'X';
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(s, fs, f, c));
  TEST_ASSERT_EQUAL(Status::Corrupt, c.readThumb(buf, 26, 34, w, h));  // magic
  s = ok;
  put32(s, 28, uint32_t(ok.size()) - 7);  // cabeçalho do bloco passa do fim
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(s, fs, f, c));
  TEST_ASSERT_EQUAL(Status::Corrupt, c.readThumb(buf, 26, 34, w, h));
  s = ok;
  put16(s, thumbAt + 4, 0);
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(s, fs, f, c));
  TEST_ASSERT_EQUAL(Status::Corrupt, c.readThumb(buf, 26, 34, w, h));  // largura 0
  s = ok.substr(0, thumbAt + 8 + 11);  // pixels cortados (as tabelas ainda cabem: open aceita)
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(s, fs, f, c));
  TEST_ASSERT_EQUAL(Status::Corrupt, c.readThumb(buf, 26, 34, w, h));
}

// Página inteira como mapa (issue #56): pular de página e achar o pedaço tocado.
static void test_page_step_and_tile_at() {
  Spec sp;
  sp.tiles = {{0, {10, 20, 100, 80}}, {0, {0, 0, 320, 240}}, {0, {200, 150, 40, 40}}, {1, {0, 0, 320, 240}},
              {2, {5, 5, 50, 50}}, {2, {60, 5, 50, 50}}};
  sp.pages = 3;
  store::MemFileSystem fs;
  std::unique_ptr<store::File> f;
  ComicFile c;
  TEST_ASSERT_EQUAL(Status::Ok, openBytes(build(sp), fs, f, c));
  uint32_t t = 1;
  TEST_ASSERT_EQUAL(Status::Ok, c.pageStep(t, true));
  TEST_ASSERT_EQUAL_UINT32(3, t);
  TEST_ASSERT_EQUAL(Status::Ok, c.pageStep(t, true));
  TEST_ASSERT_EQUAL_UINT32(4, t);  // 1º pedaço da página seguinte
  TEST_ASSERT_EQUAL(Status::End, c.pageStep(t, true));
  TEST_ASSERT_EQUAL_UINT32(4, t);  // nas pontas não muda
  t = 5;
  TEST_ASSERT_EQUAL(Status::Ok, c.pageStep(t, false));
  TEST_ASSERT_EQUAL_UINT32(3, t);
  TEST_ASSERT_EQUAL(Status::Ok, c.pageStep(t, false));
  TEST_ASSERT_EQUAL_UINT32(0, t);  // 1º pedaço da anterior, não o último
  TEST_ASSERT_EQUAL(Status::End, c.pageStep(t, false));

  uint32_t hit = 99;
  TEST_ASSERT_EQUAL(Status::Ok, c.tileAt(2, 50, 50, hit));
  TEST_ASSERT_EQUAL_UINT32(0, hit);  // o menor realce que contém o ponto
  TEST_ASSERT_EQUAL(Status::Ok, c.tileAt(0, 210, 160, hit));
  TEST_ASSERT_EQUAL_UINT32(2, hit);
  TEST_ASSERT_EQUAL(Status::Ok, c.tileAt(0, 300, 10, hit));
  TEST_ASSERT_EQUAL_UINT32(1, hit);
  TEST_ASSERT_EQUAL(Status::Ok, c.tileAt(5, 70, 10, hit));
  TEST_ASSERT_EQUAL_UINT32(5, hit);  // só a página do pedaço dado
  TEST_ASSERT_EQUAL(Status::NotFound, c.tileAt(4, 200, 200, hit));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_open_valid);
  RUN_TEST(test_open_rejects_bad_header);
  RUN_TEST(test_open_rejects_tables_outside_file);
  RUN_TEST(test_tile_overview_and_screen_round_trip);
  RUN_TEST(test_tile_record_validation);
  RUN_TEST(test_gray4_row);
  RUN_TEST(test_pal8_row);
  RUN_TEST(test_tap_follows_reading_direction);
  RUN_TEST(test_step_clamps_at_ends);
  RUN_TEST(test_permille);
  RUN_TEST(test_thumb);
  RUN_TEST(test_page_step_and_tile_at);
  return UNITY_END();
}
