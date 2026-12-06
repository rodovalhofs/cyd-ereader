#include "font/GlyphBlit.h"

namespace cyd::font {
namespace {

inline int32_t be32(const uint8_t* p) {
  return static_cast<int32_t>((uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]);
}

inline uint16_t pack565(uint32_t r, uint32_t g, uint32_t b, bool swap) {
  const uint16_t c = static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  return swap ? static_cast<uint16_t>((c >> 8) | (c << 8)) : c;
}

}  // namespace

bool vlwGlyphHeader(const uint8_t* vlw, uint32_t len, uint32_t index, VlwGlyph& out) {
  const uint64_t off = 24ull + 28ull * index;
  if (!vlw || off + 28 > len) return false;
  const uint8_t* p = vlw + off;
  out.cp = static_cast<uint32_t>(be32(p));
  out.height = be32(p + 4);
  out.width = be32(p + 8);
  out.advance = be32(p + 12);
  out.dY = static_cast<int16_t>(be32(p + 16));  // como a LovyanGFX
  out.dX = static_cast<int8_t>(be32(p + 20));  // a LovyanGFX também usa só o byte baixo
  return true;
}

void buildBlendLut565(uint16_t fg, uint16_t bg, uint16_t lut[256], bool swap) {
  const uint32_t fr5 = fg >> 11, fg6 = (fg >> 5) & 63, fb5 = fg & 31;
  const uint32_t br5 = bg >> 11, bg6 = (bg >> 5) & 63, bb5 = bg & 31;
  const uint32_t fr = (fr5 << 3) + (fr5 >> 2), fgr = (fg6 << 2) + (fg6 >> 4), fb = (fb5 << 3) + (fb5 >> 2);
  const uint32_t br = (br5 << 3) + (br5 >> 2), bgr = (bg6 << 2) + (bg6 >> 4), bb = (bb5 << 3) + (bb5 >> 2);
  for (uint32_t a = 0; a < 255; ++a) {
    const uint32_t p = 1 + a;
    lut[a] = pack565((fr * p + br * (257 - p)) >> 8, (fgr * p + bgr * (257 - p)) >> 8,
                     (fb * p + bb * (257 - p)) >> 8, swap);
  }
  lut[255] = swap ? static_cast<uint16_t>((fg >> 8) | (fg << 8)) : fg;
}

void blitAlpha8(uint16_t* dst, int dstW, int dstH, int x, int y, const uint8_t* alpha, int w, int h,
                const uint16_t lut[256]) {
  if (!dst || !alpha || w <= 0 || h <= 0) return;
  const int c0 = x < 0 ? -x : 0;
  const int c1 = x + w > dstW ? dstW - x : w;
  const int r0 = y < 0 ? -y : 0;
  const int r1 = y + h > dstH ? dstH - y : h;
  if (c0 >= c1 || r0 >= r1) return;
  for (int r = r0; r < r1; ++r) {
    const uint8_t* src = alpha + size_t(r) * size_t(w);
    uint16_t* row = dst + size_t(y + r) * size_t(dstW) + x;
    for (int c = c0; c < c1; ++c) {
      const uint8_t a = src[c];
      if (a) row[c] = lut[a];
    }
  }
}

void blitAlpha8Styled(uint16_t* dst, int dstW, int dstH, int x, int y, const uint8_t* alpha, int w, int h,
                      const uint16_t lut[256], bool bold, bool italic, int baseRow) {
  if (!dst || !alpha || w <= 0 || h <= 0) return;
  const int wEff = w + (bold ? 1 : 0);
  for (int r = 0; r < h; ++r) {
    const int yy = y + r;
    if (yy < 0 || yy >= dstH) continue;
    int shift = 0;
    if (italic) {
      const int n = baseRow - r;
      shift = n >= 0 ? n / 4 : -((-n + 3) / 4);  // floor(n / 4)
    }
    const uint8_t* src = alpha + size_t(r) * size_t(w);
    uint16_t* row = dst + size_t(yy) * size_t(dstW);
    for (int c = 0; c < wEff; ++c) {
      const int xx = x + shift + c;
      if (xx < 0 || xx >= dstW) continue;
      uint8_t a = c < w ? src[c] : 0;
      if (bold && c > 0 && src[c - 1] > a) a = src[c - 1];
      if (a) row[xx] = lut[a];
    }
  }
}

}  // namespace cyd::font
