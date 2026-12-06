#include "zip/Zip.h"

#include <cstring>
#include "inflate/Crc32.h"

namespace cyd::zip {
namespace {
constexpr uint32_t kSigLocal = 0x04034b50u;
constexpr uint32_t kSigCentral = 0x02014b50u;
constexpr uint32_t kSigEocd = 0x06054b50u;
constexpr uint32_t kSigEocd64 = 0x06064b50u;
constexpr uint32_t kSigLocator64 = 0x07064b50u;
constexpr size_t kEocdSize = 22;
constexpr size_t kCentralSize = 46;
constexpr size_t kLocalSize = 30;
constexpr uint32_t kMaxComment = 65535;

uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t u32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t u64(const uint8_t* p) { return static_cast<uint64_t>(u32(p)) | (static_cast<uint64_t>(u32(p + 4)) << 32); }

// Leitura direta (sem o buffer do Archive). false se não houver n bytes ou erro de E/S.
bool rawRead(store::File& f, uint32_t pos, uint8_t* dst, size_t n, bool& io) {
  if (!f.seek(pos)) return false;
  size_t got = 0;
  while (got < n) {
    const int32_t r = f.read(dst + got, n - got);
    if (r < 0) {
      io = true;
      return false;
    }
    if (r == 0) return false;
    got += static_cast<size_t>(r);
  }
  return true;
}
}  // namespace

bool isSafeName(const char* name, size_t len) {
  if (len == 0 || name[0] == '/') return false;
  if (len >= 2 && name[1] == ':') return false;  // "C:..."
  size_t segStart = 0;
  for (size_t i = 0; i <= len; ++i) {
    if (i < len && (name[i] == '\\' || name[i] == '\0')) return false;
    if (i == len || name[i] == '/') {
      if (i - segStart == 2 && name[segStart] == '.' && name[segStart + 1] == '.') return false;
      segStart = i + 1;
    }
  }
  return true;
}

bool Archive::fill(uint32_t pos) {
  bufLen_ = 0;
  bufPos_ = pos;
  if (!f_->seek(pos)) return false;
  while (bufLen_ < sizeof(buf_)) {
    const int32_t r = f_->read(buf_ + bufLen_, sizeof(buf_) - bufLen_);
    if (r < 0) {
      bufLen_ = 0;
      return false;
    }
    if (r == 0) break;
    bufLen_ = static_cast<uint16_t>(bufLen_ + r);
  }
  return true;
}

bool Archive::readAt(uint32_t pos, uint8_t* dst, size_t n) {  // n <= sizeof(buf_)
  if (pos < bufPos_ || pos + n > bufPos_ + bufLen_) {
    if (!fill(pos)) return false;
    if (n > bufLen_) return false;
  }
  std::memcpy(dst, buf_ + (pos - bufPos_), n);
  return true;
}

Status Archive::findEocd(uint32_t& eocdPos) {
  const uint32_t size = f_->size();
  if (size < kEocdSize) return Status::Corrupt;
  const uint32_t low = size > kEocdSize + kMaxComment ? size - kEocdSize - kMaxComment : 0;
  uint32_t blockEnd = size;
  bool haveFallback = false;
  uint32_t fallback = 0;
  bool io = false;
  for (;;) {
    const uint32_t start = blockEnd - low > sizeof(buf_) ? blockEnd - static_cast<uint32_t>(sizeof(buf_)) : low;
    if (!fill(start)) return Status::IoError;
    const uint32_t len = blockEnd - start < bufLen_ ? blockEnd - start : bufLen_;
    for (int32_t i = static_cast<int32_t>(len) - 4; i >= 0; --i) {
      if (u32(buf_ + i) != kSigEocd) continue;
      const uint32_t p = start + static_cast<uint32_t>(i);
      if (p + kEocdSize > size) continue;
      uint8_t rec[kEocdSize];
      if (!rawRead(*f_, p, rec, kEocdSize, io)) return io ? Status::IoError : Status::Corrupt;
      const uint32_t end = p + kEocdSize + u16(rec + 20);
      if (end == size) {
        eocdPos = p;
        bufLen_ = 0;  // o buffer foi lido com outra finalidade; invalida
        return Status::Ok;
      }
      if (end < size && !haveFallback) {  // lixo depois do comentário: aceito só se não houver casamento exato
        haveFallback = true;
        fallback = p;
      }
    }
    if (start == low) break;
    blockEnd = start + 3;  // sobreposição: a assinatura pode atravessar a borda do bloco
  }
  bufLen_ = 0;
  if (!haveFallback) return Status::Corrupt;
  eocdPos = fallback;
  return Status::Ok;
}

Status Archive::open(store::File& f) {
  f_ = &f;
  count_ = cdOffset_ = cdSize_ = 0;
  bufLen_ = 0;
  bufPos_ = 0;
  uint32_t p = 0;
  Status st = findEocd(p);
  if (st != Status::Ok) return st;
  uint8_t rec[kEocdSize];
  bool io = false;
  if (!rawRead(f, p, rec, kEocdSize, io)) return io ? Status::IoError : Status::Corrupt;
  uint16_t disk = u16(rec + 4), cdDisk = u16(rec + 6);
  uint64_t count = u16(rec + 10);
  uint64_t cdSize = u32(rec + 12);
  uint64_t cdOffset = u32(rec + 16);
  uint32_t limit = p;  // o diretório central termina antes do EOCD (ou do EOCD64)
  if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu || disk == 0xFFFF || cdDisk == 0xFFFF) {
    uint8_t loc[20];
    if (p < 20 || !rawRead(f, p - 20, loc, 20, io) || u32(loc) != kSigLocator64) return io ? Status::IoError : Status::Corrupt;
    const uint64_t e64 = u64(loc + 8);
    if (u32(loc + 4) != 0 || u32(loc + 16) > 1) return Status::Unsupported;
    if (e64 + 56 > p - 20) return Status::Corrupt;
    uint8_t r64[56];
    if (!rawRead(f, static_cast<uint32_t>(e64), r64, 56, io) || u32(r64) != kSigEocd64) return io ? Status::IoError : Status::Corrupt;
    disk = static_cast<uint16_t>(u32(r64 + 16) != 0);
    cdDisk = static_cast<uint16_t>(u32(r64 + 20) != 0);
    count = u64(r64 + 32);
    cdSize = u64(r64 + 40);
    cdOffset = u64(r64 + 48);
    limit = static_cast<uint32_t>(e64);
  }
  if (disk != 0 || cdDisk != 0) return Status::Unsupported;
  if (cdOffset > limit || cdSize > limit - cdOffset) return Status::Corrupt;
  if (count > cdSize / kCentralSize) return Status::Corrupt;  // cada entrada ocupa ao menos 46 bytes
  count_ = static_cast<uint32_t>(count);
  cdSize_ = static_cast<uint32_t>(cdSize);
  cdOffset_ = static_cast<uint32_t>(cdOffset);
  return Status::Ok;
}

