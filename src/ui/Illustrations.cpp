#include "ui/Illustrations.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <stdlib.h>

#include <memory>

#include "diag/ClipBox.h"
#include "epub/EpubFlow.h"
#include "hal/CydDisplay.h"
#include "store/BookFiles.h"
#include "ui/EpubBook.h"
#include "ui/ReadingFont.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {
constexpr uint8_t kMaxCapLines = 3;
constexpr uint16_t kCapGap = 4;  // entre a imagem e a legenda
constexpr size_t kCapBytes = 192;
// PNG (pngle da LovyanGFX): ~44,5 KB num bloco só + linha de varredura (4 B/px; 8 B/px em RGBA de 16 bits, que
// come parte da folga) + folga para o resto do laço. Sem isso no maior bloco livre, fica o quadro com a legenda (medir com as linhas IMG).
constexpr uint32_t kPngDecoder = 46u * 1024;
constexpr uint32_t kPngSlack = 16u * 1024;

uint16_t textWidth(const layout::Params& p) {
  const uint32_t m = uint32_t(p.marginL) + p.marginR;
  return uint16_t(p.width > m ? p.width - m : 0);
}

// Recorte = o atual ∩ r, restaurado no fim: no "shot" o sprite da captura só tem memória na faixa recortada
// (ver ReaderScreen::drawCoverPage).
struct ClipScope {
  lgfx::LovyanGFX& g;
  diag::ClipBox prev{};
  bool empty = true;
  ClipScope(lgfx::LovyanGFX& gfx, const diag::ClipBox& r) : g(gfx) {
    g.getClipRect(&prev.x, &prev.y, &prev.w, &prev.h);
    const diag::ClipBox c = diag::intersectClip(prev, r);
    empty = c.empty();
    if (!empty) g.setClipRect(c.x, c.y, c.w, c.h);
  }
  ~ClipScope() { g.setClipRect(prev.x, prev.y, prev.w, prev.h); }
};
}  // namespace

void Illustrations::clear() {
  free(e_);
  e_ = nullptr;
  n_ = 0;
}

void Illustrations::load(EpubBook& book) {
  clear();
  if (!book.illustrations() || !book.hasChapter()) return;
  auto* tmp = static_cast<epub::ChapterImage*>(malloc(sizeof(epub::ChapterImage) * epub::kMaxImages));
  if (!tmp) return;
  uint16_t n = 0, k = 0;
  if (book.chapterImages(tmp, epub::kMaxImages, n) != Status::Ok) n = 0;
  for (uint16_t i = 0; i < n; ++i)
    if (tmp[i].fmt != epub::ImageFormat::None && tmp[i].w && tmp[i].h) ++k;
  if (k) e_ = static_cast<Entry*>(malloc(sizeof(Entry) * k));
  if (e_) {
    for (uint16_t i = 0; i < n; ++i)
      if (tmp[i].fmt != epub::ImageFormat::None && tmp[i].w && tmp[i].h) e_[n_++] = Entry{tmp[i], 0, 0, 0, 0};
  }
  free(tmp);
}

