#include "comic/ComicFile.h"
#include <cstring>

namespace cyd::comic {
namespace {
constexpr size_t kHeaderSize = 32;

uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t get32(const uint8_t* p) { return get16(p) | (static_cast<uint32_t>(get16(p + 2)) << 16); }

// Nível i -> cinza i*17 em RGB565, já com os bytes trocados (ordem do painel).
struct GrayLut {
  uint16_t v[16];
  constexpr GrayLut() : v() {
    for (int i = 0; i < 16; ++i) {
      const uint16_t g = uint16_t(i * 17);
      const uint16_t c = uint16_t(((g >> 3) << 11) | ((g >> 2) << 5) | (g >> 3));
      v[i] = uint16_t((c >> 8) | (c << 8));
    }
  }
};
constexpr GrayLut kGray;
}  // namespace

void screenRow(Color c, const uint8_t* screen, uint16_t y, uint16_t out[kScreenW]) {
  if (c == Color::Gray4) {
    const uint8_t* p = screen + uint32_t(y) * (kScreenW / 2);
    for (uint16_t x = 0; x < kScreenW; x += 2, ++p) {
      out[x] = kGray.v[*p >> 4];
      out[x + 1] = kGray.v[*p & 0x0F];
    }
    return;
  }
  const uint8_t* pal = screen;
  const uint8_t* p = screen + kPaletteBytes + uint32_t(y) * kScreenW;
  // paleta em LE (byte baixo primeiro); o byte alto vai primeiro na memória de out
  for (uint16_t x = 0; x < kScreenW; ++x) out[x] = uint16_t((pal[2 * p[x]] << 8) | pal[2 * p[x] + 1]);
}

bool ComicFile::readAt(uint32_t pos, uint8_t* dst, size_t n) {
  if (!f_->seek(pos)) return false;
  size_t got = 0;
  while (got < n) {
    const int32_t r = f_->read(dst + got, n - got);
    if (r <= 0) return false;
    got += size_t(r);
  }
  return true;
}

bool ComicFile::fits(uint32_t pos, uint64_t n) const { return uint64_t(pos) + n <= f_->size(); }

Status ComicFile::open(store::File& f) {
  f_ = &f;
  tileCount_ = 0;
  pageCount_ = 0;
  uint8_t h[kHeaderSize];
  if (!fits(0, kHeaderSize)) return Status::Corrupt;
  if (!readAt(0, h, sizeof h)) return Status::IoError;
  if (std::memcmp(h, "CYDQ", 4) != 0) return Status::Corrupt;
  if (h[4] != kVersion || h[5] > uint8_t(Color::Pal8) || h[6] > uint8_t(Direction::Vertical) ||
      get16(h + 8) != kScreenW || get16(h + 10) != kScreenH)
    return Status::Unsupported;
  const uint32_t tiles = get32(h + 12);
  const uint16_t pages = get16(h + 16);
  const uint32_t tilesAt = get32(h + 20), pagesAt = get32(h + 24);
  if (tiles == 0 || tiles > kMaxTiles || pages == 0 || !fits(tilesAt, uint64_t(tiles) * 16) ||
      !fits(pagesAt, uint64_t(pages) * 4))
    return Status::Corrupt;
  color_ = Color(h[5]);
  direction_ = Direction(h[6]);
  tileCount_ = tiles;
  pageCount_ = pages;
  tilesAt_ = tilesAt;
  pagesAt_ = pagesAt;
  thumbAt_ = get32(h + 28);
  return Status::Ok;
}

Status ComicFile::tile(uint32_t i, ScreenRef& out) {
  if (i >= tileCount_) return Status::NotFound;
  uint8_t r[16];
  if (!readAt(tilesAt_ + i * 16, r, sizeof r)) return Status::IoError;
  const ScreenRef s{get32(r), get16(r + 4), {get16(r + 8), get16(r + 10), get16(r + 12), get16(r + 14)}};
  if (!fits(s.data, screenBytes()) || s.page >= pageCount_ || uint32_t(s.highlight.x) + s.highlight.w > kScreenW ||
      uint32_t(s.highlight.y) + s.highlight.h > kScreenH)
    return Status::Corrupt;
  out = s;
  return Status::Ok;
}

Status ComicFile::overview(uint32_t i, ScreenRef& out) {
  ScreenRef s;
  Status st = tile(i, s);
  if (st != Status::Ok) return st;
  uint8_t r[4];
  if (!readAt(pagesAt_ + uint32_t(s.page) * 4, r, sizeof r)) return Status::IoError;
  s.data = get32(r);
  if (!fits(s.data, screenBytes())) return Status::Corrupt;
  out = s;
  return Status::Ok;
}

Status ComicFile::pageStep(uint32_t& i, bool forward) {
  ScreenRef s;
  Status st = tile(i, s);
  if (st != Status::Ok) return st;
  const uint16_t page = s.page;
  uint32_t t = i;
  for (;;) {  // o 1º pedaço de outra página nessa direção
    if (forward ? t + 1 >= tileCount_ : t == 0) return Status::End;
    t = forward ? t + 1 : t - 1;
    if ((st = tile(t, s)) != Status::Ok) return st;
    if (s.page != page) break;
  }
  const uint16_t other = s.page;
  while (!forward && t > 0) {  // para trás: volta até o início daquela página
    if ((st = tile(t - 1, s)) != Status::Ok) return st;
    if (s.page != other) break;
    --t;
  }
  i = t;
  return Status::Ok;
}

Status ComicFile::tileAt(uint32_t i, uint16_t x, uint16_t y, uint32_t& out) {
  ScreenRef s;
  Status st = tile(i, s);
  if (st != Status::Ok) return st;
  const uint16_t page = s.page;
  uint32_t t = i;
  while (t > 0) {
    if ((st = tile(t - 1, s)) != Status::Ok) return st;
    if (s.page != page) break;
    --t;
  }
  uint32_t best = UINT32_MAX, bestArea = UINT32_MAX;
  for (; t < tileCount_; ++t) {
    if ((st = tile(t, s)) != Status::Ok) return st;
    if (s.page != page) break;
    const Rect& r = s.highlight;
    const uint32_t area = uint32_t(r.w) * r.h;
    if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h && area < bestArea) {
      best = t;
      bestArea = area;
    }
  }
  if (best == UINT32_MAX) return Status::NotFound;
  out = best;
  return Status::Ok;
}

