#include "qr/QrCode.h"

#include <cstdlib>
#include <cstring>

namespace cyd::qr {
namespace {

// Tabelas da ISO/IEC 18004 para as versões 1..6 (índice 0 = versão 1).
constexpr int kTotalCodewords[kMaxVersion] = {26, 44, 70, 100, 134, 172};
constexpr int8_t kEccPerBlock[4][kMaxVersion] = {
    {7, 10, 15, 20, 26, 18},   // L
    {10, 16, 26, 18, 24, 16},  // M
    {13, 22, 18, 26, 18, 24},  // Q
    {17, 28, 22, 16, 22, 28},  // H
};
constexpr int8_t kBlocks[4][kMaxVersion] = {
    {1, 1, 1, 1, 1, 2},
    {1, 1, 1, 2, 2, 4},
    {1, 1, 2, 2, 4, 4},
    {1, 1, 2, 4, 4, 4},
};
constexpr int kMaxCodewords = 172;

int eccIndex(Ecc e) { return int(e); }
int eccFormat(Ecc e) {
  switch (e) {
    case Ecc::L: return 1;
    case Ecc::M: return 0;
    case Ecc::Q: return 3;
    case Ecc::H: return 2;
  }
  return 0;
}

int dataCodewords(int ver, Ecc e) {
  return kTotalCodewords[ver - 1] - kEccPerBlock[eccIndex(e)][ver - 1] * kBlocks[eccIndex(e)][ver - 1];
}

uint8_t gfMul(uint8_t x, uint8_t y) {
  int z = 0;
  for (int i = 7; i >= 0; --i) {
    z = (z << 1) ^ ((z >> 7) * 0x11D);
    z ^= ((y >> i) & 1) * x;
  }
  return uint8_t(z);
}

bool maskBit(int mask, int x, int y) {
  switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    case 7: return ((x + y) % 2 + x * y % 3) % 2 == 0;
  }
  return false;
}

// Penalidade N3 (padrões 1:1:3:1:1 com 4 claros de um lado), como no algoritmo de referência.
struct RunHistory {
  int h[7] = {0};
  int size;
  explicit RunHistory(int s) : size(s) {}
  void add(int run) {
    if (h[0] == 0) run += size;  // borda clara virtual antes do 1º módulo
    std::memmove(h + 1, h, 6 * sizeof(int));
    h[0] = run;
  }
  int count() const {
    const int n = h[1];
    const bool core = n > 0 && h[2] == n && h[3] == n * 3 && h[4] == n && h[5] == n;
    return (core && h[0] >= n * 4 && h[6] >= n ? 1 : 0) + (core && h[6] >= n * 4 && h[0] >= n ? 1 : 0);
  }
  int terminate(bool runDark, int run) {
    if (runDark) {
      add(run);
      run = 0;
    }
    run += size;
    add(run);
    return count();
  }
};

}  // namespace

void reedSolomon(const uint8_t* data, size_t n, int degree, uint8_t* out) {
  uint8_t gen[30] = {0};
  gen[degree - 1] = 1;
  uint8_t root = 1;
  for (int i = 0; i < degree; ++i) {
    for (int j = 0; j < degree; ++j) {
      gen[j] = gfMul(gen[j], root);
      if (j + 1 < degree) gen[j] ^= gen[j + 1];
    }
    root = gfMul(root, 0x02);
  }
  std::memset(out, 0, size_t(degree));
  for (size_t i = 0; i < n; ++i) {
    const uint8_t factor = data[i] ^ out[0];
    std::memmove(out, out + 1, size_t(degree - 1));
    out[degree - 1] = 0;
    for (int j = 0; j < degree; ++j) out[j] ^= gfMul(gen[j], factor);
  }
}

uint16_t formatBits(Ecc ecc, int mask) {
  const int data = eccFormat(ecc) << 3 | mask;
  int rem = data;
  for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
  return uint16_t((data << 10 | rem) ^ 0x5412);
}

int QrCode::capacity(int version, Ecc ecc) {
  if (version < kMinVersion || version > kMaxVersion) return 0;
  return (dataCodewords(version, ecc) * 8 - 4 - 8) / 8;  // modo (4 bits) + contagem (8 bits, v1-9)
}

