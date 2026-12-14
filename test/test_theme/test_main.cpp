// test_theme — temas da fase 2b: temas embutidos, cores, theme.txt, cores de leitura e imagens do SD.
#include <unity.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include "store/MemFileSystem.h"
#include "theme/Backdrop.h"
#include "theme/Theme.h"

using cyd::Status;
using cyd::store::MemFileSystem;
using cyd::store::OpenMode;
using cyd::store::ReadingColors;
using namespace cyd::theme;

void setUp() {}
void tearDown() {}

#define ASSERT_STATUS(e, a) TEST_ASSERT_EQUAL(static_cast<int>(e), static_cast<int>(a))

static int lum(uint16_t c) {
  const int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
  return (r * 299 + g * 587 + b * 114) / 1000;
}

static void test_builtins_are_the_seven_themes_in_order() {
  const char* ids[] = {"classico", "aero-ceu", "aero-fruta", "aqua", "metro", "aero-noite", "natal"};
  TEST_ASSERT_EQUAL_UINT32(7, builtinCount());
  for (size_t i = 0; i < 7; ++i) {
    TEST_ASSERT_EQUAL_STRING(ids[i], builtin(i).id);
    TEST_ASSERT_EQUAL_INT(int(i), findBuiltin(ids[i]));
    TEST_ASSERT_TRUE(std::strlen(builtin(i).name) > 0);
    TEST_ASSERT_TRUE(builtin(i).radius <= 12);
    TEST_ASSERT_TRUE(builtin(i).reading != ReadingColors::Theme);  // sugestão sempre concreta
    const Palette& p = builtin(i).pal;  // texto legível no fundo, nos cartões e nos botões
    TEST_ASSERT_TRUE(std::abs(lum(p.fg) - lum(p.bg)) > 110);
    TEST_ASSERT_TRUE(std::abs(lum(p.fg) - lum(p.panel)) > 110);
    TEST_ASSERT_TRUE(std::abs(lum(p.fg) - lum(p.rowAlt)) > 110);
    TEST_ASSERT_TRUE(std::abs(lum(p.headerFg) - lum(mix565(p.headerTop, p.headerBottom, 128))) > 90);
    TEST_ASSERT_TRUE(std::abs(lum(p.buttonFg) - lum(mix565(p.button, p.buttonBottom, 160))) > 90);
  }
  TEST_ASSERT_EQUAL_INT(-1, findBuiltin("aero"));
  TEST_ASSERT_EQUAL_STRING("classico", builtinOrDefault("nao-existe").id);
  TEST_ASSERT_EQUAL_STRING("Natal", builtinOrDefault("natal").name);
}

static void test_classic_keeps_the_02_colors() {
  // O clássico reproduz as cores da 0.2.0 (src/ui/Widgets.h antigo), para quem não mudar nada.
  const Palette& p = builtin(0).pal;
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, p.bg);
  TEST_ASSERT_EQUAL_HEX16(0x0000, p.fg);
  TEST_ASSERT_EQUAL_HEX16(rgb565(0x747674), p.muted);  // 0x7B7D7B dava 4,1:1 no branco (issue #41)
  TEST_ASSERT_EQUAL_HEX16(0x2945, p.headerTop);
  TEST_ASSERT_EQUAL_HEX16(0xC618, p.line);
}

static void test_parse_color_and_rgb565() {
  uint16_t c;
  TEST_ASSERT_TRUE(parseColor("#FF0000", c));
  TEST_ASSERT_EQUAL_HEX16(0xF800, c);
  TEST_ASSERT_TRUE(parseColor("00ff00", c));
  TEST_ASSERT_EQUAL_HEX16(0x07E0, c);
  TEST_ASSERT_TRUE(parseColor("#0000Ff", c));
  TEST_ASSERT_EQUAL_HEX16(0x001F, c);
  TEST_ASSERT_FALSE(parseColor("#FFF", c));
  TEST_ASSERT_FALSE(parseColor("#GG0000", c));
  TEST_ASSERT_FALSE(parseColor("", c));
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, rgb565(0xFFFFFF));
}

