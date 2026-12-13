#include "theme/Backdrop.h"

#include <cmath>

namespace cyd::theme {
namespace {

// Área de conteúdo das telas (ui::kHeaderH e kScreenH - kFooterH): a linha d'água fica no topo dela e a
// cidade, a areia e as algas nascem da base.
constexpr int kTop = 36, kBottom = 276, kSpan = kBottom - kTop;

struct Rgb {
  int r, g, b;
};
constexpr Rgb H(uint32_t v) { return {int(v >> 16), int((v >> 8) & 0xFF), int(v & 0xFF)}; }
Rgb of565(uint16_t c) { return {(c >> 11) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31}; }
Rgb mix(Rgb a, Rgb b, int t) {  // t em 0..256
  return {a.r + (b.r - a.r) * t / 256, a.g + (b.g - a.g) * t / 256, a.b + (b.b - a.b) * t / 256};
}
// Bayer 4x4: degradês longos em RGB565 sem faixas visíveis.
constexpr uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
uint16_t px(Rgb c, int x, int y) {
  const int t = kBayer[y & 3][x & 3];
  int r = (c.r + t / 2) >> 3, g = (c.g + t / 4) >> 2, b = (c.b + t / 2) >> 3;
  if (r > 31) r = 31;
  if (g > 63) g = 63;
  if (b > 31) b = 31;
  return uint16_t(r << 11 | g << 5 | b);
}
uint32_t hash(int cx, int cy, uint32_t seed) {
  uint32_t h = uint32_t(cx) * 73856093u ^ uint32_t(cy) * 19349663u ^ seed;
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  return h ^ (h >> 15);
}
// sen(2*pi*i/64) * 64.
constexpr int8_t kSin[64] = {0,   6,   12,  19,  24,  30,  36,  41,  45,  49,  53,  56,  59,  61,  63,  64,
                             64,  64,  63,  61,  59,  56,  53,  49,  45,  41,  36,  30,  24,  19,  12,  6,
                             0,   -6,  -12, -19, -24, -30, -36, -41, -45, -49, -53, -56, -59, -61, -63, -64,
                             -64, -64, -63, -61, -59, -56, -53, -49, -45, -41, -36, -30, -24, -19, -12, -6};
int ramp(int y) {  // 0..256 do topo à base do conteúdo
  const int t = (y - kTop) * 256 / kSpan;
  return t < 0 ? 0 : (t > 256 ? 256 : t);
}

// Uma linha [x0, x1) do fundo em montagem. Tudo é desenhado por trechos: o degradê da linha uma vez só (4
// valores com o pontilhado), e cada elemento só nos pixels que ele cobre nesta linha.
struct Row {
  int x0, x1, y;
  uint16_t* out;
  int lo(int a) const { return a < x0 ? x0 : a; }
  int hi(int b) const { return b > x1 ? x1 : b; }  // b exclusivo
  void dot(int x, Rgb c) {
    if (x >= x0 && x < x1) out[x - x0] = px(c, x, y);
  }
  void put(int x, uint16_t c) {
    if (x >= x0 && x < x1) out[x - x0] = c;
  }
  void fill(Rgb c) {
    uint16_t v[4];
    for (int k = 0; k < 4; ++k) v[k] = px(c, k, y);
    for (int x = x0; x < x1; ++x) out[x - x0] = v[x & 3];
  }
  void fill565(uint16_t c) {
    for (int i = 0; i < x1 - x0; ++i) out[i] = c;
  }
};
int isq(int v) { return v <= 0 ? 0 : int(sqrtf(float(v))); }

// Elemento espalhado: no máximo um por célula de `cell` px, inteiro dentro dela. Centro (x, y), raio r.
struct Item {
  int x, y, r;
  uint32_t h;
};
bool item(int cx, int cy, int cell, uint32_t seed, int chance, int rMin, int rMax, Item& it) {
  const uint32_t h = hash(cx, cy, seed);
  if (int(h & 255) >= chance) return false;
  const int r = rMin + int((h >> 8) % uint32_t(rMax - rMin + 1));
  const uint32_t room = uint32_t(cell - 2 * (r + 1));
  it = {cx * cell + r + 1 + int((h >> 12) % room), cy * cell + r + 1 + int((h >> 20) % room), r, h};
  return true;
}

// ---- Aero Céu: debaixo d'água ------------------------------------------------------------------------
void water(Row& R) {
  const Rgb shallow = H(0x3FCFC8), deep = H(0x0A3F86), light = H(0xCFF8FF), white = H(0xFFFFFF);
  const Rgb rim = H(0xDFFAFF), algae = H(0x8EDB3A), algaeDark = H(0x3E8A1E);
  const int y = R.y, t = ramp(y), yy = y - kTop;
  const Rgb base = mix(shallow, deep, t);
  const int ray = (256 - t) / 4;  // faixas de luz diagonais, somem com a profundidade
  auto lit = [&](int x) {
    const int k = (x + (y >> 1)) % 80, d = k < 40 ? 40 - k : k - 40;
    return d < 8 ? mix(base, light, (8 - d) * ray / 8) : base;
  };
  R.fill(base);
  int s = (33 - (y >> 1)) % 80;  // 1º x com k = 33: cada faixa cobre k = 33..47
  if (s < 0) s += 80;
  for (int a = s - 80; a < R.x1; a += 80)
    for (int x = R.lo(a); x < R.hi(a + 15); ++x) R.dot(x, lit(x));
  if (yy <= 2) {  // linha d'água ondulada
    for (int x = R.x0; x < R.x1; ++x) {
      const int wave = (kSin[(x * 2) & 63] + 64) / 64;
      if (yy < wave) R.dot(x, H(0xBFF6FF));
      else if (yy == wave) R.dot(x, mix(lit(x), white, 180));
    }
  }
  if (yy > 6) {  // bolhas: mais densas embaixo e à esquerda; aro claro e o ponto de brilho (o sinal do Aero)
    const int cy = y / 24;
    for (int cx = R.x0 / 24; cx * 24 < R.x1; ++cx) {
      Item b;
      if (!item(cx, cy, 24, 0xB0B1E5u, 28 + cy * 14 - cx * 6, 3, 9, b)) continue;
      const int dy = y - b.y, r2 = b.r * b.r;
      if (dy * dy > r2) continue;
      const int hw = isq(r2 - dy * dy);
      for (int x = R.lo(b.x - hw); x < R.hi(b.x + hw + 1); ++x) {
        const int dx = x - b.x, d2 = dx * dx + dy * dy;
        if (d2 > r2) continue;
        const int sx = dx + b.r / 2, sy = dy + b.r / 2;
        if (sx * sx + sy * sy <= (b.r >= 6 ? 2 : 1)) R.dot(x, white);
        else if (d2 > (b.r - 1) * (b.r - 1)) R.dot(x, mix(lit(x), rim, 200));
        else R.dot(x, mix(lit(x), white, 48));
      }
    }
  }
  constexpr int kAlgaeX[4] = {10, 24, 41, 60}, kAlgaeH[4] = {72, 104, 56, 88};
  if (y > kBottom - 104 && R.x0 < 66) {  // algas: 4 fios lima subindo da base, ondulando
    for (int a = 0; a < 4; ++a) {
      const int top = kBottom - kAlgaeH[a];
      if (y < top) continue;
      const int cxA = kAlgaeX[a] + kSin[(y * 2 + a * 17) & 63] / 14, half = y - top < 16 ? 0 : 1;
      for (int x = R.lo(cxA - half - 1); x < R.hi(cxA + half + 2); ++x) {
        const int dd = x > cxA ? x - cxA : cxA - x;
        R.dot(x, dd <= half ? algae : mix(lit(x), algaeDark, 150));
      }
    }
  }
}

// ---- Aero Fruta: fundo claro com bokeh, cintilações e uma fatia gigante de laranja ---------------------
// Membranas da fatia: 10 gomos (cos, sen de 18° + 36°·i).
constexpr float kSeg[10][2] = {{0.9511f, 0.309f},  {0.5878f, 0.809f},   {0.f, 1.f},         {-0.5878f, 0.809f},
                               {-0.9511f, 0.309f}, {-0.9511f, -0.309f}, {-0.5878f, -0.809f}, {0.f, -1.f},
                               {0.5878f, -0.809f}, {0.9511f, -0.309f}};
void citrus(Row& R) {
  constexpr int kCx = 250, kCy = 300, kR = 120;  // centro fora da tela: aparece só o canto da fatia
  constexpr int kR2 = kR * kR, kPeel2 = (kR - 8) * (kR - 8), kPith2 = (kR - 12) * (kR - 12);
  const Rgb top = H(0xFFFFFF), bottom = H(0xFFF1D2), white = H(0xFFFFFF);
  const Rgb lime = H(0xD8F59A), peach = H(0xFFD6A8), spark = H(0xFFB347);
  const Rgb peel = H(0xF7941D), peelDark = H(0xD86A00), pith = H(0xFFF3D1);
  const Rgb pulp = H(0xFFA92E), pulpLight = H(0xFFDB7A), membrane = H(0xFFF6DA);
  const int y = R.y;
  const Rgb base = mix(top, bottom, ramp(y));
  R.fill(base);
  for (int cx = R.x0 / 64, cy = y / 64; cx * 64 < R.x1; ++cx) {  // bokeh
    Item b;
    if (!item(cx, cy, 64, 0xB0CE4u, 128, 10, 22, b)) continue;
    const int dy = y - b.y, r2 = b.r * b.r, rim2 = (b.r - 2) * (b.r - 2);
    if (dy * dy > r2) continue;
    const Rgb col = (b.h >> 28) & 1 ? lime : peach;
    const int hw = isq(r2 - dy * dy);
    for (int x = R.lo(b.x - hw); x < R.hi(b.x + hw + 1); ++x) {
      const int dx = x - b.x, d2 = dx * dx + dy * dy;
      if (d2 <= r2) R.dot(x, mix(base, col, d2 > rim2 ? 120 : 72));
    }
  }
  for (int cx = R.x0 / 40, cy = y / 40; cx * 40 < R.x1; ++cx) {  // cintilação de 4 pontas
    Item s;
    if (!item(cx, cy, 40, 0x5BA4Cu, 64, 3, 5, s)) continue;
    const int dy = y - s.y, ay = dy < 0 ? -dy : dy;
    if (ay > s.r) continue;
    if (dy == 0) {
      for (int x = R.lo(s.x - s.r); x < R.hi(s.x + s.r + 1); ++x) {
        const int ax = x > s.x ? x - s.x : s.x - x;
        R.dot(x, ax <= 1 ? white : mix(base, spark, 200 - ax * 20));
      }
    } else {
      R.dot(s.x, ay <= 1 ? white : mix(base, spark, 200 - ay * 20));
    }
  }
  const int dy = y - kCy, span2 = kR2 - dy * dy;
  if (span2 <= 0) return;
  float xm[10], as[10];  // onde cada membrana cruza esta linha, e |sen| (distância = |x - xm| * |sen|)
  int nm = 0;
  for (const auto& sg : kSeg) {
    if (sg[1] == 0.f || dy / sg[1] <= 0.f) continue;
    xm[nm] = kCx + dy * sg[0] / sg[1];
    as[nm++] = fabsf(sg[1]);
  }
  for (int x = R.lo(kCx - isq(span2)); x < R.x1; ++x) {
    const int dx = x - kCx, d2 = dx * dx + dy * dy;
    if (d2 >= kR2) continue;
    if (d2 >= kPeel2) {  // casca: mais escura na borda, reflexo em arco no alto à esquerda
      Rgb c = mix(peel, peelDark, (d2 - kPeel2) * 256 / (kR2 - kPeel2));
      const int diag = dx - dy;
      if (dx < 0 && diag * diag * 10000 < 324 * d2) c = mix(c, white, 170);
      R.dot(x, c);
    } else if (d2 >= kPith2) {
      R.dot(x, pith);
    } else {
      float m = 99.f;  // distância até a membrana mais próxima
      for (int k = 0; k < nm; ++k) {
        const float d = fabsf(x - xm[k]) * as[k];
        if (d < m) m = d;
      }
      R.dot(x, m < 1.5f ? membrane
                        : mix(mix(pulpLight, pulp, d2 * 256 / kPith2), pulpLight, m > 10.f ? 80 : int(m * 8)));
    }
  }
}

// ---- Metro: faixas vetoriais curvas e anéis --------------------------------------------------------------
// Centro de cada faixa por coluna, calculado na compilação (fica na flash): y0 + amp * sen(...).
struct BandTable {
  uint8_t yc[3][240];
  constexpr BandTable() : yc() {
    constexpr int y0[3] = {150, 176, 204}, amp[3] = {22, 26, 18}, freq[3] = {1, 1, 2}, phase[3] = {0, 20, 40};
    for (int b = 0; b < 3; ++b)
      for (int x = 0; x < 240; ++x) yc[b][x] = uint8_t(y0[b] + amp[b] * kSin[((x * freq[b]) / 4 + phase[b]) & 63] / 64);
  }
};
constexpr BandTable kBandYc;
void vector(const Palette& p, Row& R) {
  static const Rgb kBandCol[3] = {H(0xA4C400), H(0x1BA1E2), H(0xD80073)};
  struct Rings {
    int cx, cy, r0, step, n;
    Rgb col;
  };
  // Anéis embaixo (y >= 200): no alto, entre os cartões da lista, só apareciam fiapos nas frestas de 4 px.
  static const Rings kRings[2] = {{206, 216, 8, 8, 4, H(0xAA00FF)}, {28, 246, 6, 6, 3, H(0x1BA1E2)}};
  const int y = R.y;
  const Rgb bg = of565(p.bg);
  R.fill565(p.bg);  // fundo liso na cor exata (o pontilhado o tingiria)
  if (y >= 110 && y < 240) {  // faixas: engrossam da esquerda para a direita, com um halo (bloom) em volta
    for (int x = R.x0; x < R.x1; ++x) {
      const int half = 2 + x / 30;
      Rgb c = bg;
      bool hit = false;
      for (int b = 0; b < 3; ++b) {
        const int yc = kBandYc.yc[b][x], d = y > yc ? y - yc : yc - y;
        if (d > half + 3) continue;
        c = d <= half ? kBandCol[b] : mix(c, kBandCol[b], 80 - (d - half) * 20);
        hit = true;
      }
      if (hit) R.dot(x, c);
    }
  }
  for (const auto& g : kRings) {
    const int dy = y - g.cy, outer = g.r0 + (g.n - 1) * g.step + 1;
    if (dy * dy >= outer * outer) continue;
    const int hw = isq(outer * outer - dy * dy);
    for (int x = R.lo(g.cx - hw); x < R.hi(g.cx + hw + 1); ++x) {
      const int dx = x - g.cx, d2 = dx * dx + dy * dy;
      for (int k = 0; k < g.n; ++k) {
        const int rr = g.r0 + k * g.step;
        if (d2 >= (rr - 1) * (rr - 1) && d2 < (rr + 1) * (rr + 1)) R.dot(x, g.col);
      }
    }
  }
}

// ---- Aqua: praia vista da superfície -------------------------------------------------------------------
void beach(Row& R) {
  constexpr int kHorizon = 96, kShore = 240;
  const Rgb skyTop = H(0xBFE9FF), skyLow = H(0xEAF8FF), white = H(0xFFFFFF);
  const Rgb seaFar = H(0x0B7FB0), seaNear = H(0x29C4D0), sand = H(0xF2E0B0), wet = H(0xE0C78E);
  const int y = R.y;
  if (y < kHorizon) {
    const int t = (y - kTop) * 256 / (kHorizon - kTop);
    R.fill(mix(skyTop, skyLow, t < 0 ? 0 : t));
    return;
  }
  if (y == kHorizon) return R.fill(white);
  if (y > kShore + 5) return R.fill(sand);
  const Rgb sea = mix(seaFar, seaNear, (y - kHorizon) * 256 / (kShore - kHorizon));
  if (y < kShore - 4) {
    R.fill(sea);
    if ((y & 3) == 0 && y < 180) {  // reflexos do sol: riscos curtos, mais perto do horizonte
      for (int cx = R.x0 / 32; cx * 32 < R.x1; ++cx) {
        const uint32_t h = hash(cx, y / 4, 0x5011u);
        if (h % 9u) continue;
        const int gx = cx * 32 + int((h >> 4) % 20u), len = 4 + int((h >> 8) % 8u);
        for (int x = R.lo(gx); x < R.hi(gx + len); ++x) R.dot(x, mix(sea, white, 190));
      }
    }
    return;
  }
  for (int x = R.x0; x < R.x1; ++x) {  // borda da espuma, ondulada (kShore ± 2)
    const int shore = kShore + kSin[(x * 3) & 63] / 24;
    R.dot(x, y < shore - 2 ? sea : y <= shore ? mix(seaNear, white, 230) : y <= shore + 3 ? wet : sand);
  }
}

// ---- Aero Noite: céu azul-noite, estrelas, aurora, lua e cidade -----------------------------------------
struct AuroraTable {  // centro da aurora a cada 4 colunas: 140 + 20 * sen(...)
  uint8_t y[64];
  constexpr AuroraTable() : y() {
    for (int i = 0; i < 64; ++i) y[i] = uint8_t(140 + 20 * kSin[i] / 64);
  }
  constexpr int operator[](int i) const { return y[i]; }
};
constexpr AuroraTable kAuroraY;
void city(Row& R) {
  const Rgb skyTop = H(0x020820), skyLow = H(0x1D5FA8), white = H(0xFFFFFF);
  const Rgb auroraA = H(0x3FE0B0), auroraB = H(0x2AA7C9), moon = H(0xF2F8FF), halo = H(0x7FC8FF);
  const uint16_t building = rgb565(0x040A16), amber = rgb565(0xFFD27A), cyan = rgb565(0x9FE8FF);
  // Lua baixa, sobre a cidade: no alto, a fresta entre os dois primeiros cartões mostrava um fiapo branco.
  constexpr int kMoonX = 200, kMoonY = 216, kMoonR2 = 11 * 11, kHaloR = 30, kHalo2 = kHaloR * kHaloR, kCol = 14;
  const int y = R.y;
  const Rgb sky = mix(skyTop, skyLow, ramp(y));
  int starX[16];  // uma estrela por célula de 16x16 (no máximo), com brilho variável
  int starA[16];
  for (int cx = R.x0 >> 4; cx << 4 < R.x1; ++cx) {
    const uint32_t h = hash(cx, y >> 4, 0x57A2u);
    starX[cx] = (h & 3) && ((y & ~15) + int((h >> 8) & 15)) == y ? (cx << 4) + int((h >> 4) & 15) : -1;
    starA[cx] = 120 + int((h >> 12) % 136u);
  }
  const int my = y - kMoonY;
  auto at = [&](int x) {
    Rgb c = sky;
    if (starX[x >> 4] == x) c = mix(c, white, starA[x >> 4]);
    const int ya = kAuroraY[(x >> 2) & 63], da = y > ya ? y - ya : ya - y;
    if (da < 24) c = mix(c, y < ya ? auroraA : auroraB, (24 - da) * 3);
    const int mx = x - kMoonX, m2 = mx * mx + my * my;
    if (m2 <= kMoonR2) c = moon;
    else if (m2 < kHalo2) c = mix(c, halo, (kHalo2 - m2) * 90 / (kHalo2 - kMoonR2));
    return c;
  };
  R.fill(sky);
  if (y > 96 && y < 184) {  // faixa da aurora (140 ± 20, meia-largura 24)
    for (int x = R.x0; x < R.x1; ++x) {
      const int ya = kAuroraY[(x >> 2) & 63];
      if (y - ya < 24 && ya - y < 24) R.dot(x, at(x));
    }
  }
  for (int cx = R.x0 >> 4; cx << 4 < R.x1; ++cx)
    if (starX[cx] >= 0) R.dot(starX[cx], at(starX[cx]));
  if (my * my < kHalo2) {
    const int hw = isq(kHalo2 - my * my);
    for (int x = R.lo(kMoonX - hw); x < R.hi(kMoonX + hw + 1); ++x) R.dot(x, at(x));
  }
  if (y < kBottom - 52) return;
  for (int col = R.x0 / kCol; col * kCol < R.x1; ++col) {  // prédios com janelas 2x3 acesas numa grade 4x5
    const int top = kBottom - (18 + int(hash(col, 0, 0xC17Fu) % 34u));
    if (y < top) continue;
    const int wy = y - top - 3;
    for (int x = R.lo(col * kCol); x < R.hi(col * kCol + kCol); ++x) {
      const int lx = x - col * kCol, wx = lx - 2;
      uint16_t c = building;
      if (wx >= 0 && lx < 12 && wy >= 0 && (wx & 3) < 2 && wy % 5 < 3) {
        const uint32_t hw = hash(col, (wx >> 2) + (wy / 5) * 8, 0x3A9Du);
        if (hw % 10u < 3) c = (hw >> 8) % 4u == 0 ? cyan : amber;
      }
      R.put(x, c);
    }
  }
}

// ---- Natal: neve -----------------------------------------------------------------------------------------
void snow(const Palette& p, Row& R) {
  const uint16_t flake = mix565(p.bg, p.line, 200);
  R.fill565(p.bg);
  for (int cx = R.x0 / 20, cy = R.y / 20; cx * 20 < R.x1; ++cx) {
    Item f;
    if (!item(cx, cy, 20, 0x5A0Bu, 128, 2, 2, f)) continue;
    const int dy = R.y - f.y, ay = dy < 0 ? -dy : dy;
    if ((f.h >> 28) % 3u == 0) {  // floco em asterisco de 5 px
      if (ay == 0) for (int x = f.x - 2; x <= f.x + 2; ++x) R.put(x, flake);
      else if (ay == 1) for (int x = f.x - 1; x <= f.x + 1; ++x) R.put(x, flake);
      else if (ay == 2) R.put(f.x, flake);
    } else if (dy == 0 || dy == 1) {  // ponto de 2x2
      R.put(f.x, flake);
      R.put(f.x + 1, flake);
    }
  }
}

}  // namespace

void backdropRow(Backdrop b, const Palette& p, int16_t x0, int16_t y, int16_t w, uint16_t* out) {
  Row R{x0, x0 + w, y, out};
  switch (b) {
    case Backdrop::Water: water(R); break;
    case Backdrop::Citrus: citrus(R); break;
    case Backdrop::Vector: vector(p, R); break;
    case Backdrop::Beach: beach(R); break;
    case Backdrop::City: city(R); break;
    case Backdrop::Snow: snow(p, R); break;
    default: R.fill565(p.bg);
  }
}

}  // namespace cyd::theme
