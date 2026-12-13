#include "layout/PageText.h"

namespace cyd::layout {
namespace {

constexpr char32_t kSoftHyphen = 0x00AD;
constexpr char32_t kReplacement = 0xFFFD;

// Posição dos glifos de UMA linha, item a item — a mesma conta no caminho antigo e no cache.
// Geometria horizontal: lineBox (recuo do bloco, recuo de 1ª linha, centralização). Justificação: o espaço que
// sobra é dividido entre os espaços internos (as contas do layout excluem os espaços do começo e do fim).
class LineCursor {
 public:
  LineCursor(const font::FontMetrics& fm, const Params& p, const Line& line) : fm_(&fm), spaces_(line.spaces) {
    const LineBox b = lineBox(p, line.block, line.firstOfBlock, line.continuation);
    x_ = int32_t(p.marginL) + b.left + b.indent;
    if (b.center && b.avail > line.width) x_ += (int32_t(b.avail) - line.width) / 2;
    if (b.justify && !line.lastOfBlock && line.spaces > 0 && b.avail > line.width) extra_ = b.avail - line.width;
  }

  // true se o item desenha um glifo (glyph, gx, style); sempre avança o x.
  bool feed(const flow::Item& it, uint16_t& glyph, int32_t& gx, uint8_t& style) {
    const char32_t cp = it.cp;
    if (cp == U' ' || cp == U'	') {
      if (!seenWord_) return false;
      x_ += fm_->advance(U' ');
      if (extra_ && spaceIdx_ < spaces_) {
        x_ += (extra_ * (spaceIdx_ + 1)) / spaces_ - (extra_ * spaceIdx_) / spaces_;
      }
      ++spaceIdx_;
      return false;
    }
    const bool bold = itemBold(it);
    lastStyle_ = uint8_t((bold ? kGlyphBold : 0) | (it.style.italic ? kGlyphItalic : 0));
    if (cp == kSoftHyphen || cp < 0x20) return false;
    seenWord_ = true;
    char32_t g = cp;
    if (g > 0xFFFF || !fm_->has(g)) g = fm_->has(kReplacement) ? kReplacement : U'?';
    glyph = uint16_t(g);
    gx = x_;
    style = lastStyle_;
    x_ += glyphAdvance(*fm_, cp, bold);
    return true;
  }
  int32_t x() const { return x_; }
  uint8_t lastStyle() const { return lastStyle_; }  // estilo do '-' da hifenização

 private:
  const font::FontMetrics* fm_;  // ponteiro: o cursor é reatribuído a cada linha
  int32_t x_ = 0;
  int32_t extra_ = 0;
  uint8_t spaces_;
  uint8_t spaceIdx_ = 0;
  uint8_t lastStyle_ = 0;
  bool seenWord_ = false;
};

inline bool crosses(const Line& l, int32_t lh, int32_t y0, int32_t bandH) {
  return !(int32_t(l.y) + lh <= y0 || int32_t(l.y) >= y0 + bandH);
}

struct Builder {
  PageText& out;
  uint16_t cap;
  void add(LineText& lt, uint16_t glyph, int32_t gx, uint8_t style) {
    if (!lt.complete) return;
    if (gx < 0 || gx > 255) return;  // fora da tela (<= 256 px): não desenhado
    if (out.glyphCount >= cap) {
      lt.complete = false;
      return;
    }
    out.cp[out.glyphCount] = glyph;
    out.x[out.glyphCount] = uint8_t(gx);
    out.style[out.glyphCount] = style;
    ++out.glyphCount;
    ++lt.count;
  }
};

}  // namespace

Status buildPageText(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Page& page,
                     PageText& out, uint16_t maxGlyphs) {
  out.valid = false;
  out.start = page.start;
  out.end = page.end;
  out.lineCount = page.count;
  out.glyphCount = 0;
  if (maxGlyphs > kMaxPageGlyphs) maxGlyphs = kMaxPageGlyphs;
  Builder b{out, maxGlyphs};
  if (page.count == 0) {
    out.valid = true;
    return Status::Ok;
  }
  Status st = f.seek(page.lines[0].start);
  if (st != Status::Ok && st != Status::End) return st;

  uint8_t li = 0;
  auto open = [&](uint8_t i) {
    out.lines[i].first = out.glyphCount;
    out.lines[i].count = 0;
    out.lines[i].complete = true;
  };
  auto close = [&](uint8_t i, const LineCursor& c) {
    if (page.lines[i].hyphenated) b.add(out.lines[i], uint16_t(U'-'), c.x(), c.lastStyle());
  };
  open(0);
  LineCursor cur(fm, p, page.lines[0]);
  for (;;) {
    const flow::Item it = f.next();
    if (it.kind == flow::ItemKind::End) {
      if (f.lastError() != Status::Ok) return f.lastError();
      break;
    }
    if (it.offset >= page.end) break;
    while (li < page.count && it.offset >= page.lines[li].end) {
      close(li, cur);
      if (++li == page.count) break;
      open(li);
      cur = LineCursor(fm, p, page.lines[li]);
    }
    if (li == page.count) break;
    if (it.kind != flow::ItemKind::Char || it.offset < page.lines[li].start || page.lines[li].height) continue;
    uint16_t g;
    int32_t gx;
    uint8_t sty;
    if (cur.feed(it, g, gx, sty)) b.add(out.lines[li], g, gx, sty);
  }
  // Linhas que não receberam mais itens (fim do texto, linha vazia): fecha na ordem.
  while (li < page.count) {
    close(li, cur);
    if (++li == page.count) break;
    open(li);
    cur = LineCursor(fm, p, page.lines[li]);
  }
  out.valid = true;
  return Status::Ok;
}

Status drawLine(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Line& line, int16_t y0,
                GlyphSink& sink) {
  const Status st = f.seek(line.start);
  if (st != Status::Ok) return st == Status::End ? Status::Ok : st;
  const int16_t y = int16_t(int32_t(line.y) - y0);
  LineCursor cur(fm, p, line);
  for (;;) {
    const flow::Item it = f.next();
    if (it.kind != flow::ItemKind::Char || it.offset >= line.end) {
      if (it.kind == flow::ItemKind::End && f.lastError() != Status::Ok) return f.lastError();
      break;
    }
    uint16_t g;
    int32_t gx;
    uint8_t sty;
    if (cur.feed(it, g, gx, sty)) sink.glyph(g, int16_t(gx), y, sty);
  }
  if (line.hyphenated) sink.glyph(uint16_t(U'-'), int16_t(cur.x()), y, cur.lastStyle());
  return Status::Ok;
}

Status drawBand(const Page& page, const PageText* text, flow::FlowSource& f, const font::FontMetrics& fm,
                const Params& p, int16_t y0, uint16_t bandH, GlyphSink& sink) {
  const int32_t lh = fm.lineHeight();
  const bool cached = text && text->matches(page);
  for (uint8_t i = 0; i < page.count; ++i) {
    const Line& line = page.lines[i];
    if (line.height || !crosses(line, lh, y0, bandH)) continue;  // ilustração: desenhada por quem tem a imagem
    if (cached && text->lines[i].complete) {
      const LineText& lt = text->lines[i];
      const int16_t y = int16_t(int32_t(line.y) - y0);
      for (uint16_t k = lt.first, e = uint16_t(lt.first + lt.count); k < e; ++k)
        sink.glyph(text->cp[k], text->x[k], y, text->style[k]);
      continue;
    }
    const Status st = drawLine(f, fm, p, line, y0, sink);
    if (st != Status::Ok) return st;
  }
  return Status::Ok;
}

}  // namespace cyd::layout