static void test_mix565_endpoints_and_middle() {
  TEST_ASSERT_EQUAL_HEX16(0xF800, mix565(0xF800, 0x001F, 0));
  TEST_ASSERT_EQUAL_HEX16(0x001F, mix565(0xF800, 0x001F, 255));
  const uint16_t m = mix565(0x0000, 0xFFFF, 128);
  TEST_ASSERT_TRUE((m >> 11) >= 15 && (m >> 11) <= 16);
}

static void test_contrast565() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 21.f, contrast565(0x0000, 0xFFFF));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.f, contrast565(0x1234, 0x1234));
  TEST_ASSERT_EQUAL_FLOAT(contrast565(0xF800, 0xFFFF), contrast565(0xFFFF, 0xF800));
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.88f, contrast565(rgb565(0x1BA1E2), 0xFFFF));  // o ciano do Metro no branco
}

static void test_builtin_text_pairs_reach_4_5() {
  // Issue #41: título (barras chapadas), coleções, rótulo da seleção e o destaque como texto (legibleOn).
  for (size_t i = 0; i < builtinCount(); ++i) {
    const ThemeSpec& t = builtin(i);
    const Palette& p = t.pal;
    if (p.headerTop == p.headerBottom) TEST_ASSERT_TRUE(contrast565(p.headerFg, p.headerTop) >= 4.5f);
    TEST_ASSERT_TRUE(contrast565(p.collection, p.panel) >= 4.5f);
    TEST_ASSERT_TRUE(contrast565(p.collection, p.rowAlt) >= 4.5f);
    const uint16_t selFg = lum(p.selection) > 150 ? 0x0000 : 0xFFFF;  // ui::contrastOn (Widgets.cpp)
    TEST_ASSERT_TRUE(contrast565(selFg, p.selection) >= 4.5f);
    TEST_ASSERT_TRUE(contrast565(p.muted, p.bg) >= 4.5f);  // texto secundário (autor, dicas)
    TEST_ASSERT_TRUE(contrast565(p.muted, p.panel) >= 4.5f);
    TEST_ASSERT_TRUE(contrast565(p.muted, p.rowAlt) >= 4.5f);
    const uint16_t a = legibleOn(p.accent, p);
    TEST_ASSERT_TRUE(contrast565(a, p.bg) >= 4.5f);
    TEST_ASSERT_TRUE(contrast565(a, p.panel) >= 4.5f);
    TEST_ASSERT_TRUE(contrast565(a, p.rowAlt) >= 4.5f);
  }
  // Destaque que já é legível fica como está (Aqua, Aero Noite).
  for (const char* id : {"aqua", "aero-noite"}) {
    const Palette& q = builtinOrDefault(id).pal;
    TEST_ASSERT_EQUAL_HEX16(q.accent, legibleOn(q.accent, q));
  }
}

static void test_legible_on_follows_custom_themes() {
  // theme.txt do cartão: amarelo no tema claro escurece; azul-escuro no tema escuro clareia.
  ThemeSpec t = builtin(0);
  std::string txt = "cor.destaque=#FFFF00\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  uint16_t a = legibleOn(t.pal.accent, t.pal);
  TEST_ASSERT_TRUE(contrast565(a, t.pal.panel) >= 4.5f);
  TEST_ASSERT_TRUE(lum(a) < lum(t.pal.accent));
  ThemeSpec n = builtin(0);
  txt = "base=aero-noite\ncor.destaque=#202060\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), n));
  a = legibleOn(n.pal.accent, n.pal);
  TEST_ASSERT_TRUE(contrast565(a, n.pal.bg) >= 4.5f && contrast565(a, n.pal.rowAlt) >= 4.5f);
  TEST_ASSERT_TRUE(lum(a) > lum(n.pal.accent));
}

