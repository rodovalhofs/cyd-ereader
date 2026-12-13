#include "layout/Layout.h"

// Quebra gulosa e paginação — ADR-0005 §3 e §4.
// Sem heap e sem exceções. Pilha: nextLine ~0,5 KB (palavra em análise para a hifenização);
// pageBackward ~0,2 KB (anel de inícios de linha) + a Page do chamador.
//
// Deslocamentos normalizados: Line.start é o deslocamento do 1º item desenhável da linha (pula espaços
// do começo; no TxtFlow, linhas em branco entre blocos não geram item) e Line.end é o início normalizado
// da linha seguinte (o 1º item não-espaço depois da linha). Assim cada linha tem UM deslocamento, seja
// alcançada pelo encadeamento (fim da linha anterior), seja por blockStartAtOrBefore — condição para a
// ida e a volta concordarem e para o histórico repetir páginas por deslocamento.

namespace cyd::layout {
namespace {

constexpr char32_t kSoftHyphen = 0x00AD;
constexpr uint8_t kMaxWord = 48;   // maior palavra entregue ao Hyphenator (as maiores não são hifenizadas)
constexpr uint8_t kMaxBreaks = 16;
constexpr flow::Offset kStartProbe = 256;  // até onde atStart sonda o 1º item (BOM, linhas em branco)

inline bool isBreakSpace(char32_t cp) { return cp == U' ' || cp == U'\t'; }

inline uint32_t advanceOf(const font::FontMetrics& fm, const flow::Item& it) {
  return glyphAdvance(fm, it.cp, itemBold(it));
}

constexpr uint16_t kQuoteInset = 16;  // recuo da citação, dos dois lados (px)
constexpr uint16_t kListInset = 12;   // recuo do item de lista à esquerda (px)

inline uint32_t contentWidth(const Params& p) {
  const uint32_t m = static_cast<uint32_t>(p.marginL) + p.marginR;
  return p.width > m ? p.width - m : 0;
}

// Geometria vertical comum à ida e à volta: as duas PRECISAM usar exatamente a mesma conta.
struct VGeom {
  uint32_t top, avail, lh, adv;
  VGeom(const Params& p, const font::FontMetrics& fm) {
    top = p.marginT;
    const uint32_t used = static_cast<uint32_t>(p.marginT) + p.marginB;
    avail = p.height > used ? p.height - used : 0;
    lh = fm.lineHeight();
    adv = lh * p.lineSpacingPct / 100u;
    if (adv == 0) adv = 1;
    params = &p;
  }
  // Acréscimo de altura ao pôr `cur` depois de uma linha do bloco `prev` (de altura prevH: > 0 é ilustração)
  // na mesma página.
  uint32_t step(flow::BlockKind prev, uint16_t prevH, const Line& cur) const {
    return (prevH ? prevH : adv) + gapBefore(*params, static_cast<uint16_t>(lh), prev, cur);
  }
  uint32_t height(uint16_t h) const { return h ? h : lh; }
  const Params* params;
};

inline uint8_t sat8(uint32_t v) { return v > 255 ? 255 : static_cast<uint8_t>(v); }
inline uint16_t sat16(uint32_t v) { return v > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(v); }

// Lê a partir da posição atual do fluxo até o 1º item que não é espaço.
Status firstNonSpace(flow::FlowSource& f, flow::Item& it) {
  for (;;) {
    it = f.next();
    if (it.kind == flow::ItemKind::End) return f.lastError();
    if (it.kind == flow::ItemKind::Char && isBreakSpace(it.cp)) continue;
    return Status::Ok;
  }
}

// true se não há nenhum item desenhável a partir de `pos`.
Status atFlowEnd(flow::FlowSource& f, flow::Offset pos, bool& atEnd) {
  atEnd = true;
  if (pos >= f.size()) return Status::Ok;
  Status st = f.seek(pos);
  if (st == Status::End) return Status::Ok;
  if (st != Status::Ok) return st;
  flow::Item it;
  st = firstNonSpace(f, it);
  if (st != Status::Ok) return st;
  atEnd = it.kind == flow::ItemKind::End;
  return Status::Ok;
}

// Início do bloco que contém pos; dentro de uma legenda absorvida, o da imagem dona (a unidade é um bloco só).
flow::Offset blockStart(flow::FlowSource& f, const Params& p, flow::Offset pos) {
  const flow::Offset b = f.blockStartAtOrBefore(pos);
  return p.images ? p.images->ownerOf(b) : b;
}

// Linha de ilustração: consome o bloco de imagem e a legenda absorvida (até o BlockEnd em capEnd).
Status imageLine(flow::FlowSource& f, const flow::Item& first, const ImageBox& box, Line& out) {
  out.start = first.offset;
  out.block = first.block;
  out.width = box.w;
  out.height = box.h ? box.h : 1;
  out.lastOfBlock = true;
  for (;;) {
    const flow::Item it = f.next();
    if (it.kind == flow::ItemKind::End) {
      if (f.lastError() != Status::Ok) return f.lastError();
      out.end = it.offset;
      return Status::Ok;
    }
    if (it.kind == flow::ItemKind::BlockEnd && it.offset >= box.capEnd) {
      flow::Item n;
      const Status st = firstNonSpace(f, n);
      if (st != Status::Ok) return st;
      out.end = n.offset;
      return Status::Ok;
    }
  }
}

// true se não há conteúdo antes de `start` (0, BOM ou só linhas em branco no começo do arquivo).
Status atFlowStart(flow::FlowSource& f, flow::Offset start, bool& atStart) {
  atStart = start == 0;
  if (atStart || start > kStartProbe) return Status::Ok;
  Status st = f.seek(0);
  if (st != Status::Ok) return st;
  flow::Item it;
  st = firstNonSpace(f, it);
  if (st != Status::Ok) return st;
  atStart = it.offset >= start;
  return Status::Ok;
}

}  // namespace

ImageFit fitImage(uint16_t natW, uint16_t natH, uint16_t maxW, uint16_t maxH) {
  if (!natW || !natH || !maxW || !maxH) return ImageFit{0, 0};
  uint32_t w = 2u * natW < maxW ? 2u * natW : maxW;
  uint32_t h = (uint32_t(natH) * w + natW / 2u) / natW;
  if (h > maxH) {
    h = maxH;
    w = (uint32_t(natW) * h + natH / 2u) / natH;
  }
  return ImageFit{static_cast<uint16_t>(w ? w : 1), static_cast<uint16_t>(h ? h : 1)};
}

uint16_t glyphAdvance(const font::FontMetrics& fm, char32_t cp, bool bold) {
  if (cp == kSoftHyphen) return 0;
  if (cp == U'\t') cp = U' ';
  const uint16_t a = fm.advance(cp);
  return (bold && cp != U' ') ? static_cast<uint16_t>(a + 1) : a;
}

LineBox lineBox(const Params& p, flow::BlockKind k, bool firstOfBlock, bool continuation) {
  const uint32_t cw = contentWidth(p);
  uint32_t left = 0, right = 0;
  LineBox b{};
  switch (k) {
    case flow::BlockKind::Quote:
      if (cw > 6u * kQuoteInset) left = right = kQuoteInset;
      b.justify = p.justify;
      break;
    case flow::BlockKind::ListItem:
      if (cw > 6u * kListInset) left = kListInset;
      b.justify = p.justify;
      break;
    case flow::BlockKind::Paragraph:
      b.justify = p.justify;
      break;
    default:  // títulos, régua, imagem
      b.center = true;
      break;
  }
  const uint32_t area = cw - left - right;
  const bool indentable = k == flow::BlockKind::Paragraph || k == flow::BlockKind::Quote;
  const uint32_t indent = (indentable && firstOfBlock && !continuation && p.indentPx < area) ? p.indentPx : 0;
  b.left = static_cast<uint16_t>(left);
  b.indent = static_cast<uint16_t>(indent);
  b.avail = static_cast<uint16_t>(area - indent);
  return b;
}

uint16_t gapBefore(const Params& p, uint16_t lh, flow::BlockKind prev, const Line& cur) {
  if (!cur.firstOfBlock || cur.continuation) return 0;
  using flow::BlockKind;
  const auto special = [](BlockKind k) { return k == BlockKind::Rule || k == BlockKind::Image; };
  uint32_t g = 0;
  if (flow::isHeading(cur.block)) g = flow::isHeading(prev) ? lh / 4u : lh;
  else if (flow::isHeading(prev)) g = lh / 2u;
  else if (special(cur.block) || special(prev)) g = lh / 2u;
  else if ((cur.block == BlockKind::Quote) != (prev == BlockKind::Quote) ||
           (cur.block == BlockKind::ListItem) != (prev == BlockKind::ListItem))
    g = lh / 4u;
  return static_cast<uint16_t>(g > p.paragraphGapPx ? g : p.paragraphGapPx);
}

Status startsBlock(flow::FlowSource& f, flow::Offset lineStart, bool& out) {
  out = false;
  const flow::Offset b = f.blockStartAtOrBefore(lineStart);
  if (f.lastError() != Status::Ok) return f.lastError();
  if (b == lineStart) {
    out = true;
    return Status::Ok;
  }
  Status st = f.seek(b);
  if (st != Status::Ok) return st == Status::End ? Status::Ok : st;
  flow::Item it;
  st = firstNonSpace(f, it);
  if (st != Status::Ok) return st;
  out = it.offset >= lineStart;  // nada desenhável entre o início do bloco e lineStart
  return Status::Ok;
}

Status nextLine(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Hyphenator& hy,
                flow::Offset start, bool firstOfBlock, Line& out) {
  out = Line{};
  out.start = start;
  out.end = start;
  out.firstOfBlock = firstOfBlock;
  Status st = f.seek(start);
  if (st != Status::Ok) return st;

  uint32_t avail = 0;  // definido no 1º item desenhável (depende do tipo do bloco e da continuação)

  uint32_t x = 0;               // largura comprometida (até o fim da última palavra aceita)
  uint32_t spaces = 0;          // espaços internos comprometidos
  bool committed = false;       // já há palavra aceita na linha
  uint32_t padW = 0, padN = 0;  // espaços pendentes depois da última palavra aceita
  bool started = false;         // já houve item desenhável (ou BlockEnd)

  bool inWord = false;
  flow::Offset wordStart = start;
  uint32_t wordW = 0;
  char32_t wcp[kMaxWord];
  bool wbold[kMaxWord];
  flow::Offset woff[kMaxWord];
  uint8_t wlen = 0;
  bool wordTooLong = false;

  for (;;) {
    const flow::Item it = f.next();
    if (it.kind == flow::ItemKind::End) {
      if (f.lastError() != Status::Ok) return f.lastError();
      if (!started) return Status::End;  // nada (ou só espaços) até o fim
      out.end = it.offset;
      out.lastOfBlock = true;
      break;
    }
    if (it.kind == flow::ItemKind::BlockEnd) {
      if (!started) out.start = it.offset;  // parágrafo vazio (fluxos que o emitem): linha vazia
      out.lastOfBlock = true;
      flow::Item n;  // início normalizado da próxima linha
      st = firstNonSpace(f, n);
      if (st != Status::Ok) return st;
      out.end = n.offset;
      break;
    }
    const char32_t cp = it.cp;
    if (isBreakSpace(cp)) {
      if (inWord) {  // a palavra coube (cada caractere foi conferido ao entrar)
        x += padW + wordW;
        spaces += padN;
        padW = padN = 0;
        committed = true;
        inWord = false;
      }
      if (committed) {  // espaços no começo da linha não contam nem são desenhados
        padW += advanceOf(fm, it);
        ++padN;
      }
      continue;
    }
    if (!started) {
      ImageBox box;
      if (firstOfBlock && p.images && it.block == flow::BlockKind::Image && p.images->boxAt(it.offset, box))
        return imageLine(f, it, box, out);
      started = true;
      out.start = it.offset;
      out.block = it.block;
      out.continuation = firstOfBlock && it.continuation;
      avail = lineBox(p, it.block, firstOfBlock, out.continuation).avail;
    }
    const uint32_t w = advanceOf(fm, it);
    if (!inWord) {
      inWord = true;
      wordStart = it.offset;
      wordW = 0;
      wlen = 0;
      wordTooLong = false;
    }
    const uint32_t base = committed ? x + padW : 0;
    if (base + wordW + w <= avail) {
      wordW += w;
      if (wlen < kMaxWord) {
        wcp[wlen] = cp;
        wbold[wlen] = itemBold(it);
        woff[wlen] = it.offset;
        ++wlen;
      } else {
        wordTooLong = true;
      }
      continue;
    }

    // Transbordou em `cp`. 1) Hifenização: o Hyphenator precisa da palavra inteira.
    const flow::Offset overflowAt = it.offset;
    const flow::Offset overflowNext = it.nextOffset;
    if (!wordTooLong) {
      if (wlen < kMaxWord) {
        wcp[wlen] = cp;
        wbold[wlen] = itemBold(it);
        woff[wlen] = it.offset;
        ++wlen;
      } else {
        wordTooLong = true;
      }
      bool more = true;
      while (more && !wordTooLong) {
        const flow::Item n = f.next();
        if (n.kind == flow::ItemKind::End && f.lastError() != Status::Ok) return f.lastError();
        if (n.kind != flow::ItemKind::Char || isBreakSpace(n.cp)) {
          more = false;
        } else if (wlen < kMaxWord) {
          wcp[wlen] = n.cp;
          wbold[wlen] = itemBold(n);
          woff[wlen] = n.offset;
          ++wlen;
        } else {
          wordTooLong = true;
        }
      }
      if (!wordTooLong && wlen > 1) {
        uint8_t brk[kMaxBreaks];
        const uint8_t nb = hy.breaks(wcp, wlen, brk, kMaxBreaks);
        for (uint8_t b = nb; b > 0; --b) {  // o ponto mais à direita que couber
          const uint8_t k = brk[b - 1];
          if (k == 0 || k >= wlen) continue;
          uint32_t pw = 0;
          for (uint8_t i = 0; i < k; ++i) pw += glyphAdvance(fm, wcp[i], wbold[i]);
          const bool explicitHyphen = wcp[k - 1] == U'-';
          const uint32_t hw = explicitHyphen ? 0 : glyphAdvance(fm, U'-', wbold[k - 1]);
          if (base + pw + hw <= avail) {
            out.end = woff[k];
            out.width = sat16(base + pw + hw);
            out.spaces = sat8(committed ? spaces + padN : 0);
            out.hyphenated = !explicitHyphen;
            return Status::Ok;
          }
        }
      }
    }
    // 2) Sem hifenização: a palavra vai inteira para a próxima linha...
    if (committed) {
      out.end = wordStart;
      out.width = sat16(x);
      out.spaces = sat8(spaces);
      return Status::Ok;
    }
    // 3) ...a menos que seja maior que a linha: corte forçado (RF-06).
    if (wordW > 0) {
      out.end = overflowAt;
      out.width = sat16(wordW);
      return Status::Ok;
    }
    // Um único glifo mais largo que a linha inteira: entra assim mesmo (garante progresso).
    out.width = sat16(w);
    st = f.seek(overflowNext);
    if (st != Status::Ok && st != Status::End) return st;
    flow::Item n;
    st = firstNonSpace(f, n);
    if (st != Status::Ok) return st;
    out.end = n.offset;
    if (n.kind == flow::ItemKind::BlockEnd) {  // o bloco acaba aqui: a linha o consome
      out.lastOfBlock = true;
      st = firstNonSpace(f, n);
      if (st != Status::Ok) return st;
      out.end = n.offset;
    }
    return Status::Ok;
  }

  if (inWord) {
    x += padW + wordW;
    spaces += padN;
  }
  out.width = sat16(x);
  out.spaces = sat8(spaces);
  return Status::Ok;
}

Status pageFrom(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Hyphenator& hy,
                flow::Offset start, bool firstOfBlock, flow::Offset stopAt, Page& out) {
  out.start = start;
  out.end = start;
  out.count = 0;
  out.atStart = false;
  out.atEnd = false;

  const VGeom g(p, fm);
  flow::Offset cur = start;
  bool fob = firstOfBlock;
  uint32_t y = g.top;
  bool nextExists = false;  // parou diante de uma linha que existe: não é o fim
  Status st = Status::Ok;
  while (out.count < kMaxLines && cur < stopAt) {
    Line l;
    st = nextLine(f, fm, p, hy, cur, fob, l);
    if (st == Status::End) {
      out.atEnd = true;
      break;
    }
    if (st != Status::Ok) return st;
    if (l.start >= stopAt) {
      nextExists = true;
      break;
    }
    if (out.count > 0) {
      const Line& prev = out.lines[out.count - 1];
      const uint32_t ny = y + g.step(prev.block, prev.height, l);
      if (ny - g.top + g.height(l.height) > g.avail) {
        nextExists = true;
        break;
      }
      y = ny;
    } else {
      out.start = l.start;
    }
    l.y = sat16(y);
    out.lines[out.count++] = l;
    cur = l.end;
    fob = l.lastOfBlock;
  }
  out.end = cur;
  if (out.count == 0) return Status::End;
  if (!out.atEnd && !nextExists) {
    st = atFlowEnd(f, cur, out.atEnd);
    if (st != Status::Ok) return st;
  }
  return atFlowStart(f, out.start, out.atStart);
}

Status pageForward(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Hyphenator& hy,
                   flow::Offset start, Page& out) {
  bool fob = false;
  const Status st = startsBlock(f, start, fob);
  if (st != Status::Ok) return st;
  return pageFrom(f, fm, p, hy, start, fob, kNoStop, out);
}

// ADR-0005 §4, sem histórico. Recua bloco a bloco a partir do bloco que contém end-1, gera as linhas
// canônicas de cada bloco (guardando só as últimas kMaxLines, as únicas que podem entrar na página) e
// escolhe, de trás para a frente, o início `s` mais cedo cuja janela [s, end) cabe — com a mesma conta
// de altura de pageFrom (VGeom). Depois monta a página com pageFrom(s, ..., stopAt = end).
Status pageBackward(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Hyphenator& hy,
                    flow::Offset end, Page& out) {
  if (end == 0) return Status::End;
  const VGeom g(p, fm);

  // Anel das últimas linhas do trecho: início, abre bloco, tipo e continuação (a conta de altura precisa
  // do tipo da linha anterior e da linha em si — VGeom::step).
  flow::Offset ringStart[kMaxLines];
  bool ringFob[kMaxLines];
  flow::BlockKind ringKind[kMaxLines];
  bool ringCont[kMaxLines];
  uint16_t ringH[kMaxLines];

  flow::Offset target = end;   // fim efetivo (= end se end for início de linha normalizado)
  flow::Offset spanEnd = end;  // as linhas do trecho em análise começam antes de spanEnd
  flow::Offset b = blockStart(f, p, end - 1);
  if (f.lastError() != Status::Ok) return f.lastError();
  bool firstSpan = true;

  uint32_t n = 0;              // linhas na janela
  uint32_t h = 0;              // altura da janela
  flow::Offset s = end;        // início da janela
  bool sFob = false;
  Line sLine{};                // 1ª linha da janela (para a conta do espaço antes dela)
  bool done = false;

  while (!done) {
    if (b >= spanEnd) return Status::Corrupt;  // FlowSource fora do contrato (evita laço infinito)
    // Linhas canônicas que começam em [b, spanEnd).
    uint32_t c = 0;
    flow::Offset cur = b;
    bool fob = true;
    for (;;) {
      Line l;
      Status st = nextLine(f, fm, p, hy, cur, fob, l);
      if (st == Status::End) {
        if (firstSpan) target = cur;  // end depois do conteúdo: a página termina no fim
        break;
      }
      if (st != Status::Ok) return st;
      if (l.start >= spanEnd) break;
      if (firstSpan && l.end > end) {  // end não era início de linha: para no último início antes dele
        target = l.start;
        break;
      }
      ringStart[c % kMaxLines] = l.start;
      ringFob[c % kMaxLines] = l.firstOfBlock;
      ringKind[c % kMaxLines] = l.block;
      ringCont[c % kMaxLines] = l.continuation;
      ringH[c % kMaxLines] = l.height;
      ++c;
      cur = l.end;
      fob = l.lastOfBlock;
      if (cur >= spanEnd) break;
    }
    firstSpan = false;
    // Estende a janela para trás com as linhas deste trecho (da última para a primeira).
    const uint32_t keep = c < kMaxLines ? c : kMaxLines;
    for (uint32_t k = 0; k < keep; ++k) {
      const uint32_t idx = (c - 1 - k) % kMaxLines;
      if (n == 0) {
        n = 1;
        h = g.height(ringH[idx]);
      } else {
        const uint32_t nh = h + g.step(ringKind[idx], ringH[idx], sLine);  // a antiga 1ª linha ganha o seu espaçamento
        if (n >= kMaxLines || nh > g.avail) {
          done = true;
          break;
        }
        h = nh;
        ++n;
      }
      s = ringStart[idx];
      sFob = ringFob[idx];
      sLine.firstOfBlock = sFob;
      sLine.block = ringKind[idx];
      sLine.continuation = ringCont[idx];
    }
    if (done || n >= kMaxLines || b == 0) break;
    spanEnd = b;
    b = blockStart(f, p, b - 1);
    if (f.lastError() != Status::Ok) return f.lastError();
  }
  if (n == 0) return Status::End;

  Status st = pageFrom(f, fm, p, hy, s, sFob, target, out);
  if (st != Status::Ok) return st;
  return out.end == target ? Status::Ok : Status::Corrupt;
}

Status lineStartContaining(flow::FlowSource& f, const font::FontMetrics& fm, const Params& p, const Hyphenator& hy,
                           flow::Offset pos, flow::Offset& lineStart) {
  // ADR-0005 §4 "Abrir em pos": volta ao início do bloco e gera linhas até a que contém pos.
  // pos num trecho sem item (espaços, linhas em branco) -> a linha seguinte; depois da última linha ->
  // a última linha. Nenhuma linha -> End.
  flow::Offset cur = blockStart(f, p, pos);
  if (f.lastError() != Status::Ok) return f.lastError();
  lineStart = cur;
  bool fob = true;
  bool found = false;
  for (;;) {
    Line l;
    Status st = nextLine(f, fm, p, hy, cur, fob, l);
    if (st == Status::End && !found && cur > 0) {
      // Só espaço em branco do início do bloco até o fim do texto: a última linha do bloco anterior.
      const flow::Offset prev = blockStart(f, p, cur - 1);
      if (f.lastError() != Status::Ok) return f.lastError();
      if (prev >= cur) return Status::Corrupt;
      cur = prev;
      continue;
    }
    if (st == Status::End) return found ? Status::Ok : Status::End;
    if (st != Status::Ok) return st;
    found = true;
    lineStart = l.start;
    if (pos < l.end) return Status::Ok;
    cur = l.end;
    fob = l.lastOfBlock;
  }
}

}  // namespace cyd::layout
