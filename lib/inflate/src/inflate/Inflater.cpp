#include "inflate/Inflater.h"

namespace cyd::inflate {
namespace {
constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
constexpr uint16_t kMask = kWindowSize - 1;
constexpr uint16_t kSegMask = kSegmentSize - 1;
constexpr int kSegShift = 13;
static_assert((1u << kSegShift) == kSegmentSize, "segmento de 8 KB");

// Código canônico a partir dos comprimentos (RFC 1951 §3.2.2). < 0: sobrecarregado; > 0: incompleto; 0: completo.
int construct(uint16_t* count, uint16_t* symbol, const uint8_t* lengths, int n) {
  for (int len = 0; len < 16; ++len) count[len] = 0;
  for (int s = 0; s < n; ++s) count[lengths[s]]++;
  if (count[0] == n) return 0;
  int left = 1;
  for (int len = 1; len < 16; ++len) {
    left <<= 1;
    left -= count[len];
    if (left < 0) return left;
  }
  uint16_t offs[16];
  offs[1] = 0;
  for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<uint16_t>(offs[len] + count[len]);
  for (int s = 0; s < n; ++s)
    if (lengths[s] != 0) symbol[offs[lengths[s]]++] = static_cast<uint16_t>(s);
  return left;
}
}  // namespace

int Inflater::nextByte() {
  if (inPos_ == inLen_) {
    if (!ok()) return -1;
    const int32_t r = src_->read(in_, sizeof(in_));
    if (r < 0) {
      failWith(Outcome::IoError);
      return -1;
    }
    if (r == 0) {
      failWith(Outcome::InputEnded);
      return -1;
    }
    inLen_ = static_cast<uint16_t>(r > static_cast<int32_t>(sizeof(in_)) ? sizeof(in_) : r);
    inPos_ = 0;
  }
  return in_[inPos_++];
}

uint32_t Inflater::bits(int n) {  // n <= 16
  while (bitcnt_ < n) {
    const int b = nextByte();
    if (b < 0) return 0;
    bitbuf_ |= static_cast<uint32_t>(b) << bitcnt_;
    bitcnt_ = static_cast<uint8_t>(bitcnt_ + 8);
  }
  const uint32_t v = bitbuf_ & ((1u << n) - 1u);
  bitbuf_ >>= n;
  bitcnt_ = static_cast<uint8_t>(bitcnt_ - n);
  return v;
}

int Inflater::decode(const uint16_t* count, const uint16_t* symbol) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len < 16; ++len) {
    code |= static_cast<int>(bits(1));
    if (!ok()) return -1;
    const int c = count[len];
    if (code - c < first) return symbol[index + (code - first)];
    index += c;
    first += c;
    first <<= 1;
    code <<= 1;
  }
  failWith(Outcome::Corrupt);  // código fora da tabela (código incompleto)
  return -1;
}

void Inflater::flush() {
  if (pending_ == 0 || !ok()) return;
  const bool go = sink_->write(win_.seg[outStart_ >> kSegShift] + (outStart_ & kSegMask), pending_);
  outStart_ = pos_;
  pending_ = 0;
  if (!go) failWith(Outcome::SinkStopped);
}

void Inflater::put(uint8_t b) {
  if (produced_ >= maxOut_) {
    flush();
    failWith(Outcome::OutputLimit);
    return;
  }
  win_.seg[pos_ >> kSegShift][pos_ & kSegMask] = b;
  pos_ = static_cast<uint16_t>((pos_ + 1) & kMask);
  ++pending_;
  ++produced_;
  if ((pos_ & kSegMask) == 0) flush();
}

void Inflater::stored() {
  bitbuf_ = 0;  // descarta os bits até a fronteira de byte (sobram sempre < 8)
  bitcnt_ = 0;
  int h[4];
  for (int& v : h) {
    v = nextByte();
    if (v < 0) return;
  }
  const unsigned len = static_cast<unsigned>(h[0] | (h[1] << 8));
  const unsigned nlen = static_cast<unsigned>(h[2] | (h[3] << 8));
  if (len != (~nlen & 0xFFFFu)) {
    failWith(Outcome::Corrupt);
    return;
  }
  for (unsigned i = 0; i < len && ok(); ++i) {
    const int b = nextByte();
    if (b < 0) return;
    put(static_cast<uint8_t>(b));
  }
}

