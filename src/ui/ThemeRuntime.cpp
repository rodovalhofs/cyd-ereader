#include "ui/ThemeRuntime.h"

#include <Arduino.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui/ReadingFont.h"  // StoreDataWrapper

namespace cyd::ui {
namespace {

using theme::ImageFormat;
using theme::ImageSlot;

constexpr size_t kThemeTxtMax = 2048;
constexpr const char* kExt[] = {"", ".bmp", ".jpg"};  // índice = ImageFormat

theme::ThemeSpec s_active = theme::builtin(0);
uint16_t s_accentText = theme::legibleOn(s_active.pal.accent, s_active.pal);
theme::ThemeSpec s_saved;  // tema real durante a prévia
bool s_previewing = false;
store::FileSystem* s_fs = nullptr;
ImageFormat s_fmt[theme::kSlotCount] = {};

// Ícones (24x24) em RAM enquanto a biblioteca está na tela.
lgfx::LGFX_Sprite* s_icon[2] = {nullptr, nullptr};
bool s_iconFailed[2] = {false, false};

void imagePath(ImageSlot s, ImageFormat f, char* out, size_t cap) {
  snprintf(out, cap, "%s/%s/%s%s", kThemesDir, s_active.id, theme::slotLimits(s).base, kExt[size_t(f)]);
}

// Procura <base>.jpg e <base>.bmp e confere formato, dimensões e tamanho.
ImageFormat probeImage(ImageSlot s) {
  for (ImageFormat f : {ImageFormat::Jpeg, ImageFormat::Bmp}) {
    char path[80];
    imagePath(s, f, path, sizeof path);
    if (!s_fs->exists(path)) continue;
    std::unique_ptr<store::File> file = s_fs->open(path, store::OpenMode::Read);
    if (!file) continue;
    uint16_t w = 0, h = 0;
    const Status st = theme::imageInfo(*file, f, w, h);
    if (st != Status::Ok) {
      log_w("tema: %s ignorada (status=%u: formato nao suportado ou arquivo invalido)", path, unsigned(st));
      continue;
    }
    if (!theme::imageFits(s, w, h, file->size())) {
      const theme::SlotLimits& l = theme::slotLimits(s);
      log_w("tema: %s ignorada (%ux%u, %lu B; limite %ux%u, %lu B)", path, w, h, (unsigned long)file->size(),
            l.maxW, l.maxH, (unsigned long)l.maxBytes);
      continue;
    }
    log_i("tema: imagem %s (%ux%u)", path, w, h);
    return f;
  }
  return ImageFormat::None;
}

bool drawImageFile(lgfx::LovyanGFX& g, ImageSlot s, int16_t x, int16_t y, int16_t mw = 0, int16_t mh = 0,
                   int16_t ox = 0, int16_t oy = 0) {
  const ImageFormat f = s_fmt[size_t(s)];
  if (f == ImageFormat::None || !s_fs) return false;
  char path[80];
  imagePath(s, f, path, sizeof path);
  std::unique_ptr<store::File> file = s_fs->open(path, store::OpenMode::Read);
  if (!file) return false;
  StoreDataWrapper wrap;
  wrap.attach(file.get());
  const bool ok = f == ImageFormat::Jpeg ? g.drawJpg(&wrap, x, y, mw, mh, ox, oy) : g.drawBmp(&wrap, x, y, mw, mh, ox, oy);
  wrap.attach(nullptr);
  return ok;
}

// theme.txt do cartão por cima de `t` (pasta do id de `t`).
void applyCardTxt(store::FileSystem* fs, theme::ThemeSpec& t) {
  char path[64];
  snprintf(path, sizeof path, "%s/%s/theme.txt", kThemesDir, t.id);
  if (!fs || !fs->exists(path)) return;
  std::unique_ptr<store::File> file = fs->open(path, store::OpenMode::Read);
  const uint32_t size = file ? file->size() : 0;
  if (file && size > 0 && size <= kThemeTxtMax) {
    char* buf = static_cast<char*>(malloc(size));
    if (buf && file->read(reinterpret_cast<uint8_t*>(buf), size) == int32_t(size)) {
      if (theme::applyThemeTxt(buf, size, t) != Status::Ok) log_w("tema: %s sem chaves validas", path);
    }
    free(buf);
  } else if (file) {
    log_w("tema: %s ignorado (%lu B; limite %u B)", path, (unsigned long)size, unsigned(kThemeTxtMax));
  }
}

// Toda troca do tema ativo passa por aqui (a cor de texto do destaque acompanha).
void setActive(const theme::ThemeSpec& t) {
  s_active = t;
  s_accentText = theme::legibleOn(t.pal.accent, t.pal);
}

}  // namespace

const theme::ThemeSpec& activeTheme() { return s_active; }
uint16_t accentText() { return s_accentText; }

theme::ThemeSpec cardTheme(size_t i) {
  theme::ThemeSpec t = theme::builtin(i);
  applyCardTxt(s_fs, t);
  return t;
}

void releaseThemeResources() {
  for (int i = 0; i < 2; ++i) {
    if (s_icon[i]) {
      s_icon[i]->deleteSprite();
      delete s_icon[i];
      s_icon[i] = nullptr;
    }
    s_iconFailed[i] = false;
  }
}

uint32_t themeResourceBytes() {
  uint32_t n = 0;
  for (auto* p : s_icon)
    if (p) n += 24u * 24u * 2u;
  return n;
}

void loadTheme(store::FileSystem* fs, const char* id) {
  if (s_previewing) endPreview();
  releaseThemeResources();
  s_fs = fs;
  theme::ThemeSpec t = theme::builtinOrDefault(id);
  for (auto& f : s_fmt) f = ImageFormat::None;
  applyCardTxt(fs, t);  // sem cartão (fs nulo): só o embutido
  setActive(t);
  if (!fs) return;
  for (size_t i = 0; i < theme::kSlotCount; ++i) s_fmt[i] = probeImage(ImageSlot(i));
}

void beginPreview(const theme::ThemeSpec& t) {
  if (!s_previewing) s_saved = s_active;
  s_previewing = true;
  setActive(t);
}

void endPreview() {
  if (!s_previewing) return;
  setActive(s_saved);
  s_previewing = false;
}

bool hasThemeImage(ImageSlot s) { return !s_previewing && s_fmt[size_t(s)] != ImageFormat::None; }

bool drawThemeImage(lgfx::LovyanGFX& g, ImageSlot s, int16_t x, int16_t y, int16_t maxW, int16_t maxH, int16_t offX,
                    int16_t offY) {
  if (!hasThemeImage(s)) return false;
  return drawImageFile(g, s, x, y, maxW, maxH, offX, offY);
}

bool drawThemeIcon(lgfx::LovyanGFX& g, ImageSlot s, int16_t x, int16_t y) {
  const int i = s == ImageSlot::BookIcon ? 0 : (s == ImageSlot::CollectionIcon ? 1 : -1);
  if (i < 0 || !hasThemeImage(s) || s_iconFailed[i]) return false;
  if (!s_icon[i]) {
    auto* spr = new (std::nothrow) lgfx::LGFX_Sprite();
    if (!spr || !spr->createSprite(24, 24)) {
      delete spr;
      s_iconFailed[i] = true;
      return false;
    }
    spr->fillScreen(pal().panel);
    if (!drawImageFile(*spr, s, 0, 0)) {
      spr->deleteSprite();
      delete spr;
      s_iconFailed[i] = true;
      return false;
    }
    s_icon[i] = spr;
  }
  s_icon[i]->pushSprite(&g, x, y);
  return true;
}

theme::ReadingPalette readingColors(const store::Settings& s) { return theme::readingPalette(s.readingColors, s_active); }

}  // namespace cyd::ui