bool QrCode::module(int x, int y) const {
  if (x < 0 || y < 0 || x >= size_ || y >= size_) return false;
  const int i = y * size_ + x;
  return (mod_[i >> 3] >> (i & 7)) & 1;
}

void QrCode::set(int x, int y, bool dark) {
  const int i = y * size_ + x;
  if (dark) mod_[i >> 3] |= uint8_t(1 << (i & 7));
  else mod_[i >> 3] &= uint8_t(~(1 << (i & 7)));
}

bool QrCode::isFn(int x, int y) const {
  const int i = y * size_ + x;
  return (fn_[i >> 3] >> (i & 7)) & 1;
}

void QrCode::setFn(int x, int y, bool dark) {
  set(x, y, dark);
  const int i = y * size_ + x;
  fn_[i >> 3] |= uint8_t(1 << (i & 7));
}

void QrCode::drawFinder(int cx, int cy) {
  for (int dy = -4; dy <= 4; ++dy)
    for (int dx = -4; dx <= 4; ++dx) {
      const int d = std::abs(dx) > std::abs(dy) ? std::abs(dx) : std::abs(dy);
      const int x = cx + dx, y = cy + dy;
      if (x >= 0 && x < size_ && y >= 0 && y < size_) setFn(x, y, d != 2 && d != 4);
    }
}

void QrCode::drawAlignment(int cx, int cy) {
  for (int dy = -2; dy <= 2; ++dy)
    for (int dx = -2; dx <= 2; ++dx) {
      const int d = std::abs(dx) > std::abs(dy) ? std::abs(dx) : std::abs(dy);
      setFn(cx + dx, cy + dy, d != 1);
    }
}

void QrCode::drawFormatBits(int mask) {
  const uint16_t bits = formatBits(ecc_, mask);
  auto bit = [&](int i) { return ((bits >> i) & 1) != 0; };
  for (int i = 0; i <= 5; ++i) setFn(8, i, bit(i));
  setFn(8, 7, bit(6));
  setFn(8, 8, bit(7));
  setFn(7, 8, bit(8));
  for (int i = 9; i < 15; ++i) setFn(14 - i, 8, bit(i));
  for (int i = 0; i < 8; ++i) setFn(size_ - 1 - i, 8, bit(i));
  for (int i = 8; i < 15; ++i) setFn(8, size_ - 15 + i, bit(i));
  setFn(8, size_ - 8, true);  // módulo escuro fixo
}

void QrCode::drawFunctionPatterns() {
  for (int i = 0; i < size_; ++i) {
    setFn(6, i, i % 2 == 0);
    setFn(i, 6, i % 2 == 0);
  }
  drawFinder(3, 3);
  drawFinder(size_ - 4, 3);
  drawFinder(3, size_ - 4);
  if (version_ >= 2) drawAlignment(size_ - 7, size_ - 7);  // v2..v6: um só, longe dos localizadores
  drawFormatBits(0);  // reserva a área (os bits certos vêm depois da máscara)
}

void QrCode::drawCodewords(const uint8_t* cw, size_t n) {
  size_t i = 0;
  for (int right = size_ - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < size_; ++vert) {
      for (int j = 0; j < 2; ++j) {
        const int x = right - j;
        const bool upward = ((right + 1) & 2) == 0;
        const int y = upward ? size_ - 1 - vert : vert;
        if (!isFn(x, y) && i < n * 8) {
          set(x, y, ((cw[i >> 3] >> (7 - (i & 7))) & 1) != 0);
          ++i;
        }
      }
    }
  }
}

void QrCode::applyMask(int mask) {
  for (int y = 0; y < size_; ++y)
    for (int x = 0; x < size_; ++x)
      if (!isFn(x, y) && maskBit(mask, x, y)) set(x, y, !module(x, y));
}