static void test_theme_txt_overrides_colors_styles_and_name() {
  ThemeSpec t = builtin(0);
  const std::string txt =
      "# meu tema\n"
      "nome=Meu Natal\n"
      "cor.fundo=#102030\n"
      "cor.titulo_topo=FF0000\n"
      "estilo.titulo=vidro\n"
      "estilo.botao=pilula\n"
      "estilo.enfeite=neve\n"
      "estilo.cantos=12\n"
      "leitura.cores=escuro\n"
      "chave.desconhecida=1\n"
      "cor.texto=#ZZZZZZ\n";  // inválida: mantém
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL_STRING("Meu Natal", t.name);
  TEST_ASSERT_EQUAL_STRING("classico", t.id);  // o id é da pasta, o theme.txt não muda
  TEST_ASSERT_EQUAL_HEX16(rgb565(0x102030), t.pal.bg);
  TEST_ASSERT_EQUAL_HEX16(0xF800, t.pal.headerTop);
  TEST_ASSERT_EQUAL_HEX16(builtin(0).pal.fg, t.pal.fg);
  TEST_ASSERT_EQUAL(static_cast<int>(TitleStyle::Glass), static_cast<int>(t.title));
  TEST_ASSERT_EQUAL(static_cast<int>(ButtonStyle::Pill), static_cast<int>(t.button));
  TEST_ASSERT_EQUAL(static_cast<int>(Ornament::Snow), static_cast<int>(t.ornament));
  TEST_ASSERT_EQUAL_UINT8(12, t.radius);
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Dark), static_cast<int>(t.reading));
}

static void test_theme_txt_base_only_first_and_invalid_values() {
  ThemeSpec t = builtin(0);
  const std::string txt = "base=aero-noite\ncor.destaque=#00FF00\nbase=natal\nestilo.cantos=13\nestilo.titulo=turbo\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL_HEX16(builtin(5).pal.bg, t.pal.bg);   // partiu do aero-noite
  TEST_ASSERT_EQUAL_HEX16(0x07E0, t.pal.accent);          // e mudou o destaque
  TEST_ASSERT_EQUAL_STRING("classico", t.id);              // identidade da pasta mantida
  TEST_ASSERT_EQUAL_UINT8(builtin(5).radius, t.radius);    // 13 fora da faixa
  TEST_ASSERT_EQUAL(static_cast<int>(builtin(5).title), static_cast<int>(t.title));
  TEST_ASSERT_EQUAL(static_cast<int>(Backdrop::City), static_cast<int>(t.backdrop));
  ThemeSpec u = builtin(1);
  const std::string junk = "isto nao e um tema\n\x01\x02";
  ASSERT_STATUS(Status::Corrupt, applyThemeTxt(junk.data(), junk.size(), u));
  TEST_ASSERT_EQUAL_HEX16(builtin(1).pal.bg, u.pal.bg);
}

static void test_new_style_keys_in_theme_txt() {
  ThemeSpec t = builtin(0);
  const std::string txt = "estilo.fundo=praia\nestilo.botao=gel\nestilo.enfeite=nuvens\nestilo.titulo=listras\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL(static_cast<int>(Backdrop::Beach), static_cast<int>(t.backdrop));
  TEST_ASSERT_EQUAL(static_cast<int>(ButtonStyle::Gel), static_cast<int>(t.button));
  TEST_ASSERT_EQUAL(static_cast<int>(Ornament::Clouds), static_cast<int>(t.ornament));
  TEST_ASSERT_EQUAL(static_cast<int>(TitleStyle::Mac), static_cast<int>(t.title));
  const std::string bad = "estilo.fundo=lava\n";
  ASSERT_STATUS(Status::Corrupt, applyThemeTxt(bad.data(), bad.size(), t));
  TEST_ASSERT_EQUAL(static_cast<int>(Backdrop::Beach), static_cast<int>(t.backdrop));
}

