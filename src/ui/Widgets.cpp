#include "ui/Widgets.h"

#include <math.h>
#include <string.h>

#include "hal/CydDisplay.h"
#include "theme/Backdrop.h"
#include "ui/UiFont.h"

namespace cyd::ui {
namespace {

using theme::ButtonStyle;
using theme::mix565;
using theme::Ornament;
using theme::TitleStyle;

constexpr uint16_t kWhite = 0xFFFF, kBlack = 0x0000;
// "Cor" de fundo transparente dos botões: os cantos arredondados mostram o que já está atrás (fundo
// desenhado, cartão). Um tom quase preto que nenhum tema usa como cor de botão.
constexpr uint16_t kSeeThrough = 0x0821;

hal::CydDisplay* s_disp = nullptr;
lgfx::LGFX_Sprite s_tmp;  // sprite temporário sobre a faixa 2

// Sprite de w x h sobre a memória da faixa 2, ou nullptr (sem 2ª faixa, ou maior que ela).
lgfx::LGFX_Sprite* tempSprite(int16_t w, int16_t h) {
  if (!s_disp || s_disp->bandCount() < 2 || w <= 0 || h <= 0) return nullptr;
  if (uint32_t(w) * uint32_t(h) > uint32_t(hal::CydDisplay::kW) * hal::CydDisplay::kBandH) return nullptr;
  s_disp->waitDma();  // a faixa 2 pode estar indo para o painel (página de leitura)
  s_tmp.setColorDepth(16);
  s_tmp.setBuffer(s_disp->band(1), w, h, 16);
  return &s_tmp;
}

// Desenha fn num sprite temporário (texto transparente com antisserrilhado sobre gradiente) e copia para g;
// sem sprite, desenha direto em g (fn recebe transparentOk = false: o texto precisa de cor de fundo).
template <class F>
void paint(lgfx::LovyanGFX& g, const Rect& r, uint16_t under, F fn) {
  if (lgfx::LGFX_Sprite* s = tempSprite(r.w, r.h)) {
    s->fillScreen(under);
    fn(static_cast<lgfx::LovyanGFX&>(*s), int16_t(0), int16_t(0), true);
    if (under == kSeeThrough) s->pushSprite(&g, r.x, r.y, kSeeThrough);
    else s->pushSprite(&g, r.x, r.y);
  } else {
    fn(g, r.x, r.y, false);
  }
}

uint16_t luminance(uint16_t c) {
  const uint32_t r = (c >> 11) * 255 / 31, gg = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
  return uint16_t((r * 299 + gg * 587 + b * 114) / 1000);
}

void vGradient(lgfx::LovyanGFX& d, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t top, uint16_t bottom) {
  for (int16_t i = 0; i < h; ++i) d.drawFastHLine(x, y + i, w, mix565(top, bottom, uint8_t(h > 1 ? i * 255 / (h - 1) : 0)));
}

// Recuo horizontal da linha yy num retângulo arredondado de altura h e raio rad.
int16_t cornerInset(int16_t yy, int16_t h, int16_t rad) {
  int16_t d = -1;
  if (yy < rad) d = rad - yy;
  else if (yy >= h - rad) d = yy - (h - rad) + 1;
  if (d <= 0) return 0;
  const float dy = float(d) - 0.5f;
  return int16_t(rad - sqrtf(float(rad) * rad - dy * dy) + 0.5f);
}

// Retângulo arredondado preenchido com gradiente vertical (glossy: metade de cima clareada). Com rótulo claro
// o brilho fica só no quarto de cima, acima das letras (sob elas o contraste caía para 2:1).
void roundGradient(lgfx::LovyanGFX& d, int16_t x, int16_t y, int16_t w, int16_t h, int16_t rad, uint16_t top,
                   uint16_t bottom, bool glossy, bool lightLabel) {
  const int16_t half = h / 2, quarter = h / 4;
  for (int16_t i = 0; i < h; ++i) {
    uint16_t c;
    if (glossy && !lightLabel) {
      c = i < half ? mix565(mix565(top, kWhite, 150), mix565(top, kWhite, 60), uint8_t(i * 255 / (half > 1 ? half - 1 : 1)))
                   : mix565(top, bottom, uint8_t((i - half) * 255 / ((h - half) > 1 ? h - half - 1 : 1)));
    } else if (glossy && i < quarter) {
      c = mix565(mix565(top, kWhite, 150), top, uint8_t(i * 255 / (quarter > 1 ? quarter - 1 : 1)));
    } else {
      c = mix565(top, bottom, uint8_t(h > 1 ? i * 255 / (h - 1) : 0));
    }
    const int16_t in = cornerInset(i, h, rad);
    d.drawFastHLine(x + in, y + i, w - 2 * in, c);
  }
}

// Nuvem de três círculos com base reta, centrada em (cx, cy).
void cloud(lgfx::LovyanGFX& d, int16_t cx, int16_t cy, int16_t r, uint16_t c) {
  d.fillCircle(cx - r, cy + r / 3, r * 2 / 3, c);
  d.fillCircle(cx, cy - r / 4, r, c);
  d.fillCircle(cx + r, cy + r / 3, r * 2 / 3, c);
  d.fillRect(cx - r, cy + r / 3, 2 * r, r * 2 / 3, c);
}

// Enfeite da barra (posições fixas, LCG) em [x, x+w) x [y, y+h): neve, estrelas, nuvens ou gotas.
void ornament(lgfx::LovyanGFX& d, int16_t x, int16_t y, int16_t w, int16_t h, Ornament o, uint16_t base,
              uint32_t seed) {
  if (o == Ornament::None) return;
  if (o == Ornament::Clouds) {  // uma nuvem à direita do trecho (e outra menor se couber)
    const uint16_t c = mix565(base, kWhite, 200);
    if (w >= 40) cloud(d, x + w - 22, y + h / 2, 8, c);
    if (w >= 110) cloud(d, x + w / 3, y + h / 2 + 2, 6, mix565(base, kWhite, 150));
    return;
  }
  uint32_t s = seed;
  if (o == Ornament::Drops) {  // gotas d'água paradas no gel: corpo claro, sombra embaixo, brilho em cima
    for (int n = w / 36; n > 0; --n) {
      s = s * 1664525u + 1013904223u;
      const int16_t px = x + 5 + int16_t((s >> 8) % uint32_t(w > 10 ? w - 10 : 1));
      const int16_t py = y + 8 + int16_t((s >> 20) % uint32_t(h > 18 ? h - 18 : 1));
      d.fillEllipse(px, py + 1, 3, 4, mix565(base, kBlack, 50));
      d.fillEllipse(px, py, 3, 4, mix565(base, kWhite, 110));
      d.drawPixel(px - 1, py - 2, kWhite);
    }
    return;
  }
  const int n = w * h / (o == Ornament::Snow ? 600 : 300);
  for (int i = 0; i < n; ++i) {
    s = s * 1664525u + 1013904223u;
    const int16_t px = x + int16_t((s >> 8) % uint32_t(w));
    s = s * 1664525u + 1013904223u;
    const int16_t py = y + int16_t((s >> 8) % uint32_t(h));
    if (o == Ornament::Snow) {
      const uint16_t c = mix565(base, kWhite, 230);
      if ((s >> 4) % 3 == 0 && px > x + 1 && px < x + w - 2 && py > y + 1 && py < y + h - 2) {
        d.drawFastHLine(px - 2, py, 5, c);  // floco: asterisco de 5 px
        d.drawFastVLine(px, py - 2, 5, c);
        d.drawPixel(px - 1, py - 1, c);
        d.drawPixel(px + 1, py + 1, c);
        d.drawPixel(px + 1, py - 1, c);
        d.drawPixel(px - 1, py + 1, c);
      } else {
        d.fillRect(px, py, 2, 2, c);
      }
    } else {
      d.drawPixel(px, py, mix565(base, kWhite, uint8_t(120 + (s >> 3) % 120)));
    }
  }
}

// Raio dos cantos de um botão r no tema ativo (pílula e gel: totalmente redondos).
int16_t buttonRadius(const Rect& r) {
  const theme::ThemeSpec& t = activeTheme();
  const int16_t rad = (t.button == ButtonStyle::Pill || t.button == ButtonStyle::Gel) ? r.h / 2 : t.radius;
  return rad > r.h / 2 ? int16_t(r.h / 2) : rad;
}

// Largura útil do rótulo: 4 px até raio 8 ("Menu" cabe em 55 px). Nos cantos redondos, 4 px além da curva
// na altura do topo da linha de texto: o meio raio fixo cortava "Escuro" (Cores) nos temas gel.
int16_t labelRoom(const Rect& r) {
  const int16_t rad = buttonRadius(r);
  const int16_t top = int16_t(r.h / 2 - uiLineHeight() / 2);
  return int16_t(r.w - 2 * (rad > 8 ? cornerInset(top < 0 ? 0 : top, r.h, rad) + 4 : 4));
}

// Copia s em buf cortada com "..." para caber em maxW (na fonte atual de d). Devolve buf.
const char* ellipsize(lgfx::LovyanGFX& d, const char* s, int16_t maxW, char* buf, size_t cap) {
  size_t len = strlen(s);
  if (len > cap - 4) len = cap - 4;
  memcpy(buf, s, len);
  buf[len] = '\0';
  const int16_t dotsW = d.textWidth("...");
  while (len > 0) {
    do {  // recua um code point inteiro
      --len;
    } while (len > 0 && (uint8_t(buf[len]) & 0xC0) == 0x80);
    buf[len] = '\0';
    if (d.textWidth(buf) + dotsW <= maxW) break;
  }
  strcat(buf, "...");
  return buf;
}

// Escolhe a fonte do rótulo (normal; a menor se não couber ou se o grupo pedir) e devolve o texto a desenhar
// (s ou o corte em buf). Deixa a fonte escolhida em d.
const char* fitLabel(lgfx::LovyanGFX& d, const char* s, int16_t maxW, char* buf, size_t cap, bool small) {
  d.setTextSize(1);
  d.setFont(uiFont());
  if (!small && d.textWidth(s) <= maxW) return s;
  d.setFont(uiFontSmall());
  if (d.textWidth(s) <= maxW) return s;
  return ellipsize(d, s, maxW, buf, cap);
}

// Barra de título no estilo do tema, em coordenadas do destino.
void paintTitle(lgfx::LovyanGFX& d, int16_t x, int16_t y, int16_t w, int16_t h, const char* title, const char* right,
                bool transparent, bool fullHeader) {
  const theme::ThemeSpec& t = activeTheme();
  const theme::Palette& p = t.pal;
  const uint16_t mid = mix565(p.headerTop, p.headerBottom, 128);
  // Sem sprite o título sai com fundo opaco (mid): a barra fica chapada nessa cor, sem faixa atrás do texto.
  switch (transparent ? t.title : TitleStyle::Flat) {
    case TitleStyle::Flat: d.fillRect(x, y, w, h, transparent ? p.headerTop : mid); break;
    case TitleStyle::Win10:
      d.fillRect(x, y, w, h, p.headerTop);
      d.drawFastHLine(x, y + h - 2, w, mix565(p.headerTop, kBlack, 70));
      d.drawFastHLine(x, y + h - 1, w, mix565(p.headerTop, kBlack, 110));
      break;
    case TitleStyle::Glass:
      vGradient(d, x, y, w, h, p.headerTop, p.headerBottom);
      // Faixa de brilho na metade de cima (vidro) e filetes claro em cima / escuro embaixo.
      for (int16_t i = 1; i < h / 2; ++i)
        d.drawFastHLine(x, y + i, w, mix565(mix565(p.headerTop, p.headerBottom, uint8_t(i * 255 / h)), kWhite,
                                            uint8_t(90 - i * 60 / (h / 2))));
      d.drawFastHLine(x, y, w, mix565(p.headerTop, kWhite, 180));
      d.drawFastHLine(x, y + h - 1, w, mix565(p.headerBottom, kBlack, 90));
      break;
    case TitleStyle::Mac:  // listras finas (linhas ímpares um tom abaixo)
      for (int16_t i = 0; i < h; ++i) {
        const uint16_t c = mix565(p.headerTop, p.headerBottom, uint8_t(h > 1 ? i * 255 / (h - 1) : 0));
        d.drawFastHLine(x, y + i, w, i & 1 ? mix565(c, kBlack, 14) : c);
      }
      d.drawFastHLine(x, y + h - 1, w, mix565(p.headerBottom, kBlack, 50));
      break;
    case TitleStyle::Aero: {
      // Vidro escuro: gradiente, reflexo forte na metade de cima (borda nítida no meio, como no Aero),
      // filete claro no topo e brilho ciano (cor de destaque) na base.
      vGradient(d, x, y, w, h, p.headerTop, p.headerBottom);
      const int16_t half = h * 9 / 20;
      for (int16_t i = 1; i < half; ++i)
        d.drawFastHLine(x, y + i, w, mix565(mix565(p.headerTop, p.headerBottom, uint8_t(i * 255 / h)), kWhite,
                                            uint8_t(120 - i * 70 / half)));
      d.drawFastHLine(x, y, w, mix565(p.headerTop, kWhite, 200));
      d.drawFastHLine(x, y + h - 2, w, mix565(p.headerBottom, p.accent, 110));
      d.drawFastHLine(x, y + h - 1, w, mix565(p.headerBottom, p.accent, 200));
      break;
    }
    case TitleStyle::Gradient:
    case TitleStyle::Festive:
      vGradient(d, x, y, w, h, p.headerTop, p.headerBottom);
      if (t.title == TitleStyle::Festive) {
        d.drawFastHLine(x, y + h - 2, w, p.buttonBorder);  // filete dourado
        d.drawFastHLine(x, y + h - 1, w, mix565(p.buttonBorder, kBlack, 80));
      }
      break;
  }
  if (fullHeader && transparent) drawThemeImage(d, theme::ImageSlot::Header, x, y, w, h);

  int16_t tx = x + 6;
  if (t.title == TitleStyle::Mac) {  // três círculos em gel à esquerda (estilo, sem marca)
    const int16_t r = h >= 30 ? 6 : 5, cy = y + h / 2;
    const uint16_t cols[3] = {theme::rgb565(0xE0443E), theme::rgb565(0xF5A623), theme::rgb565(0x62C23A)};
    for (int i = 0; i < 3; ++i) {
      const int16_t cx = x + 10 + r + i * (2 * r + 4);
      d.fillCircle(cx, cy, r, cols[i]);
      d.fillEllipse(cx, cy - r / 2, r * 2 / 3, r / 3, mix565(cols[i], kWhite, 170));  // reflexo do gel
      d.drawCircle(cx, cy, r, mix565(cols[i], kBlack, 90));
    }
    tx = x + 10 + 3 * (2 * r + 4) + 2;
  }
  d.setFont(uiFont());
  d.setTextSize(1);
  if (transparent) d.setTextColor(p.headerFg);
  else d.setTextColor(p.headerFg, mid);
  const int16_t ty = y + (h - int16_t(uiLineHeight())) / 2;
  const int16_t rightW = right ? int16_t(d.textWidth(right) + 8) : 0;
  const int16_t titleMax = int16_t(x + w - 6 - rightW - tx);
  int16_t titleW = title ? int16_t(d.textWidth(title)) : 0;
  if (titleW > titleMax) titleW = titleMax;
  // Enfeite (neve, estrelas) só fora do texto: nunca por cima do título nem do texto da direita.
  if (t.ornament != Ornament::None) {
    const int16_t gap = 4;
    const int16_t a0 = tx - gap, a1 = tx + titleW + gap;          // título
    const int16_t b0 = right ? int16_t(x + w - 6 - (rightW - 8) - gap) : int16_t(x + w);  // texto da direita
    const int16_t segs[3][2] = {{x, a0}, {a1, b0}, {int16_t(right ? x + w - 6 + gap : x + w), int16_t(x + w)}};
    for (int s = 0; s < 3; ++s) {
      const int16_t s0 = segs[s][0] < x ? x : segs[s][0];
      const int16_t s1 = segs[s][1] > x + w ? int16_t(x + w) : segs[s][1];
      if (s1 - s0 >= 8) ornament(d, s0, y, s1 - s0, h - 2, t.ornament, p.headerTop, 0x5EED1u + uint32_t(s0) * 31u);
    }
  }
  if (right) {
    d.setTextDatum(lgfx::textdatum_t::top_right);
    d.drawString(right, x + w - 6, ty);
  }
  d.setTextDatum(lgfx::textdatum_t::top_left);
  if (title) drawClipped(d, title, tx, ty, titleMax);
}

}  // namespace

void initWidgets(hal::CydDisplay& d) { s_disp = &d; }

uint16_t contrastOn(uint16_t bg) { return luminance(bg) > 150 ? kBlack : kWhite; }

void useUiFont(lgfx::LovyanGFX& g, uint16_t fg, uint16_t bg) {
  g.setFont(uiFont());
  g.setTextSize(1);
  g.setTextColor(fg, bg);
  g.setTextDatum(lgfx::textdatum_t::top_left);
}

void clearScreen(lgfx::LovyanGFX& g) { g.fillScreen(pal().bg); }

void drawBackdrop(lgfx::LovyanGFX& g, const Rect& r) {
  const theme::ThemeSpec& t = activeTheme();
  if (hasThemeImage(theme::ImageSlot::Background)) {
    g.fillRect(r.x, r.y, r.w, r.h, t.pal.bg);
    if (drawThemeImage(g, theme::ImageSlot::Background, r.x, r.y, r.w, r.h, r.x, r.y)) return;
  }
  if (t.backdrop == theme::Backdrop::None || r.w <= 0 || r.w > kScreenW) {
    g.fillRect(r.x, r.y, r.w, r.h, t.pal.bg);
    return;
  }
  // Fundo por código, linha a linha (função pura de x, y: um pedaço redesenhado bate com o resto).
  uint16_t line[kScreenW];
  g.startWrite();
  for (int16_t y = r.y; y < r.y + r.h; ++y) {
    theme::backdropRow(t.backdrop, t.pal, r.x, y, r.w, line);
    // DMA: a LovyanGFX converte a linha para o painel num buffer próprio e envia enquanto calculamos a próxima.
    g.pushImageDMA(r.x, y, r.w, 1, reinterpret_cast<const lgfx::rgb565_t*>(line));
  }
  g.endWrite();
}

// As frestas entre os cards (2 a 4 px) e as margens mostravam lascas do decorado (prédios da Aero Noite,
// anéis do Metro): sob as linhas ocupadas, só a cor de fundo.
// A imagem de fundo do cartão (theme fundo.*) fica inteira: costuma ser textura, que nas frestas parece
// intencional; quem a escolhe é o usuário.
void drawListBackdrop(lgfx::LovyanGFX& g, const Rect& r, int16_t usedH) {
  if (hasThemeImage(theme::ImageSlot::Background)) usedH = 0;
  if (usedH > r.h) usedH = r.h;
  if (usedH > 0) g.fillRect(r.x, r.y, r.w, usedH, pal().bg);
  if (usedH < r.h) drawBackdrop(g, Rect{r.x, int16_t(r.y + usedH), r.w, int16_t(r.h - usedH)});
}

void drawTitleBar(lgfx::LovyanGFX& g, const Rect& r, const char* title, const char* right) {
  paint(g, r, pal().headerTop, [&](lgfx::LovyanGFX& d, int16_t ox, int16_t oy, bool transp) {
    paintTitle(d, ox, oy, r.w, r.h, title, right, transp, false);
  });
}

void drawHeader(lgfx::LovyanGFX& g, const char* title, const char* right) {
  const Rect r{0, 0, kScreenW, kHeaderH};
  paint(g, r, pal().headerTop, [&](lgfx::LovyanGFX& d, int16_t ox, int16_t oy, bool transp) {
    paintTitle(d, ox, oy, r.w, r.h, title, right, transp, true);
  });
  useUiFont(g);
}

void drawButton(lgfx::LovyanGFX& g, const Rect& r, const char* label, bool enabled, bool selected, bool small) {
  drawButtonOn(g, r, label, kSeeThrough, enabled, selected, small);
}

bool groupNeedsSmallFont(lgfx::LovyanGFX& g, const Rect& r, const char* const labels[], uint8_t n) {
  for (uint8_t i = 0; i < n; ++i)
    if (g.textWidth(labels[i], uiFont()) > labelRoom(r)) return true;
  return false;
}

void drawButtonOn(lgfx::LovyanGFX& g, const Rect& r, const char* label, uint16_t under, bool enabled, bool selected,
                  bool small) {
  const theme::ThemeSpec& t = activeTheme();
  const theme::Palette& p = t.pal;
  const bool gel = t.button == ButtonStyle::Gel;
  const int16_t rad = buttonRadius(r);
  uint16_t top = p.button, bottom = p.buttonBottom, fg = p.buttonFg, border = p.buttonBorder;
  if (!enabled) {
    top = bottom = p.buttonOff;
    fg = p.buttonOffFg;
    border = mix565(p.buttonBorder, p.buttonOff, 140);
  } else if (selected) {
    top = p.selection;
    bottom = mix565(p.selection, kBlack, 50);
    fg = contrastOn(p.selection);
    border = mix565(p.selection, kBlack, 90);
  }
  const bool glossy = t.button == ButtonStyle::Glossy || gel;
  const bool gradient = enabled && (t.button == ButtonStyle::Raised || glossy);
  // Sem sprite o rótulo sai com fundo opaco: o botão fica chapado nessa cor, sem faixa atrás do texto.
  const uint16_t flat = gradient ? mix565(top, bottom, 160) : top;
  paint(g, r, under, [&](lgfx::LovyanGFX& d, int16_t ox, int16_t oy, bool transp) {
    if (gradient && transp) roundGradient(d, ox, oy, r.w, r.h, rad, top, bottom, glossy, luminance(fg) > 150);
    else d.fillRoundRect(ox, oy, r.w, r.h, rad, flat);
    d.drawRoundRect(ox, oy, r.w, r.h, rad, border);
    if (selected && enabled) d.drawRoundRect(ox + 1, oy + 1, r.w - 2, r.h - 2, rad > 1 ? rad - 1 : 0, border);
    if (!label) return;
    // Rótulo que não cabe: fonte menor; se ainda não couber, corta com "..." (nunca encosta na borda).
    char fitted[64];
    const char* text = fitLabel(d, label, labelRoom(r), fitted, sizeof fitted, small);
    if (transp) d.setTextColor(fg);
    else d.setTextColor(fg, flat);
    d.setTextDatum(lgfx::textdatum_t::middle_center);
    d.drawString(text, ox + r.w / 2, oy + r.h / 2);
    d.setTextDatum(lgfx::textdatum_t::top_left);
    d.setFont(uiFont());
  });
  useUiFont(g);
}

void footerRects(uint8_t n, Rect out[]) {
  if (n == 0) return;
  const int16_t gap = 4;
  const int16_t y = kScreenH - kFooterH + 2;
  const int16_t w = (kScreenW - gap * (n + 1)) / n;
  for (uint8_t i = 0; i < n; ++i) out[i] = Rect{int16_t(gap + i * (w + gap)), y, w, int16_t(kFooterH - 4)};
}

Rect drawWindow(lgfx::LovyanGFX& g, const Rect& r, const char* title) {
  const theme::ThemeSpec& t = activeTheme();
  const theme::Palette& p = t.pal;
  const int16_t rad = t.radius < 4 ? t.radius : 4;
  constexpr int16_t kBarH = 28;
  g.fillRoundRect(r.x + 3, r.y + 3, r.w, r.h, rad, mix565(p.bg, kBlack, 110));  // sombra
  g.fillRoundRect(r.x, r.y, r.w, r.h, rad, p.panel);
  drawTitleBar(g, Rect{int16_t(r.x + 1), int16_t(r.y + 1), int16_t(r.w - 2), kBarH}, title);
  g.drawRoundRect(r.x, r.y, r.w, r.h, rad, p.panelBorder);
  useUiFont(g, p.fg, p.panel);
  return Rect{int16_t(r.x + 6), int16_t(r.y + kBarH + 6), int16_t(r.w - 12), int16_t(r.h - kBarH - 12)};
}

void drawCard(lgfx::LovyanGFX& g, const Rect& r, bool alt) {
  const theme::ThemeSpec& t = activeTheme();
  const int16_t rad = t.radius < 8 ? t.radius : 8;
  const uint16_t fill = alt ? t.pal.rowAlt : t.pal.panel;
  g.fillRoundRect(r.x, r.y, r.w, r.h, rad, fill);
  g.drawFastHLine(r.x + rad + 1, r.y + 1, r.w - 2 * rad - 2, mix565(fill, kWhite, 160));  // brilho de vidro
  g.drawRoundRect(r.x, r.y, r.w, r.h, rad, mix565(t.pal.panelBorder, fill, 170));
  if (rad == 0) g.fillRect(r.x, r.y, 4, r.h, t.pal.accent);  // canto reto: faixa de destaque (tile)
}

void drawSlider(lgfx::LovyanGFX& g, const Rect& r, uint8_t pct, uint16_t under) {
  const theme::Palette& p = pal();
  if (pct > 100) pct = 100;
  const int16_t x0 = r.x + 10, x1 = r.x + r.w - 10, cy = r.y + r.h / 2;
  const int16_t kx = int16_t(x0 + (x1 - x0) * pct / 100);
  g.fillRect(r.x, r.y, r.w, r.h, under);
  g.fillRoundRect(x0, cy - 3, x1 - x0, 6, 3, p.line);
  g.fillRoundRect(x0, cy - 3, kx - x0 + 3, 6, 3, p.accent);
  g.fillCircle(kx, cy, 9, p.button);
  g.drawCircle(kx, cy, 9, p.buttonBorder);
  g.fillCircle(kx, cy, 4, p.accent);
}

uint8_t sliderValue(const Rect& r, int16_t x) {
  const int16_t x0 = r.x + 10, x1 = r.x + r.w - 10;
  if (x <= x0) return 0;
  if (x >= x1) return 100;
  return uint8_t((x - x0) * 100 / (x1 - x0));
}

void drawToggle(lgfx::LovyanGFX& g, const Rect& r, bool on, uint16_t under) {
  const theme::Palette& p = pal();
  g.fillRect(r.x, r.y, r.w, r.h, under);
  const int16_t rad = r.h / 2;
  g.fillRoundRect(r.x, r.y, r.w, r.h, rad, on ? p.accent : p.line);
  g.drawRoundRect(r.x, r.y, r.w, r.h, rad, mix565(on ? p.accent : p.line, kBlack, 60));
  const int16_t cx = on ? r.x + r.w - rad : r.x + rad;
  g.fillCircle(cx, r.y + rad, rad - 3, kWhite);
  g.drawCircle(cx, r.y + rad, rad - 3, mix565(kWhite, kBlack, 50));
}

void drawBookIcon(lgfx::LovyanGFX& g, int16_t x, int16_t y, uint16_t under) {
  if (drawThemeIcon(g, theme::ImageSlot::BookIcon, x, y)) return;
  const theme::Palette& p = pal();
  (void)under;
  g.fillRoundRect(x + 4, y + 2, 16, 20, 2, p.accent);
  g.fillRect(x + 4, y + 2, 4, 20, mix565(p.accent, kBlack, 80));     // lombada
  g.drawFastVLine(x + 18, y + 4, 16, mix565(p.accent, kWhite, 200));  // folhas
  g.drawFastHLine(x + 10, y + 7, 6, mix565(p.accent, kWhite, 160));   // etiqueta
}

void drawFolderIcon(lgfx::LovyanGFX& g, int16_t x, int16_t y, uint16_t under) {
  if (drawThemeIcon(g, theme::ImageSlot::CollectionIcon, x, y)) return;
  const theme::Palette& p = pal();
  (void)under;
  const uint16_t c = p.collection;
  g.fillRoundRect(x + 2, y + 4, 9, 4, 1, mix565(c, kBlack, 40));  // aba
  g.fillRoundRect(x + 2, y + 7, 20, 14, 2, c);
  g.drawFastHLine(x + 3, y + 9, 18, mix565(c, kWhite, 120));
}

namespace {
// Avança um code point UTF-8 (bytes de continuação incluídos).
const char* nextCp(const char* p) {
  ++p;
  while ((uint8_t(*p) & 0xC0) == 0x80) ++p;
  return p;
}
}  // namespace

int16_t drawWrapped(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t w, uint8_t datum) {
  const int16_t lh = uiLineHeight() + 2;
  char line[96];
  while (*s) {
    // Cresce a linha palavra por palavra enquanto couber.
    const char* lineEnd = s;
    while (*lineEnd) {
      const char* wordEnd = lineEnd;
      while (*wordEnd == ' ') ++wordEnd;
      while (*wordEnd && *wordEnd != ' ') wordEnd = nextCp(wordEnd);
      const size_t len = size_t(wordEnd - s);
      if (len >= sizeof line) break;
      memcpy(line, s, len);
      line[len] = '\0';
      const bool fits = g.textWidth(line) <= w;
      if (!fits && lineEnd != s) break;
      lineEnd = wordEnd;  // cabe, ou é uma palavra sozinha maior que a linha (corta na borda)
      if (!fits) break;
    }
    if (lineEnd == s) lineEnd = nextCp(s);
    size_t len = size_t(lineEnd - s);
    if (len >= sizeof line) len = sizeof line - 1;
    memcpy(line, s, len);
    line[len] = '\0';
    if (datum == 1) {
      g.setTextDatum(lgfx::textdatum_t::top_center);
      g.drawString(line, x + w / 2, y);
      g.setTextDatum(lgfx::textdatum_t::top_left);
    } else {
      g.drawString(line, x, y);
    }
    y += lh;
    s = lineEnd;
    while (*s == ' ') ++s;
  }
  return y;
}

void drawCentered(lgfx::LovyanGFX& g, const char* s, int16_t y) {
  g.setTextDatum(lgfx::textdatum_t::top_center);
  g.drawString(s, g.width() / 2, y);
  g.setTextDatum(lgfx::textdatum_t::top_left);
}

void drawClipped(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t maxW) {
  if (g.textWidth(s) <= maxW) {
    g.drawString(s, x, y);
    return;
  }
  char buf[128];
  g.drawString(ellipsize(g, s, maxW, buf, sizeof buf), x, y);
}

// Como drawWrapped, mas com a fonte atual, altura de linha lh e no máximo maxLines (a última corta com "...").
int16_t drawLines(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t w, uint8_t maxLines,
                  int16_t lh, bool draw) {
  char line[96];
  for (uint8_t n = 0; *s && n < maxLines; ++n) {
    const char* end = s;
    if (n + 1 < maxLines) {
      for (const char* p = s; *p;) {  // cresce palavra por palavra enquanto couber
        const char* we = p;
        while (*we == ' ') ++we;
        while (*we && *we != ' ') ++we;
        const size_t len = size_t(we - s);
        if (len >= sizeof line) break;
        memcpy(line, s, len);
        line[len] = '\0';
        if (g.textWidth(line) > w) break;
        end = p = we;
      }
    }
    if (end == s) {  // última linha permitida (ou uma palavra maior que a linha): corta
      if (draw) drawClipped(g, s, x, y, w);
      return int16_t(y + lh);
    }
    const size_t len = size_t(end - s);
    memcpy(line, s, len);
    line[len] = '\0';
    if (draw) g.drawString(line, x, y);
    y = int16_t(y + lh);
    s = end;
    while (*s == ' ') ++s;
  }
  return y;
}

}  // namespace cyd::ui