long QrCode::penalty() const {
  long result = 0;
  // N1 e N3 nas linhas e colunas.
  for (int pass = 0; pass < 2; ++pass) {
    for (int a = 0; a < size_; ++a) {
      bool runColor = false;
      int run = 0;
      RunHistory hist(size_);
      for (int b = 0; b < size_; ++b) {
        const bool c = pass == 0 ? module(b, a) : module(a, b);
        if (c == runColor) {
          ++run;
          if (run == 5) result += 3;
          else if (run > 5) ++result;
        } else {
          hist.add(run);
          if (!runColor) result += hist.count() * 40;
          runColor = c;
          run = 1;
        }
      }
      result += hist.terminate(runColor, run) * 40;
    }
  }
  // N2: blocos 2x2.
  for (int y = 0; y < size_ - 1; ++y)
    for (int x = 0; x < size_ - 1; ++x) {
      const bool c = module(x, y);
      if (c == module(x + 1, y) && c == module(x, y + 1) && c == module(x + 1, y + 1)) result += 3;
    }
  // N4: proporção de escuros.
  int dark = 0;
  for (int y = 0; y < size_; ++y)
    for (int x = 0; x < size_; ++x) dark += module(x, y) ? 1 : 0;
  const int total = size_ * size_;
  const int k = (std::abs(dark * 20 - total * 10) + total - 1) / total - 1;
  result += long(k) * 10;
  return result;
}

bool QrCode::encodeText(const char* text, Ecc ecc, int mask) {
  return encode(reinterpret_cast<const uint8_t*>(text), std::strlen(text), ecc, mask);
}

bool QrCode::encode(const uint8_t* data, size_t n, Ecc ecc, int mask, int minVersion, int maxVersion) {
  version_ = size_ = 0;
  if (mask < -1 || mask > 7 || minVersion < kMinVersion || maxVersion > kMaxVersion || minVersion > maxVersion)
    return false;
  int ver = minVersion;
  while (ver <= maxVersion && int(n) > capacity(ver, ecc)) ++ver;
  if (ver > maxVersion) return false;
  version_ = ver;
  ecc_ = ecc;
  size_ = 17 + 4 * ver;

  // Bits de dados: modo byte (0100), contagem de 8 bits, os bytes, terminador e preenchimento.
  const int dataLen = dataCodewords(ver, ecc);
  uint8_t cw[kMaxCodewords] = {0};
  size_t bit = 0;
  auto put = [&](uint32_t v, int len) {
    for (int i = len - 1; i >= 0; --i, ++bit)
      if ((v >> i) & 1) cw[bit >> 3] |= uint8_t(0x80 >> (bit & 7));
  };
  put(0x4, 4);
  put(uint32_t(n), 8);
  for (size_t i = 0; i < n; ++i) put(data[i], 8);
  const size_t cap = size_t(dataLen) * 8;
  const size_t term = cap - bit < 4 ? cap - bit : 4;
  bit += term;
  bit = (bit + 7) & ~size_t(7);
  for (uint8_t pad = 0xEC; bit < cap; pad ^= 0xEC ^ 0x11) put(pad, 8);

  // Blocos com Reed-Solomon e intercalação.
  const int blocks = kBlocks[eccIndex(ecc)][ver - 1];
  const int eccLen = kEccPerBlock[eccIndex(ecc)][ver - 1];
  const int raw = kTotalCodewords[ver - 1];
  const int shortBlocks = blocks - raw % blocks;
  const int shortLen = raw / blocks;
  uint8_t blk[4][140];  // maior bloco: 5-L = 134 + 1
  int k = 0;
  for (int i = 0; i < blocks; ++i) {
    const int datLen = shortLen - eccLen + (i < shortBlocks ? 0 : 1);
    int w = 0;
    for (int j = 0; j < datLen; ++j) blk[i][w++] = cw[k++];
    if (i < shortBlocks) blk[i][w++] = 0;  // lugar vago (não entra na intercalação)
    reedSolomon(&blk[i][0], size_t(datLen), eccLen, &blk[i][w]);
  }
  uint8_t all[kMaxCodewords];
  int w = 0;
  for (int i = 0; i < shortLen + 1; ++i)
    for (int j = 0; j < blocks; ++j)
      if (i != shortLen - eccLen || j >= shortBlocks) all[w++] = blk[j][i];

  std::memset(mod_, 0, sizeof mod_);
  std::memset(fn_, 0, sizeof fn_);
  drawFunctionPatterns();
  drawCodewords(all, size_t(w));

  if (mask < 0) {
    long best = -1;
    for (int m = 0; m < 8; ++m) {
      applyMask(m);
      drawFormatBits(m);
      const long p = penalty();
      if (best < 0 || p < best) {
        best = p;
        mask = m;
      }
      applyMask(m);  // desfaz (XOR)
    }
  }
  mask_ = mask;
  applyMask(mask);
  drawFormatBits(mask);
  return true;
}

}  // namespace cyd::qr