static void test_panel_style_key() {
  // Issue #52: estilo.painel = liso (padrão, o desenho de sempre) ou vidro; valor desconhecido não muda nada.
  for (size_t i = 0; i < builtinCount(); ++i)
    TEST_ASSERT_EQUAL(static_cast<int>(PanelStyle::Flat), static_cast<int>(builtin(i).panel));
  ThemeSpec t = builtin(0);
  std::string txt = "estilo.painel=vidro\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL(static_cast<int>(PanelStyle::Glass), static_cast<int>(t.panel));
  txt = "estilo.painel=fosco\n";
  ASSERT_STATUS(Status::Corrupt, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL(static_cast<int>(PanelStyle::Glass), static_cast<int>(t.panel));
  txt = "estilo.painel=liso\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL(static_cast<int>(PanelStyle::Flat), static_cast<int>(t.panel));
}

static void test_glass_shine_keeps_text_legible() {
  // Issue #52: o reflexo do vidro clareia a metade de cima do cartão sem tirar o texto (principal, secundário,
  // coleção, destaque) de 4,5:1; a metade de baixo é a cor do painel, já coberta pelo teste dos pares.
  for (size_t i = 0; i < builtinCount(); ++i) {
    const Palette& p = builtin(i).pal;
    const uint16_t inks[4] = {p.fg, p.muted, p.collection, legibleOn(p.accent, p)};
    for (uint16_t fill : {p.panel, p.rowAlt}) {
      const uint16_t s = glassShine(fill, p);
      TEST_ASSERT_TRUE(lum(s) >= lum(fill));
      for (uint16_t c : inks) TEST_ASSERT_TRUE(contrast565(c, s) >= 4.5f);
    }
  }
  // Painel tingido com texto escuro: reflexo bem visível. Painel escuro com texto claro: discreto e legível.
  ThemeSpec t = builtin(0);
  const std::string txt = "cor.painel=#9CC8EA\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_TRUE(lum(glassShine(t.pal.panel, t.pal)) - lum(t.pal.panel) >= 20);
  const Palette& night = builtinOrDefault("aero-noite").pal;
  const uint16_t s = glassShine(night.panel, night);
  TEST_ASSERT_TRUE(lum(s) > lum(night.panel));
  TEST_ASSERT_TRUE(contrast565(night.muted, s) >= 4.5f);
  // Par que o tema já deixou abaixo de 4,5 (secundária fraca num painel escuro): o reflexo não o piora.
  ThemeSpec d = builtin(0);
  const std::string weak =
      "cor.painel=#30343A\ncor.lista_alternada=#30343A\ncor.texto=#FFFFFF\ncor.secundaria=#6A707A\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(weak.data(), weak.size(), d));
  const float before = contrast565(d.pal.muted, d.pal.panel);
  TEST_ASSERT_TRUE(before < 4.5f);
  TEST_ASSERT_TRUE(contrast565(d.pal.muted, glassShine(d.pal.panel, d.pal)) >= before);
}

static void test_removed_and_legacy_ids_lead_to_the_replacement() {
  // Temas removidos na #34 e ids até a 0.7.x (#32): a escolha salva e o base= continuam valendo.
  const char* olds[] = {"grafite", "macos", "plano", "win10", "vidro", "win7", "vidro-escuro", "vista", "noturno"};
  const char* nows[] = {"aqua", "aqua", "metro", "metro", "aero-ceu", "aero-ceu", "aero-noite", "aero-noite",
                        "aero-noite"};
  for (size_t i = 0; i < 9; ++i) {
    TEST_ASSERT_EQUAL_INT(findBuiltin(nows[i]), findBuiltin(olds[i]));
    TEST_ASSERT_EQUAL_STRING(nows[i], builtinOrDefault(olds[i]).id);
  }
  ThemeSpec t = builtin(0);
  std::string txt = "base=win7\n";
  ASSERT_STATUS(Status::Ok, applyThemeTxt(txt.data(), txt.size(), t));
  TEST_ASSERT_EQUAL_HEX16(builtinOrDefault("aero-ceu").pal.bg, t.pal.bg);
  TEST_ASSERT_EQUAL_STRING("classico", t.id);  // a pasta continua sendo a identidade
  const char* titles[][2] = {{"circulos", "mac"}, {"filete", "win10"}};
  for (const auto& p : titles) {
    ThemeSpec a = builtin(0), b = builtin(0);
    const std::string ta = std::string("estilo.titulo=") + p[0] + "\n";
    const std::string tb = std::string("estilo.titulo=") + p[1] + "\n";
    ASSERT_STATUS(Status::Ok, applyThemeTxt(ta.data(), ta.size(), a));
    ASSERT_STATUS(Status::Ok, applyThemeTxt(tb.data(), tb.size(), b));
    TEST_ASSERT_EQUAL(static_cast<int>(a.title), static_cast<int>(b.title));
    TEST_ASSERT_TRUE(a.title != TitleStyle::Flat);
  }
}

static void test_backdrop_is_a_pure_function_of_xy() {
  // Redesenhar um pedaço (qualquer x0, largura) dá os mesmos pixels da linha inteira.
  const Backdrop all[] = {Backdrop::None,   Backdrop::Snow,  Backdrop::Water, Backdrop::Citrus,
                          Backdrop::Vector, Backdrop::Beach, Backdrop::City};
  const Palette& p = builtinOrDefault("natal").pal;
  uint16_t full[240], part[240];
  for (Backdrop b : all)
    for (int16_t y = 36; y < 276; y += 7) {
      backdropRow(b, p, 0, y, 240, full);
      backdropRow(b, p, 37, y, 101, part);
      TEST_ASSERT_EQUAL_HEX16_ARRAY(full + 37, part, 101);
    }
}

static void test_backdrops_draw_their_signature() {
  const Palette& p = builtin(0).pal;
  uint16_t row[240];
  // Aero Céu: água clara no topo, funda embaixo.
  backdropRow(Backdrop::Water, p, 0, 40, 240, row);
  const int shallow = lum(row[120]);
  backdropRow(Backdrop::Water, p, 0, 270, 240, row);
  TEST_ASSERT_TRUE(shallow - lum(row[120]) > 60);
  // Aero Noite: prédios quase pretos na base, céu escuro no topo.
  backdropRow(Backdrop::City, p, 0, 275, 240, row);
  int dark = 0;
  for (uint16_t c : row) dark += lum(c) < 30;
  TEST_ASSERT_TRUE(dark > 150);
  // Aqua: areia clara na base; Aero Fruta: a casca da laranja no canto.
  backdropRow(Backdrop::Beach, p, 0, 270, 240, row);
  TEST_ASSERT_TRUE(lum(row[120]) > 180);
  backdropRow(Backdrop::Citrus, p, 0, 200, 240, row);
  const uint16_t c = row[191];  // na casca: centro (250, 300), raio 116 -> x = 250 - sqrt(116^2 - 100^2)
  TEST_ASSERT_TRUE((c >> 11) > 25 && (c & 31) < 12);
  // Clássico (nenhum): a cor de fundo.
  backdropRow(Backdrop::None, p, 0, 100, 240, row);
  TEST_ASSERT_EQUAL_HEX16(p.bg, row[0]);
}

static void test_backdrop_objects_stay_below_the_first_cards() {
  // Issue #41: anéis (Metro) e lua (Aero Noite) embaixo; na fresta entre os 1os cartões não sobra fiapo.
  uint16_t row[240];
  const Palette& metro = builtinOrDefault("metro").pal;
  for (int16_t y = 72; y < 80; ++y) {
    backdropRow(Backdrop::Vector, metro, 0, y, 240, row);
    for (int x = 0; x < 240; ++x) TEST_ASSERT_EQUAL_HEX16(metro.bg, row[x]);
  }
  backdropRow(Backdrop::Vector, metro, 0, 216, 240, row);
  TEST_ASSERT_EQUAL_HEX16(rgb565(0xAA00FF), row[206 + 16]);  // 2º anel, na altura do centro
  const Palette& night = builtinOrDefault("aero-noite").pal;
  backdropRow(Backdrop::City, night, 0, 76, 240, row);
  TEST_ASSERT_TRUE(lum(row[200]) < 120);  // céu, não a lua
  backdropRow(Backdrop::City, night, 0, 216, 240, row);
  TEST_ASSERT_EQUAL_HEX16(rgb565(0xF2F8FF), row[200]);
}

static void test_reading_palette_follows_choice_or_theme() {
  const ThemeSpec& classic = builtin(0);
  const ThemeSpec& night = builtin(5);
  const ThemeSpec& xmas = builtin(6);
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, readingPalette(ReadingColors::Theme, classic).bg);
  TEST_ASSERT_EQUAL_HEX16(0x0000, readingPalette(ReadingColors::Theme, classic).fg);
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Dark),
                    static_cast<int>(effectiveReading(ReadingColors::Theme, night)));
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Sepia),
                    static_cast<int>(effectiveReading(ReadingColors::Theme, xmas)));
  // A escolha do usuário vence a sugestão do tema.
  TEST_ASSERT_EQUAL(static_cast<int>(ReadingColors::Light),
                    static_cast<int>(effectiveReading(ReadingColors::Light, night)));
  const ReadingPalette d = readingPalette(ReadingColors::Dark, classic);
  TEST_ASSERT_TRUE(d.bg < 0x4000 && d.fg > 0xC000);
  const ReadingPalette s = readingPalette(ReadingColors::Sepia, classic);
  TEST_ASSERT_TRUE(s.bg != 0xFFFF && s.bg != d.bg);
}

