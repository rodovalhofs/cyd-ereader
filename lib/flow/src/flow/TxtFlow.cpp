#include "flow/TxtFlow.h"

#include "text/Cp1252.h"
#include "text/Utf8.h"

namespace cyd::flow {
namespace {
constexpr size_t kMinWindow = 8;
constexpr size_t kShortLine = 80;  // ADR-0005 §6

inline bool isSpaceTab(int b) { return b == ' ' || b == '\t'; }
inline bool isWs(int b) { return b == ' ' || b == '\t' || b == '\n' || b == '\r'; }
}  // namespace

ParagraphMode detectParagraphMode(const uint8_t* sample, size_t len) {
  // Percorre as linhas. A última linha sem terminador pode estar cortada pela amostra: só conta se for a única.
  size_t nonEmpty = 0, shortLines = 0, blankBetween = 0, pendingBlank = 0;
  size_t i = 0;
  bool anyTerminated = false;
  for (size_t k = 0; k < len; ++k) {
    if (sample[k] == '\n') {
      anyTerminated = true;
      break;
    }
  }
  while (i < len) {
    size_t start = i;
    while (i < len && sample[i] != '\n') ++i;
    const bool terminated = i < len;
    size_t end = i;
    if (terminated) ++i;
    if (!terminated && anyTerminated) break;
    if (end > start && sample[end - 1] == '\r') --end;
    size_t cols = 0;
    bool blank = true;
    for (size_t k = start; k < end; ++k) {
      if (sample[k] != ' ' && sample[k] != '\t') blank = false;
      if ((sample[k] & 0xC0) != 0x80) ++cols;  // conta code points, não bytes de continuação
    }
    if (blank) {
      if (nonEmpty > 0) ++pendingBlank;
    } else {
      blankBetween += pendingBlank;  // só conta linhas em branco entre linhas de texto
      pendingBlank = 0;
      ++nonEmpty;
      if (cols <= kShortLine) ++shortLines;
    }
  }
  if (nonEmpty > 0 && blankBetween > 0 && shortLines * 2 > nonEmpty) return ParagraphMode::BlankLineSeparated;
  return ParagraphMode::LinePerParagraph;
}

TxtFlow::TxtFlow(store::File& file, text::Encoding enc, ParagraphMode mode, uint8_t* buf, size_t bufLen,
                 size_t preloaded)
    : file_(file), enc_(enc), mode_(mode), buf_(buf), bufLen_(bufLen) {
  if (buf_ == nullptr || bufLen_ < kMinWindow) {
    err_ = Status::NoMemory;
    return;
  }
  size_ = file_.size();
  if (preloaded > bufLen_) preloaded = bufLen_;
  if (preloaded > size_) preloaded = size_;
  const bool havePrefix = preloaded >= 3 || preloaded == size_;
  if (preloaded > 0 && havePrefix) {
    winStart_ = 0;
    winLen_ = preloaded;
  }
  if (enc_ == text::Encoding::Utf8 && size_ >= 3 && ((preloaded > 0 && havePrefix) || loadWindow(0)) &&
      text::utf8BomLength(buf_, winLen_) == 3) {
    bomLen_ = 3;
  }
  pos_ = bomLen_;
}

bool TxtFlow::loadWindow(Offset start) {
  winLen_ = 0;
  winStart_ = start;
  if (start >= size_) return true;
  if (!file_.seek(start)) {
    err_ = Status::IoError;
    return false;
  }
  size_t want = bufLen_;
  if (want > size_ - start) want = size_ - start;
  size_t got = 0;
  while (got < want) {
    int32_t r = file_.read(buf_ + got, want - got);
    if (r < 0) {
      err_ = Status::IoError;
      winLen_ = got;
      return false;
    }
    if (r == 0) break;
    got += static_cast<size_t>(r);
  }
  winLen_ = got;
  return true;
}

int TxtFlow::byteAt(Offset off) {
  if (off >= size_) return -1;
  if (off < winStart_ || off >= winStart_ + winLen_) {
    if (err_ != Status::Ok) return -1;  // erro já registrado: não insiste no cartão até o próximo seek
    // Para trás: janela terminando em off; para frente: janela começando em off.
    Offset start = off;
    if (off < winStart_) start = (off + 1 > bufLen_) ? off + 1 - static_cast<Offset>(bufLen_) : 0;
    if (!loadWindow(start)) return -1;
    if (off < winStart_ || off >= winStart_ + winLen_) return -1;
  }
  return buf_[off - winStart_];
}

Item TxtFlow::make(ItemKind k, char32_t cp, Offset off, Offset nxt) const {
  Item it;
  it.kind = k;
  it.cp = cp;
  it.offset = off;
  it.nextOffset = nxt;
  it.block = BlockKind::Paragraph;
  return it;
}

bool TxtFlow::isCut(Offset p) {
  const Offset m = (p / kForcedCutStride) * kForcedCutStride;
  if (m == 0) return false;  // antes do 1º múltiplo não há corte
  for (Offset q = p; q > m; --q) {
    const int b = byteAt(q - 1);
    if (b < 0) return false;    // erro de E/S (err_ gravado): o chamador consulta err_
    if (isWs(b)) return false;  // já houve espaço neste trecho: p não é o primeiro
  }
  return true;
}

bool TxtFlow::blankLineBefore(Offset unitStart) {
  for (Offset i = unitStart; i > bomLen_; --i) {
    const int b = byteAt(i - 1);
    if (b < 0) return false;  // erro de E/S (err_ gravado)
    if (isSpaceTab(b)) continue;
    return b == '\n' || b == '\r';
  }
  return true;  // chegou ao início do arquivo
}

bool TxtFlow::isBlockStart(Offset s) {
  if (s <= bomLen_) return s == bomLen_;
  const int b1 = byteAt(s - 1);
  if (b1 == '\n') {
    const bool crlf = s - 2 >= bomLen_ && s >= 2 && byteAt(s - 2) == '\r';
    const Offset unitStart = crlf ? s - 2 : s - 1;
    if (mode_ == ParagraphMode::LinePerParagraph) return true;
    return blankLineBefore(unitStart) || isCut(s - 1) || (crlf && isCut(s - 2));
  }
  if (b1 == '\r') {
    if (byteAt(s) == '\n') return false;  // s cai no meio de um \r\n
    if (mode_ == ParagraphMode::LinePerParagraph) return true;
    return blankLineBefore(s - 1) || isCut(s - 1);
  }
  if (isSpaceTab(b1)) return isCut(s - 1);
  return false;
}

Offset TxtFlow::blockStartAtOrBefore(Offset pos) {
  if (err_ == Status::NoMemory) return bomLen_;
  err_ = Status::Ok;
  if (pos > size_) pos = size_;
  for (Offset s = pos; s > bomLen_; --s) {
    if (isBlockStart(s)) return s;
    if (err_ != Status::Ok) return bomLen_;  // erro de E/S: para já; o chamador consulta lastError()
  }
  return bomLen_;
}

Status TxtFlow::seek(Offset pos) {
  if (err_ == Status::NoMemory) return err_;
  err_ = Status::Ok;
  Status result = Status::Ok;
  if (pos > size_) {
    pos = size_;
    result = Status::End;
  }
  if (pos < bomLen_) pos = bomLen_;
  pos_ = pos;
  hasPendingSpace_ = false;
  const bool atStart = isBlockStart(pos);
  hasContent_ = !atStart && pos < size_;  // seek(size()) -> End direto
  // A linha corrente tem texto? (decide se a próxima quebra é simples ou linha em branco)
  lineHasText_ = false;
  if (hasContent_) {
    for (Offset q = pos; q > bomLen_; --q) {
      const int c = byteAt(q - 1);
      if (c < 0 || c == '\n' || c == '\r') break;  // c < 0: erro de E/S, devolvido abaixo
      if (!isSpaceTab(c)) {
        lineHasText_ = true;
        break;
      }
    }
  }
  // Último byte de espaço/quebra antes de pos, procurado só até o múltiplo de 4.096 que contém pos.
  const Offset m = (pos / kForcedCutStride) * kForcedCutStride;
  prevWs_ = m > 0 ? m - 1 : 0;
  for (Offset q = pos; q > m && err_ == Status::Ok; --q) {
    if (isWs(byteAt(q - 1))) {
      prevWs_ = q - 1;
      break;
    }
  }
  if (err_ != Status::Ok) return err_;
  return result;
}

Item TxtFlow::next() {
  if (err_ != Status::Ok) return make(ItemKind::End, 0, size_, size_);
  for (;;) {
    if (pos_ >= size_) {
      if (hasContent_) {
        hasContent_ = false;
        hasPendingSpace_ = false;
        return make(ItemKind::BlockEnd, 0, size_, size_);
      }
      return make(ItemKind::End, 0, size_, size_);
    }
    const int b = byteAt(pos_);
    if (b < 0) {  // erro de E/S (err_ já gravado)
      return make(ItemKind::End, 0, size_, size_);
    }
    const Offset p = pos_;

    if (isWs(b)) {
      Offset unitLen = 1;
      bool newline = (b == '\n' || b == '\r');
      bool cut = false;
      if (b == '\r') {
        if (byteAt(p + 1) == '\n') unitLen = 2;
        else if (err_ != Status::Ok) return make(ItemKind::End, 0, size_, size_);
      }
      for (Offset k = 0; k < unitLen; ++k) {
        const Offset q = p + k;
        if (q / kForcedCutStride > prevWs_ / kForcedCutStride) cut = true;
        prevWs_ = q;
      }
      pos_ = p + unitLen;
      bool endsBlock = cut;
      if (newline) {
        if (mode_ == ParagraphMode::LinePerParagraph || !lineHasText_) endsBlock = true;
        lineHasText_ = false;
      }
      if (endsBlock) {
        hasPendingSpace_ = false;
        lineHasText_ = false;
        if (hasContent_) {
          hasContent_ = false;
          return make(ItemKind::BlockEnd, 0, p, p + unitLen);
        }
        continue;
      }
      if (hasContent_ && !hasPendingSpace_) {
        hasPendingSpace_ = true;
        pendingSpaceOff_ = p;
      }
      continue;
    }

    // Byte comum: decodifica um code point.
    char32_t cp;
    Offset len;
    if (enc_ == text::Encoding::Cp1252) {
      cp = text::decodeCp1252(static_cast<uint8_t>(b));
      len = 1;
    } else {
      if (winStart_ + winLen_ - p < 4 && winStart_ + winLen_ < size_) {
        if (!loadWindow(p)) return make(ItemKind::End, 0, size_, size_);
      }
      size_t at = p - winStart_;
      size_t n = winLen_ - at;
      if (n > 4) n = 4;
      size_t used = 0;
      cp = text::decodeUtf8(buf_ + at, n, used);
      len = static_cast<Offset>(used);
    }
    if (cp < 0x20 || cp == 0x7F) {  // controles: descartados
      pos_ = p + len;
      continue;
    }
    if (hasPendingSpace_) {
      hasPendingSpace_ = false;
      return make(ItemKind::Char, U' ', pendingSpaceOff_, p);
    }
    hasContent_ = true;
    lineHasText_ = true;
    pos_ = p + len;
    return make(ItemKind::Char, cp, p, p + len);
  }
}
}  // namespace cyd::flow
