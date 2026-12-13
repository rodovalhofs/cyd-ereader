#include "epub/EpubFlow.h"

#include <cstring>

#include "text/Utf8.h"

namespace cyd::epub {
namespace {
constexpr flow::Offset kNone = 0xFFFFFFFFu;
// Distância máxima para reaproveitar um estado conhecido no seek (decodificar para a frente). Acima disso,
// voltar ao 0x1E anterior custa menos (<= kMaxBlockBytes para trás + até o alvo).
constexpr flow::Offset kReuse = 2 * kMaxBlockBytes;

inline flow::BlockKind kindOf(BlockType t) {
  return static_cast<flow::BlockKind>(static_cast<uint8_t>(t) - static_cast<uint8_t>(BlockType::Paragraph));
}
inline BlockType typeOf(uint8_t payload) {
  uint8_t t = payload & 0x1F;
  if (t < static_cast<uint8_t>(BlockType::Paragraph) || t > static_cast<uint8_t>(BlockType::Image))
    t = static_cast<uint8_t>(BlockType::Paragraph);  // tipo desconhecido (versão futura): parágrafo
  return static_cast<BlockType>(t);
}
}  // namespace

void EpubFlow::fail(Status st) {
  if (err_ == Status::Ok) err_ = st;
  curValid_ = false;
  markValid_ = false;
}

bool EpubFlow::readInto(uint8_t* dst, flow::Offset from, size_t n) {
  if (n == 0) return true;
  if (!file_.seek(from)) {
    fail(Status::IoError);
    return false;
  }
  size_t got = 0;
  while (got < n) {
    const int32_t r = file_.read(dst + got, n - got);
    if (r <= 0) {  // o tamanho foi conferido no open(): fim antes da hora também é erro
      fail(Status::IoError);
      return false;
    }
    got += static_cast<size_t>(r);
  }
  bytesRead_ += static_cast<uint32_t>(n);
  return true;
}

// Janela nova [start, start + want): a parte que já estava na janela antiga é movida (memmove) e só o resto
// vem do cartão — deslizar meia janela lê meia janela.
bool EpubFlow::loadWindow(flow::Offset start) {
  ++loads_;
  size_t want = bufLen_;
  if (start >= size_) {
    winStart_ = start;
    winLen_ = 0;
    return true;
  }
  if (want > size_ - start) want = size_ - start;
  const flow::Offset newEnd = start + static_cast<flow::Offset>(want);
  const flow::Offset oldEnd = winStart_ + static_cast<flow::Offset>(winLen_);
  flow::Offset ks = start > winStart_ ? start : winStart_;  // interseção [ks, ke)
  flow::Offset ke = newEnd < oldEnd ? newEnd : oldEnd;
  if (winLen_ == 0 || ks >= ke) ks = ke = start;
  if (ke > ks) std::memmove(buf_ + (ks - start), buf_ + (ks - winStart_), ke - ks);
  winStart_ = start;
  winLen_ = 0;
  if (!readInto(buf_, start, ks - start)) return false;
  if (!readInto(buf_ + (ke - start), ke, newEnd - ke)) return false;
  winLen_ = want;
  return true;
}

bool EpubFlow::loadFor(flow::Offset off) {
  if (err_ != Status::Ok) return false;  // erro já registrado: não insiste no cartão até o próximo seek
  const flow::Offset back = static_cast<flow::Offset>(bufLen_ / 2);
  const flow::Offset ahead = static_cast<flow::Offset>(bufLen_ / 8);
  flow::Offset start;
  if (winLen_ > 0 && off < winStart_) {
    // Andando para trás: a janela termina um pouco depois de off (o resto dela cobre o que vem antes).
    start = off + ahead + 1 > bufLen_ ? off + ahead + 1 - static_cast<flow::Offset>(bufLen_) : 0;
  } else {
    // Para a frente (ou 1ª carga): metade da janela fica atrás de off.
    start = off > back ? off - back : 0;
  }
  return loadWindow(start);
}

int EpubFlow::byteAt(flow::Offset off) {
  if (off >= size_) return -1;
  if (off - winStart_ >= winLen_) {  // sem sinal: cobre off < winStart_
    if (!loadFor(off)) return -1;
    if (off - winStart_ >= winLen_) return -1;
  }
  return buf_[off - winStart_];
}

bool EpubFlow::ensure(flow::Offset p, size_t n) {
  if (p >= size_) return false;
  flow::Offset end = p + static_cast<flow::Offset>(n);
  if (end > size_) end = size_;
  if (p >= winStart_ && end <= winStart_ + winLen_) return true;
  if (!loadFor(p)) return false;
  return p >= winStart_ && end <= winStart_ + winLen_;
}

Status EpubFlow::open() {
  opened_ = false;
  err_ = Status::Ok;
  size_ = 0;
  winStart_ = 0;
  winLen_ = 0;
  curValid_ = markValid_ = false;
  if (!buf_ || bufLen_ < kMinWindow) return err_ = Status::NoMemory;
  const uint32_t fsz = file_.size();
  if (fsz < kFlowHeaderSize) return err_ = Status::Corrupt;
  size_ = fsz;  // provisório, para a carga da janela
  if (!loadWindow(0)) {
    size_ = 0;
    return err_;
  }
  if (!parseFlowHeader(buf_, winLen_, hdr_) || fsz != kFlowHeaderSize + hdr_.bodySize) {
    size_ = 0;
    winLen_ = 0;
    return err_ = Status::Corrupt;
  }
  cur_ = State{};
  curValid_ = true;
  opened_ = true;
  return Status::Ok;
}

flow::Item EpubFlow::make(flow::ItemKind k, char32_t cp, flow::Offset off, flow::Offset nxt) const {
  flow::Item it{};
  it.kind = k;
  it.cp = cp;
  it.offset = off;
  it.nextOffset = nxt;
  it.block = kindOf(cur_.block);
  it.style.bold = (cur_.style & kStyleBold) != 0;
  it.style.italic = (cur_.style & kStyleItalic) != 0;
  it.continuation = cur_.continuation;
  return it;
}

void EpubFlow::applyMarker(uint8_t mark, uint8_t payload) {
  if (mark == kMarkBlock) {
    cur_.block = typeOf(payload);
    cur_.continuation = (payload & kContinuation) != 0;
    cur_.style = 0;
    cur_.hasContent = false;
    cur_.endEmitted = false;
  } else {
    cur_.style = payload & (kStyleBold | kStyleItalic);
  }
}

flow::Item EpubFlow::next() {
  if (!opened_ || err_ != Status::Ok) return make(flow::ItemKind::End, 0, size_, size_);
  for (;;) {
    const flow::Offset p = cur_.pos;
    if (p >= size_) {
      if (cur_.hasContent && !cur_.endEmitted) {
        cur_.endEmitted = true;
        return make(flow::ItemKind::BlockEnd, 0, size_, size_);
      }
      return make(flow::ItemKind::End, 0, size_, size_);
    }
    const int b = byteAt(p);
    if (b < 0) return make(flow::ItemKind::End, 0, size_, size_);  // erro de E/S (err_ gravado)
    if (b == kMarkBlock || b == kMarkStyle) {
      if (b == kMarkBlock && cur_.hasContent && !cur_.endEmitted) {
        cur_.endEmitted = true;  // o marcador fica para a próxima chamada
        return make(flow::ItemKind::BlockEnd, 0, p, p);
      }
      const int k = byteAt(p + 1);
      if (k < 0) {
        if (err_ != Status::Ok) return make(flow::ItemKind::End, 0, size_, size_);
        cur_.pos = size_;  // marcador cortado no fim (fora do formato): fim do corpo
        continue;
      }
      applyMarker(static_cast<uint8_t>(b), static_cast<uint8_t>(k));
      cur_.pos = p + 2;
      continue;
    }
    char32_t cp;
    flow::Offset len;
    if (b < 0x80) {
      cp = static_cast<char32_t>(b);
      len = 1;
    } else {
      if (!ensure(p, 4)) {
        if (err_ != Status::Ok) return make(flow::ItemKind::End, 0, size_, size_);
      }
      const size_t at = p - winStart_;
      size_t n = winLen_ - at;
      if (n > 4) n = 4;
      size_t used = 0;
      cp = text::decodeUtf8(buf_ + at, n, used);
      len = static_cast<flow::Offset>(used ? used : 1);
    }
    cur_.pos = p + len;
    if (cp < 0x20 || cp == 0x7F) continue;  // fora do formato: descartado
    cur_.hasContent = true;
    return make(flow::ItemKind::Char, cp, p, p + len);
  }
}

void EpubFlow::advanceTo(flow::Offset target) {
  while (cur_.pos < target) {
    const flow::Offset p = cur_.pos;
    const int b = byteAt(p);
    if (b < 0) return;  // fim ou erro (err_)
    if (b == kMarkBlock || b == kMarkStyle) {
      if (p + 2 > target) return;  // o alvo cai dentro do marcador: para nele
      const int k = byteAt(p + 1);
      if (k < 0) return;
      applyMarker(static_cast<uint8_t>(b), static_cast<uint8_t>(k));
      cur_.pos = p + 2;
      continue;
    }
    flow::Offset len = 1;
    if (b >= 0x80) {
      if (!ensure(p, 4) && err_ != Status::Ok) return;
      const size_t at = p - winStart_;
      size_t n = winLen_ - at;
      if (n > 4) n = 4;
      size_t used = 0;
      const char32_t cp = text::decodeUtf8(buf_ + at, n, used);
      len = static_cast<flow::Offset>(used ? used : 1);
      if (p + len > target) return;
      cur_.pos = p + len;
      if (cp >= 0x20 && cp != 0x7F) cur_.hasContent = true;
      continue;
    }
    cur_.pos = p + 1;
    if (b >= 0x20 && b != 0x7F) cur_.hasContent = true;
  }
}

flow::Offset EpubFlow::findMarkerBack(flow::Offset from, flow::Offset low) {
  if (from >= size_) {
    if (size_ == 0) return kNone;
    from = size_ - 1;
  }
  flow::Offset q = from;
  for (;;) {
    if (q < low) return kNone;
    if (q - winStart_ >= winLen_) {
      if (!loadFor(q) || q - winStart_ >= winLen_) return kNone;
    }
    const flow::Offset lo = low > winStart_ ? low : winStart_;
    const uint8_t* base = buf_ - winStart_;
    for (flow::Offset i = q;; --i) {
      if (base[i] == kMarkBlock) return i;
      if (i == lo) break;
    }
    if (lo == low) return kNone;
    q = lo - 1;
  }
}

flow::Offset EpubFlow::firstCharOf(flow::Offset marker) {
  flow::Offset p = marker + 2;
  while (p + 1 < size_ && byteAt(p) == kMarkStyle) p += 2;
  return p > size_ ? size_ : p;
}

Status EpubFlow::seek(flow::Offset pos) {
  if (!opened_) return err_ == Status::Ok ? Status::Corrupt : err_;
  err_ = Status::Ok;
  Status result = Status::Ok;
  if (pos > size_) {
    pos = size_;
    result = Status::End;
  }
  if (pos < kFlowHeaderSize) pos = kFlowHeaderSize;

  // Estado conhecido mais próximo antes do alvo: a posição atual ou o último seek.
  State base{};
  bool have = false;
  const auto consider = [&](const State& s) {
    if (s.pos <= pos && pos - s.pos <= kReuse && (!have || s.pos > base.pos)) {
      base = s;
      have = true;
    }
  };
  if (curValid_) consider(cur_);
  if (markValid_) consider(mark_);
  if (!have) {
    base = State{};  // início do corpo
    if (pos > kFlowHeaderSize) {
      const flow::Offset m = findMarkerBack(pos - 1, kFlowHeaderSize);
      if (err_ != Status::Ok) return err_;
      if (m != kNone) base.pos = m;  // o marcador zera tipo, estilo e conteúdo ao ser processado
    }
  }
  base.endEmitted = false;  // estado canônico: seek(marcador) repete o BlockEnd do bloco anterior
  cur_ = base;
  curValid_ = true;
  advanceTo(pos);
  if (err_ != Status::Ok) {
    fail(err_);
    return err_;
  }
  if (cur_.pos >= size_) cur_.endEmitted = true;  // seek(size()) -> End direto (como o TxtFlow)
  mark_ = cur_;
  markValid_ = true;
  return result;
}

flow::Offset EpubFlow::blockStartAtOrBefore(flow::Offset pos) {
  if (!opened_) return 0;
  err_ = Status::Ok;
  if (pos > size_) pos = size_;
  if (size_ <= kFlowHeaderSize || pos < kFlowHeaderSize) return 0;
  flow::Offset from = pos;
  for (;;) {
    const flow::Offset m = findMarkerBack(from, kFlowHeaderSize);
    if (err_ != Status::Ok || m == kNone) return 0;
    const flow::Offset fc = firstCharOf(m);
    if (err_ != Status::Ok) return 0;
    if (fc <= pos) return fc;
    if (m == kFlowHeaderSize) return 0;  // pos dentro do 1º marcador: antes do 1º caractere
    from = m - 1;
  }
}

size_t imageCaption(flow::FlowSource& f, flow::Offset start, flow::Offset capEnd, char* out, size_t cap) {
  if (cap == 0) return 0;
  out[0] = '\0';
  if (f.seek(start) != Status::Ok) return 0;
  size_t n = 0;
  bool inImage = true, space = false, closed = false;
  uint8_t skip = capEnd ? 0 : 9;  // alt: pula "[imagem: "
  for (;;) {
    const flow::Item it = f.next();
    if (it.kind == flow::ItemKind::End || (capEnd && it.offset >= capEnd)) break;
    if (it.kind == flow::ItemKind::BlockEnd) {
      if (!capEnd) break;  // alt: só o bloco da imagem
      space = !inImage && n > 0;
      inImage = false;
      continue;
    }
    if (it.kind != flow::ItemKind::Char || (capEnd && inImage) || it.cp == 0xAD) continue;
    if (skip) {
      if (skip == 2 && it.cp != ':') break;  // "[imagem]": sem alt
      --skip;
      continue;
    }
    closed = !capEnd && it.cp == ']';
    if (it.cp == ' ' || it.cp == '\t') {
      space = n > 0;
      continue;
    }
    char u[4];
    const size_t k = text::encodeUtf8(it.cp, u);
    if (n + (space ? 1 : 0) + k >= cap) {
      closed = false;  // o ']' não entrou: o último byte é do alt
      break;
    }
    if (space) out[n++] = ' ';
    space = false;
    std::memcpy(out + n, u, k);
    n += k;
  }
  if (closed) --n;  // o ']' que fecha "[imagem: alt]"
  out[n] = '\0';
  return n || !capEnd ? n : imageCaption(f, start, 0, out, cap);
}

}  // namespace cyd::epub