void Inflater::codes() {
  while (ok()) {
    int sym = decode(lenCount_, lenSym_);
    if (sym < 0) return;
    if (sym < 256) {
      put(static_cast<uint8_t>(sym));
      continue;
    }
    if (sym == 256) return;
    sym -= 257;
    if (sym >= 29) {
      failWith(Outcome::Corrupt);
      return;
    }
    const uint32_t len = kLenBase[sym] + bits(kLenExtra[sym]);
    const int dsym = decode(distCount_, distSym_);
    if (dsym < 0) return;
    if (dsym >= 30) {
      failWith(Outcome::Corrupt);
      return;
    }
    const uint32_t dist = kDistBase[dsym] + bits(kDistExtra[dsym]);
    if (!ok()) return;
    if (dist > produced_) {  // a janela começa vazia a cada run
      failWith(Outcome::Corrupt);
      return;
    }
    for (uint32_t i = 0; i < len && ok(); ++i) {
      const uint16_t at = static_cast<uint16_t>((pos_ - dist) & kMask);
      put(win_.seg[at >> kSegShift][at & kSegMask]);
    }
  }
}

void Inflater::fixedTables() {
  int s = 0;
  for (; s < 144; ++s) lengths_[s] = 8;
  for (; s < 256; ++s) lengths_[s] = 9;
  for (; s < 280; ++s) lengths_[s] = 7;
  for (; s < 288; ++s) lengths_[s] = 8;
  construct(lenCount_, lenSym_, lengths_, 288);
  for (s = 0; s < 30; ++s) lengths_[s] = 5;
  construct(distCount_, distSym_, lengths_, 30);
}

void Inflater::dynamicTables() {
  const int nlen = static_cast<int>(bits(5)) + 257;
  const int ndist = static_cast<int>(bits(5)) + 1;
  const int ncode = static_cast<int>(bits(4)) + 4;
  if (!ok()) return;
  if (nlen > 286 || ndist > 30) {
    failWith(Outcome::Corrupt);
    return;
  }
  for (int i = 0; i < 19; ++i) lengths_[kOrder[i]] = static_cast<uint8_t>(i < ncode ? bits(3) : 0);
  if (!ok()) return;
  // O código dos comprimentos usa temporariamente a tabela de literais.
  if (construct(lenCount_, lenSym_, lengths_, 19) != 0) {
    failWith(Outcome::Corrupt);
    return;
  }
  int index = 0;
  while (index < nlen + ndist && ok()) {
    int sym = decode(lenCount_, lenSym_);
    if (sym < 0) return;
    if (sym < 16) {
      lengths_[index++] = static_cast<uint8_t>(sym);
      continue;
    }
    uint8_t value = 0;
    int rep;
    if (sym == 16) {
      if (index == 0) {
        failWith(Outcome::Corrupt);
        return;
      }
      value = lengths_[index - 1];
      rep = 3 + static_cast<int>(bits(2));
    } else if (sym == 17) {
      rep = 3 + static_cast<int>(bits(3));
    } else {
      rep = 11 + static_cast<int>(bits(7));
    }
    if (!ok()) return;
    if (index + rep > nlen + ndist) {
      failWith(Outcome::Corrupt);
      return;
    }
    while (rep--) lengths_[index++] = value;
  }
  if (!ok()) return;
  if (lengths_[256] == 0) {  // sem código de fim de bloco
    failWith(Outcome::Corrupt);
    return;
  }
  int err = construct(lenCount_, lenSym_, lengths_, nlen);
  if (err < 0 || (err > 0 && nlen - lenCount_[0] != 1)) {  // incompleto só com um único código
    failWith(Outcome::Corrupt);
    return;
  }
  err = construct(distCount_, distSym_, lengths_ + nlen, ndist);
  if (err < 0 || (err > 0 && ndist - distCount_[0] != 1)) {
    failWith(Outcome::Corrupt);
    return;
  }
}

Outcome Inflater::run(Source& in, const Window& w, Sink& out, uint32_t maxOut) {
  src_ = &in;
  sink_ = &out;
  win_ = w;
  maxOut_ = maxOut;
  produced_ = 0;
  bitbuf_ = 0;
  bitcnt_ = 0;
  pos_ = outStart_ = pending_ = 0;
  inPos_ = inLen_ = 0;
  fail_ = Outcome::Done;
  bool last = false;
  while (!last && ok()) {
    last = bits(1) != 0;
    const uint32_t type = bits(2);
    if (!ok()) break;
    if (type == 0) {
      stored();
    } else if (type == 1) {
      fixedTables();
      codes();
    } else if (type == 2) {
      dynamicTables();
      if (ok()) codes();
    } else {
      failWith(Outcome::Corrupt);
    }
  }
  if (fail_ != Outcome::SinkStopped) {  // entrega o que já foi decodificado, mesmo depois de um erro
    const Outcome saved = fail_;
    fail_ = Outcome::Done;
    flush();
    if (saved != Outcome::Done) fail_ = saved;
  }
  return fail_;
}
}  // namespace cyd::inflate
