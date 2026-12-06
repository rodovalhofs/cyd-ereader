#include "ui/CoverThumb.h"

#include <Arduino.h>
#include <string.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "epub/BookCache.h"
#include "store/BookFiles.h"
#include "ui/ReadingFont.h"  // StoreDataWrapper
#include "ui/ThemeRuntime.h"

namespace cyd::ui {
namespace {

void put16(uint8_t* p, uint16_t v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
}
uint16_t get16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

bool writeAll(store::File& f, const uint8_t* p, size_t n) { return f.write(p, n) == int32_t(n); }

}  // namespace

Status makeCoverThumb(store::FileSystem& fs, store::BookId id, store::File& epubFile, const epub::BookInfo& info,
                      epub::Workspace& ws, const inflate::Window& win) {
  if (info.coverType != epub::CoverType::Jpeg) return Status::Unsupported;
  const uint32_t t0 = millis();
  char dir[store::kBookPathMax], jpg[store::kBookPathMax + 16], path[store::kBookPathMax],
      tmp[store::kBookPathMax + 8];
  store::bookDirPath(id, dir);
  snprintf(jpg, sizeof jpg, "%s/cover.jpg.tmp", dir);
  store::bookThumbPath(id, path);
  store::tempPathOf(path, tmp, sizeof tmp);

  // 1) bytes da capa -> cover.jpg.tmp, conferindo no caminho se é um JPEG que a LovyanGFX decodifica.
  Status st;
  bool usable = false;
  uint16_t jw = 0, jh = 0;
  {
    std::unique_ptr<store::File> out = fs.open(jpg, store::OpenMode::WriteTruncate);
    if (!out) return Status::IoError;
    epub::FileSink sink(*out);
    epub::JpegProbe probe(&sink);
    st = epub::extractCover(epubFile, info, ws, win, probe);
    usable = probe.usable();
    jw = probe.width();
    jh = probe.height();
    if (st == Status::Ok && !out->flush()) st = Status::IoError;
  }
  if (st == Status::Ok && !usable) st = Status::Unsupported;
  uint16_t tw = 0, th = 0;
  if (st == Status::Ok) {
    const float sx = float(kThumbW) / jw, sy = float(kThumbH) / jh;
    const float s = sx < sy ? sx : sy;
    tw = uint16_t(jw * s + 0.5f);
    th = uint16_t(jh * s + 0.5f);
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    if (tw > kThumbW) tw = kThumbW;
    if (th > kThumbH) th = kThumbH;
  }

  // 2) decodifica ajustando dentro de tw x th (zoom 0 = caber; a LovyanGFX escolhe o divisor do TJpgDec).
  lgfx::LGFX_Sprite spr;
  if (st == Status::Ok) {
    spr.setColorDepth(16);
    if (!spr.createSprite(tw, th)) st = Status::NoMemory;
  }
  if (st == Status::Ok) {
    spr.fillScreen(pal().panel);
    std::unique_ptr<store::File> in = fs.open(jpg, store::OpenMode::Read);
    if (!in) {
      st = Status::IoError;
    } else {
      StoreDataWrapper wrap;
      wrap.attach(in.get());
      if (!spr.drawJpg(&wrap, 0, 0, tw, th, 0, 0, 0.0f, 0.0f)) st = Status::Corrupt;
      wrap.attach(nullptr);
    }
  }

  // 3) thumb.565 via .tmp + troca.
  if (st == Status::Ok) {
    std::unique_ptr<store::File> out = fs.open(tmp, store::OpenMode::WriteTruncate);
    if (!out) {
      st = Status::IoError;
    } else {
      uint8_t h[kThumbHeader] = {'T', '5', '6', '5', 0, 0, 0, 0};
      put16(h + 4, tw);
      put16(h + 6, th);
      const auto* px = static_cast<const uint8_t*>(spr.getBuffer());
      if (!px || !writeAll(*out, h, sizeof h) || !writeAll(*out, px, size_t(tw) * th * 2) || !out->flush())
        st = Status::IoError;
    }
    if (st == Status::Ok) st = store::commitTemp(fs, tmp, path);
    else fs.remove(tmp);
  }
  spr.deleteSprite();
  // 4) O JPEG (já conferido: baseline, decodificável) fica como cover.jpg para a página da capa na leitura.
  if (st == Status::Ok) {
    char cover[store::kBookPathMax];
    store::bookCoverPath(id, cover);
    if (store::commitTemp(fs, jpg, cover) != Status::Ok) log_w("capa: cover.jpg nao gravado");
  } else {
    fs.remove(jpg);
  }
  log_i("capa: %ux%u -> %ux%u status=%u %lu ms", unsigned(jw), unsigned(jh), unsigned(tw),
        unsigned(th), unsigned(st), (unsigned long)(millis() - t0));
  return st;
}

bool drawCover(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, int16_t x, int16_t y, int16_t w,
               int16_t h) {
  char path[store::kBookPathMax];
  store::bookCoverPath(id, path);
  std::unique_ptr<store::File> f = fs.open(path, store::OpenMode::Read);
  if (!f) return false;
  StoreDataWrapper wrap;
  wrap.attach(f.get());
  // zoom 0 = caber em w x h mantendo a proporção; middle_center = centralizada nos dois eixos.
  const bool ok = g.drawJpg(&wrap, x, y, w, h, 0, 0, 0.0f, 0.0f, lgfx::datum_t::middle_center);
  wrap.attach(nullptr);
  return ok;
}

bool loadCoverThumb(store::FileSystem& fs, store::BookId id, uint16_t* buf, uint16_t& w, uint16_t& h) {
  char path[store::kBookPathMax];
  store::bookThumbPath(id, path);
  std::unique_ptr<store::File> f = fs.open(path, store::OpenMode::Read);
  if (!f) return false;
  uint8_t hd[kThumbHeader];
  if (f->read(hd, sizeof hd) != int32_t(sizeof hd) || memcmp(hd, "T565", 4) != 0) return false;
  w = get16(hd + 4);
  h = get16(hd + 6);
  if (w == 0 || h == 0 || w > kThumbW || h > kThumbH) return false;
  const size_t n = size_t(w) * h * 2;
  if (f->size() != kThumbHeader + n) return false;
  size_t got = 0;
  auto* dst = reinterpret_cast<uint8_t*>(buf);
  while (got < n) {
    const int32_t r = f->read(dst + got, n - got);
    if (r <= 0) return false;
    got += size_t(r);
  }
  return true;
}

}  // namespace cyd::ui