Status ComicFile::readScreen(const ScreenRef& s, uint8_t* buf) {
  if (!fits(s.data, screenBytes())) return Status::Corrupt;
  return readAt(s.data, buf, screenBytes()) ? Status::Ok : Status::IoError;
}

Status ComicFile::readThumb(uint16_t* buf, uint16_t maxW, uint16_t maxH, uint16_t& w, uint16_t& h) {
  if (thumbAt_ == 0) return Status::NotFound;
  uint8_t hd[8];
  if (!fits(thumbAt_, sizeof hd)) return Status::Corrupt;
  if (!readAt(thumbAt_, hd, sizeof hd)) return Status::IoError;
  const uint16_t tw = get16(hd + 4), th = get16(hd + 6);
  const size_t n = size_t(tw) * th * 2;
  if (std::memcmp(hd, "T565", 4) != 0 || tw == 0 || th == 0 || tw > maxW || th > maxH ||
      !fits(thumbAt_, sizeof hd + n))
    return Status::Corrupt;
  if (!readAt(thumbAt_ + sizeof hd, reinterpret_cast<uint8_t*>(buf), n)) return Status::IoError;
  w = tw;
  h = th;
  return Status::Ok;
}

reader::TapZone tapAction(Direction d, reader::TapZone zone) {
  if (d != Direction::Rtl || zone == reader::TapZone::Menu) return zone;
  return zone == reader::TapZone::Prev ? reader::TapZone::Next : reader::TapZone::Prev;
}

Status stepTile(uint32_t& tile, bool forward, uint32_t tileCount) {
  if (forward ? uint64_t(tile) + 1 >= tileCount : tile == 0) return Status::End;
  tile = forward ? tile + 1 : tile - 1;
  return Status::Ok;
}

uint16_t tilePermille(uint32_t tile, uint32_t tileCount) {
  if (uint64_t(tile) + 1 >= tileCount) return 1000;
  const uint64_t v = uint64_t(tile) * 1000u / (tileCount - 1);
  return v > 999 ? 999 : uint16_t(v);  // 1000 só no último pedaço
}

}  // namespace cyd::comic