Status Archive::scan(Visitor visit, void* ctx) {
  if (!f_) return Status::Corrupt;
  const uint32_t end = cdOffset_ + cdSize_;
  uint32_t pos = cdOffset_;
  for (uint32_t i = 0; i < count_; ++i) {
    uint8_t h[kCentralSize];
    if (end - pos < kCentralSize) return Status::Corrupt;
    if (!readAt(pos, h, kCentralSize)) return bufLen_ == 0 ? Status::IoError : Status::Corrupt;
    if (u32(h) != kSigCentral) return Status::Corrupt;
    Entry e;
    e.flags = u16(h + 8);
    e.method = u16(h + 10);
    e.crc32 = u32(h + 16);
    uint64_t csize = u32(h + 20), usize = u32(h + 24), loff = u32(h + 42);
    const uint32_t n = u16(h + 28), x = u16(h + 30), c = u16(h + 32);
    if (static_cast<uint64_t>(end - pos) < kCentralSize + static_cast<uint64_t>(n) + x + c) return Status::Corrupt;
    const uint32_t namePos = pos + static_cast<uint32_t>(kCentralSize);
    bool usable = n <= kMaxName;
    if (usable) {
      if (!readAt(namePos, reinterpret_cast<uint8_t*>(name_), n)) return Status::IoError;
      name_[n] = '\0';
      usable = isSafeName(name_, n);
    }
    if (usable && (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || loff == 0xFFFFFFFFu)) {
      // Extra Zip64 (0x0001): na ordem, os campos que estão em 0xFFFFFFFF no registro central.
      uint32_t q = namePos + n;
      const uint32_t xEnd = q + x;
      bool found = false;
      while (q + 4 <= xEnd) {
        uint8_t xh[4];
        if (!readAt(q, xh, 4)) return Status::IoError;
        const uint16_t id = u16(xh), sz = u16(xh + 2);
        if (q + 4 + sz > xEnd) break;
        if (id == 0x0001) {
          uint8_t d[24];
          const size_t take = sz < sizeof(d) ? sz : sizeof(d);
          if (!readAt(q + 4, d, take)) return Status::IoError;
          size_t k = 0;
          bool okFields = true;
          uint64_t* const fields[3] = {&usize, &csize, &loff};
          for (uint64_t* v : fields) {
            if (*v != 0xFFFFFFFFu) continue;
            if (k + 8 > take) {
              okFields = false;
              break;
            }
            *v = u64(d + k);
            k += 8;
          }
          found = okFields;
          break;
        }
        q += 4u + sz;
      }
      usable = found && csize <= 0xFFFFFFFFu && usize <= 0xFFFFFFFFu && loff <= 0xFFFFFFFFu;
    }
    if (usable) {
      e.compressedSize = static_cast<uint32_t>(csize);
      e.uncompressedSize = static_cast<uint32_t>(usize);
      e.localOffset = static_cast<uint32_t>(loff);
      if (!visit(name_, n, e, ctx)) return Status::Ok;
    }
    pos = namePos + n + x + c;
  }
  return Status::Ok;
}

