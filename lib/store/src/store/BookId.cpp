#include "store/BookId.h"

namespace cyd::store {
namespace {
constexpr uint64_t kOffsetBasis = 14695981039346656037ull;
constexpr uint64_t kPrime = 1099511628211ull;
constexpr size_t kHashedBytes = kBookIdPrefixBytes;

uint64_t fnv(uint64_t h, uint8_t b) { return (h ^ b) * kPrime; }

uint64_t hashSize(uint64_t size) {
  uint64_t h = kOffsetBasis;
  for (int i = 0; i < 8; ++i) h = fnv(h, static_cast<uint8_t>(size >> (8 * i)));  // tamanho, 8 bytes LE
  return h;
}
}  // namespace

BookId bookIdFromPrefix(const uint8_t* prefix, size_t n, uint64_t fileSize) {
  uint64_t h = hashSize(fileSize);
  if (n > kHashedBytes) n = kHashedBytes;
  for (size_t i = 0; i < n; ++i) h = fnv(h, prefix[i]);
  return h;
}

Status computeBookId(File& f, BookId& out) {
  if (!f.seek(0)) return Status::IoError;
  uint64_t h = hashSize(f.size());
  uint8_t buf[256];
  size_t total = 0;
  while (total < kHashedBytes) {
    const size_t want = kHashedBytes - total < sizeof buf ? kHashedBytes - total : sizeof buf;
    const int32_t r = f.read(buf, want);
    if (r < 0) return Status::IoError;
    if (r == 0) break;
    for (int32_t i = 0; i < r; ++i) h = fnv(h, buf[i]);
    total += static_cast<size_t>(r);
  }
  out = h;
  return Status::Ok;
}

void bookIdToHex(BookId id, char out[17]) {
  static const char kDigits[] = "0123456789abcdef";
  for (int i = 0; i < 16; ++i) out[i] = kDigits[(id >> (60 - 4 * i)) & 0xF];
  out[16] = '\0';
}

}  // namespace cyd::store