void Illustrations::fit(const layout::Params& p, flow::FlowSource& flow, lgfx::LovyanGFX& g) {
  if (!n_) return;
  g.setFont(uiFontSmall());
  capLh_ = uint16_t(g.fontHeight());
  const uint16_t tw = textWidth(p);
  const uint32_t used = uint32_t(p.marginT) + p.marginB;
  const uint16_t pageH = uint16_t(p.height > used ? p.height - used : 0);
  char cap[kCapBytes];
  for (uint16_t i = 0; i < n_; ++i) {
    Entry& e = e_[i];
    e.capLines = 0;
    e.capEnd = e.im.capEnd;
    size_t n = epub::imageCaption(flow, e.im.start, e.capEnd, cap, sizeof cap);
    // <figcaption> maior que kMaxCapLines: volta ao texto corrido (lida inteira, como sem ilustrações) e fica o alt.
    if (n && e.capEnd &&
        (n + 4 >= sizeof cap ||
         drawLines(g, cap, 0, 0, int16_t(tw), kMaxCapLines + 1, int16_t(capLh_), false) > kMaxCapLines * capLh_)) {
      e.capEnd = 0;
      n = epub::imageCaption(flow, e.im.start, 0, cap, sizeof cap);
    }
    if (n) e.capLines = uint8_t(drawLines(g, cap, 0, 0, int16_t(tw), kMaxCapLines, int16_t(capLh_), false) / capLh_);
    const uint16_t ch = captionH(e);
    const layout::ImageFit f = layout::fitImage(e.im.w, e.im.h, tw, uint16_t(pageH > ch ? pageH - ch : 0));
    e.w = f.w;
    e.h = f.h;
  }
}

bool Illustrations::isPng(int idx) const { return idx >= 0 && idx < n_ && e_[idx].im.fmt == epub::ImageFormat::Png; }

bool Illustrations::pngOn(const layout::Page& page) const {
  for (uint8_t i = 0; i < page.count; ++i)
    if (page.lines[i].height && isPng(find(page.lines[i].start))) return true;
  return false;
}

uint16_t Illustrations::captionH(const Entry& e) const {
  return e.capLines ? uint16_t(kCapGap + e.capLines * capLh_) : 0;
}

int Illustrations::find(flow::Offset start) const {
  for (uint16_t i = 0; i < n_; ++i)
    if (e_[i].im.start == start) return e_[i].w ? int(i) : -1;
  return -1;
}

bool Illustrations::boxAt(flow::Offset start, layout::ImageBox& out) const {
  const int k = find(start);
  if (k < 0) return false;
  const Entry& e = e_[k];
  out = layout::ImageBox{e.w, uint16_t(e.h + captionH(e)), e.capEnd};
  return true;
}

flow::Offset Illustrations::ownerOf(flow::Offset b) const {
  for (uint16_t i = 0; i < n_; ++i) {
    const Entry& e = e_[i];
    if (e.w && e.capEnd && b > e.im.start && b < e.capEnd) return e.im.start;
  }
  return b;
}

