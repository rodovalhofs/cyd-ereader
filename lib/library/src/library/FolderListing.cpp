#include "library/FolderListing.h"
#include <cstring>
#include "text/Collation.h"

namespace cyd::library {
namespace {
constexpr bool kEpubEnabled = true;  // fase 2c (0.4.0): EPUB aparece na biblioteca

bool equalsNoCase(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b) {
    char ca = (*a >= 'A' && *a <= 'Z') ? static_cast<char>(*a + 32) : *a;
    if (ca != *b) return false;
  }
  return *a == *b;
}

struct Ctx {
  FolderListing* self;
  char* arena;
  size_t arenaBytes;
  size_t* arenaUsed;
  Entry* entries;
  size_t maxEntries;
  size_t* count;
  bool truncated;
};

bool onEntry(const store::DirEntry& e, void* p) {
  Ctx& c = *static_cast<Ctx*>(p);
  if (!e.name || e.name[0] == '\0' || e.name[0] == '.') return true;
  Entry ent{};
  if (e.isDir) {
    ent.kind = EntryKind::Collection;
    ent.format = BookFormat::Unsupported;
  } else {
    ent.kind = EntryKind::Book;
    ent.format = formatFromName(e.name);
    if (ent.format == BookFormat::Unsupported) return true;
    if (ent.format == BookFormat::Epub && !kEpubEnabled) return true;
  }
  size_t len = std::strlen(e.name) + 1;
  if (*c.count >= c.maxEntries || len > c.arenaBytes - *c.arenaUsed) {
    c.truncated = true;
    return false;
  }
  char* dst = c.arena + *c.arenaUsed;
  std::memcpy(dst, e.name, len);
  *c.arenaUsed += len;
  ent.name = dst;
  ent.size = e.isDir ? 0 : e.size;
  c.entries[(*c.count)++] = ent;
  return true;
}

bool before(const Entry& a, const Entry& b) {
  if (a.kind != b.kind) return a.kind == EntryKind::Collection;
  return text::compareTitles(a.name, b.name) < 0;
}
}  // namespace

BookFormat formatFromName(const char* name) {
  if (!name) return BookFormat::Unsupported;
  const char* dot = std::strrchr(name, '.');
  if (!dot) return BookFormat::Unsupported;
  if (equalsNoCase(dot, ".txt")) return BookFormat::Txt;
  if (equalsNoCase(dot, ".epub")) return BookFormat::Epub;
  if (equalsNoCase(dot, ".cydq")) return BookFormat::Comic;
  return BookFormat::Unsupported;
}

int indexOfBook(const FolderListing& listing, const char* name) {
  if (!name) return -1;
  for (size_t i = 0; i < listing.count(); ++i) {
    const Entry& e = listing.at(i);
    if (e.kind == EntryKind::Book && std::strcmp(e.name, name) == 0) return int(i);
  }
  return -1;
}

int nextBookIndex(const FolderListing& listing, const char* name) {
  const int self = indexOfBook(listing, name);
  if (self < 0) return -1;
  for (size_t i = size_t(self) + 1; i < listing.count(); ++i)
    if (listing.at(i).kind == EntryKind::Book) return int(i);
  return -1;
}

void FolderListing::permute(uint16_t* order) {
  constexpr uint16_t kDone = 0x8000;
  for (size_t i = 0; i < count_; ++i) {
    if (order[i] & kDone) continue;
    const Entry first = entries_[i];
    size_t j = i;
    for (;;) {  // segue o ciclo i -> order[i] -> ...
      const size_t k = order[j] & uint16_t(~kDone);
      order[j] |= kDone;
      if (k == i) {
        entries_[j] = first;
        break;
      }
      entries_[j] = entries_[k];
      j = k;
    }
  }
}

Status FolderListing::load(store::FileSystem& fs, const char* folderPath) {
  arenaUsed_ = 0;
  count_ = 0;
  Ctx c{this, arena_, arenaBytes_, &arenaUsed_, entries_, maxEntries_, &count_, false};
  Status st = fs.list(folderPath, onEntry, &c);
  // insertion sort (N pequeno, sem alocação)
  for (size_t i = 1; i < count_; ++i) {
    Entry key = entries_[i];
    size_t j = i;
    while (j > 0 && before(key, entries_[j - 1])) {
      entries_[j] = entries_[j - 1];
      --j;
    }
    entries_[j] = key;
  }
  if (c.truncated) return Status::Truncated;
  return st;
}
}  // namespace cyd::library