static std::string bmpHeader(int32_t w, int32_t h, uint16_t bpp, uint32_t comp) {
  std::string b(54, '\0');
  b[0] = 'B';
  b[1] = 'M';
  auto put32 = [&](size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[o + i] = char((v >> (8 * i)) & 0xFF);
  };
  put32(10, 54);
  put32(14, 40);
  put32(18, uint32_t(w));
  put32(22, uint32_t(h));
  b[26] = 1;
  b[28] = char(bpp & 0xFF);
  put32(30, comp);
  return b;
}

static std::string jpegWith(uint8_t sof, uint16_t w, uint16_t h, bool exif) {
  std::string j = "\xFF\xD8";
  if (exif) {
    j += "\xFF\xE1";
    j += char(0x01);
    j += char(0x02);  // segmento de 258 bytes (inclui os 2 do tamanho)
    j += std::string(256, 'x');
  }
  j += "\xFF";
  j += char(sof);
  j += char(0x00);
  j += char(0x11);
  j += char(8);
  j += char(h >> 8);
  j += char(h & 0xFF);
  j += char(w >> 8);
  j += char(w & 0xFF);
  j += std::string(12, '\0');
  j += "\xFF\xD9";
  return j;
}

static Status infoOf(MemFileSystem& fs, const char* path, ImageFormat f, uint16_t& w, uint16_t& h) {
  auto file = fs.open(path, OpenMode::Read);
  TEST_ASSERT_NOT_NULL(file.get());
  return imageInfo(*file, f, w, h);
}

