#include "font/VlwMetrics.h"

#include <cstring>

namespace cyd::font {
namespace {
constexpr size_t kHeaderBytes = 24;  // 6 x int32 big-endian (LovyanGFX lgfx_fonts.cpp, VLWfont::loadFont)
constexpr size_t kGlyphRecBytes = 28;  // 7 x int32: unicode, height, width, xAdvance, dY, dX, 0
constexpr size_t kChunkGlyphs = 8;

uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

// Lê exatamente n bytes: Ok, Corrupt (fim antes do esperado) ou IoError.
Status readExact(store::File& f, uint8_t* dst, size_t n) {
  size_t got = 0;
  while (got < n) {
    int32_t r = f.read(dst + got, n - got);
    if (r < 0) return Status::IoError;
    if (r == 0) return Status::Corrupt;
    got += static_cast<size_t>(r);
  }
  return Status::Ok;
}

uint16_t clamp16(int64_t v) { return v < 0 ? 0 : (v > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(v)); }
}  // namespace

Status VlwMetrics::load(store::File& vlw, uint8_t* table, size_t tableBytes) {
  table_ = nullptr;
  count_ = 0;
  ascent_ = descent_ = fallbackAdvance_ = 0;
  if (!vlw.seek(0)) return Status::IoError;

  uint8_t hdr[kHeaderBytes];
  Status st = readExact(vlw, hdr, sizeof hdr);
  if (st != Status::Ok) return st;
  const uint32_t count = be32(hdr);
  const int32_t yAdvance = static_cast<int32_t>(be32(hdr + 8));
  const int32_t hAscent = static_cast<int32_t>(be32(hdr + 16));
  const int32_t hDescent = static_cast<int32_t>(be32(hdr + 20));
  if (count == 0 || hAscent < 0 || hDescent < 0) return Status::Corrupt;
  if (table == nullptr || reinterpret_cast<uintptr_t>(table) % 4 != 0) return Status::NoMemory;
  if (static_cast<uint64_t>(count) * sizeof(GlyphEntry) > tableBytes) return Status::NoMemory;
  const uint64_t fileBytes = vlw.size();
  uint64_t needBytes = kHeaderBytes + static_cast<uint64_t>(count) * kGlyphRecBytes;
  if (needBytes > fileBytes) return Status::Corrupt;

  GlyphEntry* out = reinterpret_cast<GlyphEntry*>(table);
  int64_t maxAsc = hAscent, maxDesc = hDescent;
  uint8_t chunk[kChunkGlyphs * kGlyphRecBytes];
  uint32_t i = 0;
  while (i < count) {
    const uint32_t n = (count - i) < kChunkGlyphs ? (count - i) : static_cast<uint32_t>(kChunkGlyphs);
    st = readExact(vlw, chunk, n * kGlyphRecBytes);
    if (st != Status::Ok) return st;
    for (uint32_t k = 0; k < n; ++k, ++i) {
      const uint8_t* r = chunk + k * kGlyphRecBytes;
      const uint32_t cp = be32(r);
      const int32_t height = static_cast<int32_t>(be32(r + 4));
      const int32_t adv = static_cast<int32_t>(be32(r + 12));
      const int32_t dY = static_cast<int32_t>(be32(r + 16));
      // Bitmap de w x h bytes, com as larguras de campo do VLWfont::loadFont (w em 8 bits, h em 16 bits).
      needBytes += static_cast<uint64_t>(static_cast<uint8_t>(be32(r + 8))) * static_cast<uint16_t>(be32(r + 4));
      if (i > 0 && cp <= out[i - 1].cp) return Status::Corrupt;  // tabela precisa estar em ordem estrita
      out[i].cp = cp;
      out[i].advance = clamp16(adv);
      out[i].reserved = 0;
      // Mesma regra do VLWfont::loadFont: só glifos > 0xFF ou 0x21..0x9F (exceto 0x7F) definem a altura.
      if (cp > 0xFF || (cp > 0x20 && cp < 0xA0 && cp != 0x7F)) {
        if (dY > maxAsc) maxAsc = dY;
        if (height - dY > maxDesc) maxDesc = height - dY;
      }
    }
  }
  // A LovyanGFX lê os bitmaps desses deslocamentos sem conferir o tamanho: arquivo truncado = Corrupt aqui.
  if (needBytes > fileBytes) return Status::Corrupt;
  ascent_ = clamp16(maxAsc);
  descent_ = clamp16(maxDesc);
  table_ = out;
  count_ = count;

  // Substituto: U+FFFD, senão '?', senão espaço; senão o espaço que a LovyanGFX presume (yAdvance*2/7).
  static const char32_t kCandidates[] = {0xFFFD, '?', 0x20};
  bool found = false;
  for (char32_t c : kCandidates) {
    if (has(c)) {
      fallbackAdvance_ = advance(c);
      found = true;
      break;
    }
  }
  if (!found) {
    const int32_t ya = yAdvance > static_cast<int32_t>(ascent_ + descent_) ? yAdvance : ascent_ + descent_;
    fallbackAdvance_ = clamp16(static_cast<int64_t>(ya) * 2 / 7);
  }
  return Status::Ok;
}

bool VlwMetrics::has(char32_t cp) const {
  uint32_t lo = 0, hi = count_;
  while (lo < hi) {
    const uint32_t mid = lo + (hi - lo) / 2;
    if (table_[mid].cp < cp) lo = mid + 1;
    else hi = mid;
  }
  return lo < count_ && table_[lo].cp == cp;
}

uint16_t VlwMetrics::advance(char32_t cp) const {
  uint32_t lo = 0, hi = count_;
  while (lo < hi) {
    const uint32_t mid = lo + (hi - lo) / 2;
    if (table_[mid].cp < cp) lo = mid + 1;
    else hi = mid;
  }
  if (lo < count_ && table_[lo].cp == cp) return table_[lo].advance;
  return fallbackAdvance_;
}
}  // namespace cyd::font