bool Illustrations::decode(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, const Entry& e, int16_t x,
                           int16_t y, int16_t w, int16_t h, bool full) {
  char path[store::kBookPathMax];
  store::bookImagePath(id, e.im.key, path);
  std::unique_ptr<store::File> f = fs.open(path, store::OpenMode::Read);
  const uint32_t free0 = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  const uint32_t big0 = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  const bool png = e.im.fmt == epub::ImageFormat::Png;
  const bool room = !png || big0 >= kPngDecoder + 4u * e.im.w + kPngSlack;
  const uint32_t t0 = millis();
  bool ok = false;
  if (f && room) {
    StoreDataWrapper wrap;
    wrap.attach(f.get());
    // Na página: escala exata (largura do texto, no máximo 2x); em tela cheia: zoom 0 = caber em 240x320.
    const float z = full ? 0.0f : float(w) / float(e.im.w);
    const lgfx::datum_t d = full ? lgfx::datum_t::middle_center : lgfx::datum_t::top_left;
    ok = png ? g.drawPng(&wrap, x, y, w, h, 0, 0, z, z, d) : g.drawJpg(&wrap, x, y, w, h, 0, 0, z, z, d);
    if (png) g.releasePngMemory();  // o pngle da LovyanGFX fica alocado se não liberar
    wrap.attach(nullptr);
  }
  log_i("IMG fmt=%s nat=%ux%u des=%dx%d ext=%ums dec=%lums heap=%lu/%lu->%lu/%lu %s", png ? "png" : "jpg",
        unsigned(e.im.w), unsigned(e.im.h), int(full ? 240 : w), int(full ? 320 : h), unsigned(e.im.extMs),
        (unsigned long)(millis() - t0), (unsigned long)free0, (unsigned long)big0,
        (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT),
        (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
        ok ? "ok" : !f ? "sem_arquivo" : !room ? "sem_memoria" : "falhou");
  return ok;
}

void Illustrations::draw(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, flow::FlowSource& flow,
                         const layout::Page& page, const layout::Params& p, uint16_t maxY,
                         const theme::ReadingPalette& pal) {
  const uint16_t tw = textWidth(p);
  for (uint8_t i = 0; i < page.count; ++i) {
    const layout::Line& l = page.lines[i];
    if (!l.height || l.y >= maxY) continue;
    const int k = find(l.start);
    if (k < 0) continue;
    const Entry& e = e_[k];
    const int16_t x = int16_t(p.marginL + (tw - e.w) / 2), y = int16_t(l.y);
    ClipScope clip(g, diag::ClipBox{0, 0, hal::CydDisplay::kW, int32_t(maxY < hal::CydDisplay::kH ? maxY : hal::CydDisplay::kH)});
    if (clip.empty) return;
    if (!decode(g, fs, id, e, x, y, int16_t(e.w), int16_t(e.h), false)) {
      // Quebrada ou sem memória para o PNG: quadro no lugar, a legenda continua embaixo.
      g.fillRect(x, y, e.w, e.h, pal.bg);
      g.drawRect(x, y, e.w, e.h, pal.muted);
      g.setFont(uiFontSmall());
      g.setTextColor(pal.muted, pal.bg);
      g.setTextDatum(lgfx::textdatum_t::middle_center);
      if (e.h > capLh_ + 4) g.drawString(str::kImagePlaceholder, x + e.w / 2, y + e.h / 2);
      g.setTextDatum(lgfx::textdatum_t::top_left);
    }
    char cap[kCapBytes];
    if (e.capLines && epub::imageCaption(flow, e.im.start, e.capEnd, cap, sizeof cap)) {
      g.setFont(uiFontSmall());
      g.setTextColor(pal.fg, pal.bg);
      g.setTextDatum(lgfx::textdatum_t::top_center);
      drawLines(g, cap, int16_t(p.marginL + tw / 2), int16_t(y + e.h + kCapGap), int16_t(tw), kMaxCapLines,
                int16_t(capLh_));
      g.setTextDatum(lgfx::textdatum_t::top_left);
    }
  }
}

int Illustrations::hit(const layout::Page& page, const layout::Params& p, int16_t x, int16_t y) const {
  const uint16_t tw = textWidth(p);
  for (uint8_t i = 0; i < page.count; ++i) {
    const layout::Line& l = page.lines[i];
    const int k = l.height ? find(l.start) : -1;
    if (k < 0) continue;
    const int16_t x0 = int16_t(p.marginL + (tw - e_[k].w) / 2);
    if (x >= x0 && x < x0 + e_[k].w && y >= l.y && y < l.y + l.height) return k;  // imagem ou legenda
  }
  return -1;
}

void Illustrations::drawFull(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, int idx,
                             const theme::ReadingPalette& pal) {
  if (idx < 0 || idx >= n_) return;
  ClipScope clip(g, diag::ClipBox{0, 0, hal::CydDisplay::kW, hal::CydDisplay::kH});
  if (clip.empty) return;
  g.fillRect(0, 0, hal::CydDisplay::kW, hal::CydDisplay::kH, pal.bg);
  if (!decode(g, fs, id, e_[idx], 0, 0, hal::CydDisplay::kW, hal::CydDisplay::kH, true)) {
    g.setFont(uiFontSmall());
    g.setTextColor(pal.muted, pal.bg);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.drawString(str::kImagePlaceholder, hal::CydDisplay::kW / 2, hal::CydDisplay::kH / 2);
    g.setTextDatum(lgfx::textdatum_t::top_left);
  }
}

}  // namespace cyd::ui