static void test_image_info_bmp() {
  MemFileSystem fs;
  fs.put("/a.bmp", bmpHeader(240, -320, 24, 0) + std::string(64, '\0'));
  fs.put("/b.bmp", bmpHeader(24, 24, 16, 3));
  fs.put("/c.bmp", bmpHeader(24, 24, 24, 4));  // JPEG dentro do BMP: não suportado
  fs.put("/d.bmp", "BMcurto");
  uint16_t w = 0, h = 0;
  ASSERT_STATUS(Status::Ok, infoOf(fs, "/a.bmp", ImageFormat::Bmp, w, h));
  TEST_ASSERT_EQUAL_UINT16(240, w);
  TEST_ASSERT_EQUAL_UINT16(320, h);  // altura negativa = de cima para baixo
  ASSERT_STATUS(Status::Ok, infoOf(fs, "/b.bmp", ImageFormat::Bmp, w, h));
  ASSERT_STATUS(Status::Unsupported, infoOf(fs, "/c.bmp", ImageFormat::Bmp, w, h));
  ASSERT_STATUS(Status::Corrupt, infoOf(fs, "/d.bmp", ImageFormat::Bmp, w, h));
}

static void test_image_info_jpeg_baseline_progressive_and_garbage() {
  MemFileSystem fs;
  fs.put("/a.jpg", jpegWith(0xC0, 240, 36, true));
  fs.put("/p.jpg", jpegWith(0xC2, 240, 36, false));
  fs.put("/x.jpg", "nao e jpeg");
  uint16_t w = 0, h = 0;
  ASSERT_STATUS(Status::Ok, infoOf(fs, "/a.jpg", ImageFormat::Jpeg, w, h));
  TEST_ASSERT_EQUAL_UINT16(240, w);
  TEST_ASSERT_EQUAL_UINT16(36, h);
  ASSERT_STATUS(Status::Unsupported, infoOf(fs, "/p.jpg", ImageFormat::Jpeg, w, h));
  ASSERT_STATUS(Status::Corrupt, infoOf(fs, "/x.jpg", ImageFormat::Jpeg, w, h));
}

