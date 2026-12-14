#include "theme/Theme.h"

#include <cmath>
#include <cstring>

#include "store/KeyValue.h"
#include "store/Parse.h"

namespace cyd::theme {
namespace {

using store::ReadingColors;

constexpr uint16_t C(uint32_t rgb) { return rgb565(rgb); }

// Paletas na ordem dos campos de Palette:
// bg, fg, muted, accent, line, headerTop, headerBottom, headerFg, button, buttonBottom, buttonFg, buttonBorder,
// buttonOff, buttonOffFg, panel, panelBorder, rowAlt, selection, collection.
const ThemeSpec kBuiltins[] = {
    // Clássico: o visual das versões 0.1/0.2 (grafite, branco, botões cinza arredondados).
    {"classico", "Clássico",
     {C(0xFFFFFF), C(0x000000), C(0x747674), C(0x0080F8), C(0xC0C0C0), C(0x282828), C(0x282828), C(0xFFFFFF),
      C(0xDCDEDC), C(0xDCDEDC), C(0x000000), C(0xC0C0C0), C(0xF0F0F0), C(0x7B7D7B), C(0xFFFFFF), C(0x000000),
      C(0xFFFFFF), C(0x0073DF), C(0x0073DF)},
     TitleStyle::Flat, ButtonStyle::Flat, Ornament::None, Backdrop::None, 6, ReadingColors::Light, PanelStyle::Flat},
    // Aero Céu (Frutiger Aero): barra de céu de vidro com nuvens e a linha d'água ciano; o conteúdo fica
    // debaixo d'água (bolhas, faixas de luz, algas); cartões quase brancos e botões gel verde-limão.
    {"aero-ceu", "Aero Céu",
     {C(0xE6F4FC), C(0x0F2A40), C(0x557087), C(0x36E2FF), C(0xA9D6F0), C(0xF2FAFF), C(0x6EC0F5), C(0x08345E),
      C(0xC9F562), C(0x4BAA1E), C(0x123A00), C(0x2E7D12), C(0xDCE7EE), C(0x8C9DAA), C(0xF5FBFF), C(0x8CC8EC),
      C(0xE8F4FC), C(0x247AC7), C(0x0B6BB5)},
     TitleStyle::Aero, ButtonStyle::Gel, Ornament::Clouds, Backdrop::Water, 8, ReadingColors::Light, PanelStyle::Flat},
    // Aero Fruta (Fruit Aero): fatia gigante de laranja no canto, bokeh e cintilações; barra gel lima com
    // gotas; botões gel laranja; morango só na seleção.
    {"aero-fruta", "Aero Fruta",
     {C(0xFFF7E6), C(0x3B2A12), C(0x856F51), C(0xFF8A00), C(0xF3D9A6), C(0xE4FA8C), C(0x6FC21F), C(0x1F4A00),
      C(0xFFC46B), C(0xF06A00), C(0x3A1600), C(0xC25200), C(0xF1E9DA), C(0xA8977F), C(0xFFFFFF), C(0xF7C77A),
      C(0xFFF7E3), C(0xE12338), C(0xBE4C18)},
     TitleStyle::Aero, ButtonStyle::Gel, Ornament::Drops, Backdrop::Citrus, 8, ReadingColors::Light, PanelStyle::Flat},
    // Aqua (Helvetica Aqua Aero): barra listrada com três círculos gel, botões gel azuis e uma praia vista da
    // superfície ao fundo.
    {"aqua", "Aqua",
     {C(0xE8F2FA), C(0x000000), C(0x6B6B6B), C(0x006AD1), C(0xC8C8C8), C(0xF6F6F6), C(0xD4D4D4), C(0x000000),
      C(0xBFE0FF), C(0x2F7FE0), C(0x06204A), C(0x1F5FAF), C(0xEEEEEE), C(0xA0A0A0), C(0xFFFFFF), C(0xB5B5B5),
      C(0xEDF3FE), C(0x006AD1), C(0x1F5FAF)},
     TitleStyle::Mac, ButtonStyle::Gel, Ornament::None, Backdrop::Beach, 6, ReadingColors::Light, PanelStyle::Flat},
    // Metro (Frutiger Metro): peças chapadas de canto reto (barra ciano, botões magenta, cartões com faixa de
    // destaque) sobre faixas vetoriais curvas e anéis.
    {"metro", "Metro",
     {C(0xF4F4F4), C(0x1A1A1A), C(0x6E6E6E), C(0x1BA1E2), C(0xE0E0E0), C(0x157FB2), C(0x157FB2), C(0xFFFFFF),
      C(0xD80073), C(0xD80073), C(0xFFFFFF), C(0xD80073), C(0xE6E6E6), C(0x9A9A9A), C(0xFFFFFF), C(0x1BA1E2),
      C(0xFAFAFA), C(0xA4C400), C(0xBE4F00)},
     TitleStyle::Flat, ButtonStyle::Flat, Ornament::None, Backdrop::Vector, 0, ReadingColors::Light, PanelStyle::Flat},
    // Aero Noite (Frutiger Night): vidro azul-noite com estrelas; céu, aurora, lua e cidade com janelas
    // acesas; leitura escura.
    {"aero-noite", "Aero Noite",
     {C(0x0A1A3A), C(0xEAF2FF), C(0x93A6C4), C(0x59D8FF), C(0x24406E), C(0x2B4F8F), C(0x0A1838), C(0xFFFFFF),
      C(0x5B86E0), C(0x1A2F73), C(0xFFFFFF), C(0x8FD8FF), C(0x1E2A44), C(0x5D6B86), C(0x13254D), C(0x3C6BB0),
      C(0x102043), C(0x36D6A8), C(0xFFD27A)},
     TitleStyle::Aero, ButtonStyle::Gel, Ornament::Stars, Backdrop::City, 8, ReadingColors::Dark, PanelStyle::Flat},
    // Natal: vermelho, verde e dourado, neve na barra e no fundo; leitura em sépia.
    {"natal", "Natal",
     {C(0xFFF8F0), C(0x3B1F1F), C(0x87675B), C(0xC8102E), C(0xE8C9A0), C(0xD0182E), C(0x8B0000), C(0xFFFFFF),
      C(0x1E8A42), C(0x0F5427), C(0xFFFFFF), C(0xD4AF37), C(0xEADFD3), C(0xA08C80), C(0xFFFFFF), C(0xD4AF37),
      C(0xFBEFE3), C(0x1B7A3A), C(0x1B7A3A)},
     TitleStyle::Festive, ButtonStyle::Raised, Ornament::Snow, Backdrop::Snow, 8, ReadingColors::Sepia, PanelStyle::Flat},
};
constexpr size_t kBuiltinCount = sizeof kBuiltins / sizeof kBuiltins[0];

// Temas removidos (issue #34) e ids até a 0.7.x (issue #32): continuam valendo nas configurações salvas e
// em base=, levando ao tema que os substitui.
struct LegacyId {
  const char* old;
  const char* now;
};
const LegacyId kLegacyIds[] = {{"grafite", "aqua"},          {"macos", "aqua"},          {"plano", "metro"},
                               {"win10", "metro"},           {"vidro", "aero-ceu"},      {"win7", "aero-ceu"},
                               {"vidro-escuro", "aero-noite"}, {"vista", "aero-noite"}, {"noturno", "aero-noite"}};

constexpr ReadingPalette kReading[] = {
    {C(0xFFFFFF), C(0x000000), C(0x7B7D7B)},  // Light (o da 0.2.0)
    {C(0xF4ECD8), C(0x4A3728), C(0x8C7A66)},  // Sepia
    {C(0x121212), C(0xD8D8D8), C(0x7A7A7A)},  // Dark
};

struct ColorKey {
  const char* key;
  size_t offset;
};
#define CYD_PAL(field) offsetof(Palette, field)
const ColorKey kColorKeys[] = {
    {"cor.fundo", CYD_PAL(bg)},
    {"cor.texto", CYD_PAL(fg)},
    {"cor.secundaria", CYD_PAL(muted)},
    {"cor.destaque", CYD_PAL(accent)},
    {"cor.linha", CYD_PAL(line)},
    {"cor.titulo_topo", CYD_PAL(headerTop)},
    {"cor.titulo_base", CYD_PAL(headerBottom)},
    {"cor.titulo_texto", CYD_PAL(headerFg)},
    {"cor.botao", CYD_PAL(button)},
    {"cor.botao_base", CYD_PAL(buttonBottom)},
    {"cor.botao_texto", CYD_PAL(buttonFg)},
    {"cor.botao_borda", CYD_PAL(buttonBorder)},
    {"cor.botao_inativo", CYD_PAL(buttonOff)},
    {"cor.botao_inativo_texto", CYD_PAL(buttonOffFg)},
    {"cor.painel", CYD_PAL(panel)},
    {"cor.painel_borda", CYD_PAL(panelBorder)},
    {"cor.lista_alternada", CYD_PAL(rowAlt)},
    {"cor.selecao", CYD_PAL(selection)},
    {"cor.colecao", CYD_PAL(collection)},
};
#undef CYD_PAL

template <typename E>
struct Named {
  const char* name;
  E value;
};
const Named<TitleStyle> kTitleNames[] = {{"plano", TitleStyle::Flat},   {"gradiente", TitleStyle::Gradient},
                                         {"vidro", TitleStyle::Glass},  {"circulos", TitleStyle::Mac},
                                         {"filete", TitleStyle::Win10}, {"festivo", TitleStyle::Festive},
                                         {"aero", TitleStyle::Aero},    {"listras", TitleStyle::Mac},
                                         // nomes antigos (até a 0.7.x), ainda aceitos
                                         {"mac", TitleStyle::Mac},      {"win10", TitleStyle::Win10}};
const Named<ButtonStyle> kButtonNames[] = {{"plano", ButtonStyle::Flat},
                                           {"relevo", ButtonStyle::Raised},
                                           {"brilho", ButtonStyle::Glossy},
                                           {"pilula", ButtonStyle::Pill},
                                           {"gel", ButtonStyle::Gel}};
const Named<Ornament> kOrnamentNames[] = {{"nenhum", Ornament::None},
                                          {"neve", Ornament::Snow},
                                          {"estrelas", Ornament::Stars},
                                          {"nuvens", Ornament::Clouds},
                                          {"gotas", Ornament::Drops}};
const Named<Backdrop> kBackdropNames[] = {{"nenhum", Backdrop::None}, {"neve", Backdrop::Snow},
                                          {"agua", Backdrop::Water},  {"fruta", Backdrop::Citrus},
                                          {"vetor", Backdrop::Vector}, {"praia", Backdrop::Beach},
                                          {"cidade", Backdrop::City}};
const Named<ReadingColors> kReadingNames[] = {
    {"claro", ReadingColors::Light}, {"sepia", ReadingColors::Sepia}, {"escuro", ReadingColors::Dark}};
const Named<PanelStyle> kPanelNames[] = {{"liso", PanelStyle::Flat}, {"vidro", PanelStyle::Glass}};

template <typename E, size_t N>
bool lookup(const Named<E> (&table)[N], const char* v, E& out) {
  for (const auto& n : table)
    if (!std::strcmp(n.name, v)) {
      out = n.value;
      return true;
    }
  return false;
}

struct TxtCtx {
  ThemeSpec* t;
  bool any;
  bool started;  // alguma chave já teve efeito (base= só vale antes)
};

void onPair(const char* k, const char* v, void* c) {
  TxtCtx& ctx = *static_cast<TxtCtx*>(c);
  ThemeSpec& t = *ctx.t;
  if (!std::strcmp(k, "base")) {
    const int i = findBuiltin(v);
    if (i >= 0 && !ctx.started) {
      char id[kIdMax], name[kNameMax];
      std::memcpy(id, t.id, sizeof id);
      std::memcpy(name, t.name, sizeof name);
      t = kBuiltins[i];
      std::memcpy(t.id, id, sizeof id);  // a pasta continua sendo a identidade
      std::memcpy(t.name, name, sizeof name);
      ctx.any = ctx.started = true;
    }
    return;
  }
  if (!std::strcmp(k, "nome")) {
    const size_t n = std::strlen(v);
    if (n > 0 && n < kNameMax) {
      std::memcpy(t.name, v, n + 1);
      ctx.any = ctx.started = true;
    }
    return;
  }
  for (const auto& ck : kColorKeys) {
    if (std::strcmp(k, ck.key)) continue;
    uint16_t c565;
    if (parseColor(v, c565)) {
      std::memcpy(reinterpret_cast<uint8_t*>(&t.pal) + ck.offset, &c565, sizeof c565);
      ctx.any = ctx.started = true;
    }
    return;
  }
  bool ok = false;
  if (!std::strcmp(k, "estilo.titulo")) ok = lookup(kTitleNames, v, t.title);
  else if (!std::strcmp(k, "estilo.botao")) ok = lookup(kButtonNames, v, t.button);
  else if (!std::strcmp(k, "estilo.enfeite")) ok = lookup(kOrnamentNames, v, t.ornament);
  else if (!std::strcmp(k, "estilo.fundo")) ok = lookup(kBackdropNames, v, t.backdrop);
  else if (!std::strcmp(k, "leitura.cores")) ok = lookup(kReadingNames, v, t.reading);
  else if (!std::strcmp(k, "estilo.painel")) ok = lookup(kPanelNames, v, t.panel);
  else if (!std::strcmp(k, "estilo.cantos")) {
    uint32_t n;
    ok = store::detail::parseU32(v, 12, n);
    if (ok) t.radius = uint8_t(n);
  }
  if (ok) ctx.any = ctx.started = true;
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

const SlotLimits kSlots[kSlotCount] = {
    {"fundo", 240, 320, 240u * 1024u},    // biblioteca e menus (atrás dos cartões)
    {"cabecalho", 240, 40, 32u * 1024u},  // barra de título (36 px visíveis)
    {"livro", 24, 24, 4u * 1024u},        // ícone de livro na lista
    {"colecao", 24, 24, 4u * 1024u},      // ícone de coleção na lista
};

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

bool readAt(store::File& f, uint32_t pos, uint8_t* buf, size_t n) {
  return f.seek(pos) && f.read(buf, n) == int32_t(n);
}

}  // namespace

ReadingPalette readingPalette(ReadingColors choice, const ThemeSpec& t) {
  switch (effectiveReading(choice, t)) {
    case ReadingColors::Sepia: return kReading[1];
    case ReadingColors::Dark: return kReading[2];
    default: return kReading[0];
  }
}

ReadingColors effectiveReading(ReadingColors choice, const ThemeSpec& t) {
  if (choice != ReadingColors::Theme) return choice;
  return t.reading == ReadingColors::Theme ? ReadingColors::Light : t.reading;
}

size_t builtinCount() { return kBuiltinCount; }
const ThemeSpec& builtin(size_t i) { return kBuiltins[i < kBuiltinCount ? i : 0]; }

int findBuiltin(const char* id) {
  for (size_t i = 0; i < kBuiltinCount; ++i)
    if (!std::strcmp(kBuiltins[i].id, id)) return int(i);
  for (const auto& a : kLegacyIds)
    if (!std::strcmp(a.old, id)) return findBuiltin(a.now);
  return -1;
}

const ThemeSpec& builtinOrDefault(const char* id) {
  const int i = findBuiltin(id);
  return kBuiltins[i < 0 ? 0 : i];
}

bool parseColor(const char* s, uint16_t& out) {
  if (*s == '#') ++s;
  if (std::strlen(s) != 6) return false;
  uint32_t v = 0;
  for (int i = 0; i < 6; ++i) {
    const int d = hexDigit(s[i]);
    if (d < 0) return false;
    v = (v << 4) | uint32_t(d);
  }
  out = rgb565(v);
  return true;
}

uint16_t mix565(uint16_t a, uint16_t b, uint8_t t) {
  const uint32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31;
  const uint32_t rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
  const uint32_t r = (ra * (255 - t) + rb * t + 127) / 255;
  const uint32_t g = (ga * (255 - t) + gb * t + 127) / 255;
  const uint32_t bl = (ba * (255 - t) + bb * t + 127) / 255;
  return uint16_t(r << 11 | g << 5 | bl);
}

namespace {
float relLuminance(uint16_t c) {
  auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
  return 0.2126f * lin(float(c >> 11) / 31.f) + 0.7152f * lin(float((c >> 5) & 63) / 63.f) +
         0.0722f * lin(float(c & 31) / 31.f);
}
float ratio(float la, float lb) { return la > lb ? (la + 0.05f) / (lb + 0.05f) : (lb + 0.05f) / (la + 0.05f); }
}  // namespace

float contrast565(uint16_t a, uint16_t b) { return ratio(relLuminance(a), relLuminance(b)); }

uint16_t legibleOn(uint16_t c, const Palette& p) {
  const float bgs[3] = {relLuminance(p.bg), relLuminance(p.panel), relLuminance(p.rowAlt)};
  const uint16_t toward = ratio(0.f, bgs[1]) >= ratio(1.f, bgs[1]) ? 0x0000 : 0xFFFF;  // escurece no claro
  for (int t = 0; t < 256; t += 4) {
    const uint16_t m = mix565(c, toward, uint8_t(t));
    const float lm = relLuminance(m);
    if (ratio(lm, bgs[0]) >= 4.5f && ratio(lm, bgs[1]) >= 4.5f && ratio(lm, bgs[2]) >= 4.5f) return m;
  }
  return toward;
}

uint16_t glassShine(uint16_t fill, const Palette& p) {
  const uint16_t inks[4] = {p.fg, p.muted, p.collection, legibleOn(p.accent, p)};
  float li[4], need[4];
  const float lf = relLuminance(fill);
  for (int i = 0; i < 4; ++i) {
    li[i] = relLuminance(inks[i]);
    const float r = ratio(li[i], lf);
    need[i] = r < 4.5f ? r : 4.5f;  // o reflexo nunca piora um par que o tema já deixou abaixo de 4,5
  }
  for (int t = 96; t > 0; t -= 8) {
    const uint16_t s = mix565(fill, 0xFFFF, uint8_t(t));
    const float ls = relLuminance(s);
    bool ok = true;
    for (int i = 0; i < 4 && ok; ++i) ok = ratio(li[i], ls) >= need[i];
    if (ok) return s;
  }
  return fill;
}

Status applyThemeTxt(const char* text, size_t len, ThemeSpec& io) {
  TxtCtx ctx{&io, false, false};
  store::parseKeyValues(text, len, onPair, &ctx);
  return ctx.any ? Status::Ok : Status::Corrupt;
}

const SlotLimits& slotLimits(ImageSlot s) { return kSlots[size_t(s) < kSlotCount ? size_t(s) : 0]; }

bool imageFits(ImageSlot s, uint16_t w, uint16_t h, uint32_t bytes) {
  const SlotLimits& l = slotLimits(s);
  return w > 0 && h > 0 && w <= l.maxW && h <= l.maxH && bytes > 0 && bytes <= l.maxBytes;
}

Status imageInfo(store::File& f, ImageFormat fmt, uint16_t& w, uint16_t& h) {
  const uint32_t size = f.size();
  if (fmt == ImageFormat::Bmp) {
    uint8_t hd[34];
    if (size < sizeof hd) return Status::Corrupt;
    if (!readAt(f, 0, hd, sizeof hd)) return Status::IoError;
    if (hd[0] != 'B' || hd[1] != 'M') return Status::Corrupt;
    const int32_t bw = int32_t(le32(hd + 18)), bh = int32_t(le32(hd + 22));
    const uint16_t bpp = le16(hd + 28);
    const uint32_t comp = le32(hd + 30);
    const bool depthOk = bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32;
    const bool compOk = comp == 0 || (comp == 1 && bpp == 8) || (comp == 2 && bpp == 4) ||
                        (comp == 3 && (bpp == 16 || bpp == 32));
    if (!depthOk || !compOk) return Status::Unsupported;
    const int32_t ah = bh < 0 ? -bh : bh;
    if (bw <= 0 || ah <= 0 || bw > 0xFFFF || ah > 0xFFFF) return Status::Corrupt;
    w = uint16_t(bw);
    h = uint16_t(ah);
    return Status::Ok;
  }
  if (fmt == ImageFormat::Jpeg) {
    uint8_t b[9];
    if (size < 4) return Status::Corrupt;
    if (!readAt(f, 0, b, 2)) return Status::IoError;
    if (b[0] != 0xFF || b[1] != 0xD8) return Status::Corrupt;
    uint32_t pos = 2;
    for (int guard = 0; guard < 64 && pos + 4 <= size; ++guard) {
      if (!readAt(f, pos, b, 4)) return Status::IoError;
      if (b[0] != 0xFF) return Status::Corrupt;
      const uint8_t m = b[1];
      if (m == 0xFF) {  // preenchimento
        ++pos;
        continue;
      }
      if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) {  // marcadores sem tamanho
        pos += 2;
        continue;
      }
      if (m == 0xD9 || m == 0xDA) return Status::Corrupt;  // fim ou início dos dados sem SOF
      const uint16_t segLen = uint16_t(b[2] << 8 | b[3]);
      if (segLen < 2) return Status::Corrupt;
      if (m == 0xC0) {
        if (pos + 9 > size || !readAt(f, pos, b, 9)) return Status::Corrupt;
        h = uint16_t(b[5] << 8 | b[6]);
        w = uint16_t(b[7] << 8 | b[8]);
        return (w && h) ? Status::Ok : Status::Corrupt;
      }
      // Outros SOF (progressivo C2, aritmético etc.): a LovyanGFX (TJpgDec) não decodifica.
      if ((m >= 0xC1 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) || (m >= 0xC9 && m <= 0xCB) ||
          (m >= 0xCD && m <= 0xCF))
        return Status::Unsupported;
      pos += 2u + segLen;
    }
    return Status::Corrupt;
  }
  return Status::Unsupported;
}

}  // namespace cyd::theme