namespace {
struct FindCtx {
  const char* name;
  size_t len;
  Entry* out;
  bool found;
};
bool findVisit(const char* name, size_t len, const Entry& e, void* ctx) {
  auto* c = static_cast<FindCtx*>(ctx);
  if (len != c->len || std::memcmp(name, c->name, len) != 0) return true;
  *c->out = e;
  c->found = true;
  return false;
}

class RegionSource : public inflate::Source {
 public:
  RegionSource(store::File& f, uint32_t left) : f_(f), left_(left) {}
  int32_t read(uint8_t* dst, size_t n) override {
    if (left_ == 0) return 0;
    if (n > left_) n = left_;
    const int32_t r = f_.read(dst, n);
    if (r > 0) left_ -= static_cast<uint32_t>(r);
    return r;
  }

 private:
  store::File& f_;
  uint32_t left_;
};

class CrcSink : public inflate::Sink {
 public:
  explicit CrcSink(inflate::Sink& out) : out_(out) {}
  bool write(const uint8_t* d, size_t n) override {
    crc = inflate::crc32Update(crc, d, n);
    produced += static_cast<uint32_t>(n);
    return out_.write(d, n);
  }
  uint32_t crc = 0;
  uint32_t produced = 0;

 private:
  inflate::Sink& out_;
};
}  // namespace

Status Archive::find(const char* name, Entry& out) {
  FindCtx c{name, std::strlen(name), &out, false};
  if (c.len == 0 || c.len > kMaxName || !isSafeName(name, c.len)) return Status::NotFound;
  const Status st = scan(findVisit, &c);
  if (st != Status::Ok) return st;
  return c.found ? Status::Ok : Status::NotFound;
}

ExtractResult extract(store::File& f, const Entry& e, inflate::Inflater& inf, const inflate::Window& w,
                      inflate::Sink& out, const Limits& lim) {
  if (e.encrypted()) return {ExtractStatus::Encrypted, 0};
  if (e.method != 0 && e.method != 8) return {ExtractStatus::Unsupported, 0};
  if (e.uncompressedSize > lim.maxOutput) return {ExtractStatus::TooLarge, 0};
  uint8_t lh[kLocalSize];
  bool io = false;
  if (!rawRead(f, e.localOffset, lh, kLocalSize, io)) return {io ? ExtractStatus::IoError : ExtractStatus::Corrupt, 0};
  if (u32(lh) != kSigLocal) return {ExtractStatus::Corrupt, 0};
  const uint64_t dataStart = static_cast<uint64_t>(e.localOffset) + kLocalSize + u16(lh + 26) + u16(lh + 28);
  if (dataStart + e.compressedSize > f.size()) return {ExtractStatus::Corrupt, 0};
  uint64_t limit = e.uncompressedSize;
  uint64_t ratioCap = static_cast<uint64_t>(e.compressedSize) * lim.maxRatio;
  if (ratioCap < lim.ratioFloor) ratioCap = lim.ratioFloor;
  if (limit > ratioCap) limit = ratioCap;
  if (!f.seek(static_cast<uint32_t>(dataStart))) return {ExtractStatus::IoError, 0};
  CrcSink sink(out);
  if (e.method == 0) {
    uint32_t left = e.compressedSize;
    while (left > 0) {
      if (sink.produced >= limit) return {ExtractStatus::Truncated, sink.produced};
      size_t n = left < inflate::kSegmentSize ? left : inflate::kSegmentSize;
      if (n > limit - sink.produced) n = static_cast<size_t>(limit - sink.produced);
      const int32_t r = f.read(w.seg[0], n);
      if (r < 0) return {ExtractStatus::IoError, sink.produced};
      if (r == 0) return {ExtractStatus::Corrupt, sink.produced};
      left -= static_cast<uint32_t>(r);
      if (!sink.write(w.seg[0], static_cast<size_t>(r))) return {ExtractStatus::Stopped, sink.produced};
    }
  } else {
    RegionSource src(f, e.compressedSize);
    switch (inf.run(src, w, sink, static_cast<uint32_t>(limit))) {
      case inflate::Outcome::Done: break;
      case inflate::Outcome::OutputLimit: return {ExtractStatus::Truncated, sink.produced};
      case inflate::Outcome::IoError: return {ExtractStatus::IoError, sink.produced};
      case inflate::Outcome::SinkStopped: return {ExtractStatus::Stopped, sink.produced};
      default: return {ExtractStatus::Corrupt, sink.produced};
    }
  }
  return {sink.crc == e.crc32 ? ExtractStatus::Ok : ExtractStatus::CrcMismatch, sink.produced};
}
}  // namespace cyd::zip