static void test_image_slot_limits() {
  TEST_ASSERT_TRUE(imageFits(ImageSlot::Background, 240, 320, 200000));
  TEST_ASSERT_FALSE(imageFits(ImageSlot::Background, 241, 320, 1000));     // largura demais
  TEST_ASSERT_FALSE(imageFits(ImageSlot::Background, 240, 320, 300000));   // arquivo grande demais
  TEST_ASSERT_TRUE(imageFits(ImageSlot::Header, 240, 36, 5000));
  TEST_ASSERT_FALSE(imageFits(ImageSlot::Header, 240, 41, 5000));
  TEST_ASSERT_TRUE(imageFits(ImageSlot::BookIcon, 24, 24, 1800));
  TEST_ASSERT_FALSE(imageFits(ImageSlot::CollectionIcon, 32, 32, 1000));
  TEST_ASSERT_FALSE(imageFits(ImageSlot::BookIcon, 0, 24, 100));
  TEST_ASSERT_EQUAL_STRING("fundo", slotLimits(ImageSlot::Background).base);
  TEST_ASSERT_EQUAL_STRING("colecao", slotLimits(ImageSlot::CollectionIcon).base);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_builtins_are_the_seven_themes_in_order);
  RUN_TEST(test_classic_keeps_the_02_colors);
  RUN_TEST(test_parse_color_and_rgb565);
  RUN_TEST(test_mix565_endpoints_and_middle);
  RUN_TEST(test_contrast565);
  RUN_TEST(test_builtin_text_pairs_reach_4_5);
  RUN_TEST(test_legible_on_follows_custom_themes);
  RUN_TEST(test_theme_txt_overrides_colors_styles_and_name);
  RUN_TEST(test_theme_txt_base_only_first_and_invalid_values);
  RUN_TEST(test_new_style_keys_in_theme_txt);
  RUN_TEST(test_panel_style_key);
  RUN_TEST(test_glass_shine_keeps_text_legible);
  RUN_TEST(test_removed_and_legacy_ids_lead_to_the_replacement);
  RUN_TEST(test_backdrop_is_a_pure_function_of_xy);
  RUN_TEST(test_backdrops_draw_their_signature);
  RUN_TEST(test_backdrop_objects_stay_below_the_first_cards);
  RUN_TEST(test_reading_palette_follows_choice_or_theme);
  RUN_TEST(test_image_info_bmp);
  RUN_TEST(test_image_info_jpeg_baseline_progressive_and_garbage);
  RUN_TEST(test_image_slot_limits);
  return UNITY_END();
}
