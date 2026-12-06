#include "library/Catalog.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

#include "store/BookFiles.h"
#include "store/Bookmarks.h"  // store::copyField
#include "store/Parse.h"
#include "text/Collation.h"

namespace cyd::library {
namespace {

constexpr const char* kCatalogDir = "/.cyd";
constexpr const char* kHeader = "versao=1";

// Linhas de um arquivo, em pedaços pequenos (pilha). Linha maior que o buffer é pulada inteira.
class LineScanner {
 public:
  explicit LineScanner(store::File& f) : f_(f) {}
  // true com uma linha em out (sem o LF/CR); false no fim. ioError() distingue o fim de uma falha.
  bool next(char* out, size_t cap) {
    size_t n = 0;
    bool tooLong = false;
    for (;;) {
      if (pos_ == len_) {
        const int32_t r = f_.read(reinterpret_cast<uint8_t*>(chunk_), sizeof chunk_);
        if (r < 0) {
          err_ = true;
          return false;
        }
        if (r == 0) {
          if (n == 0 && !tooLong) return false;
          break;  // última linha sem LF
        }
        pos_ = 0;
        len_ = size_t(r);
      }
      const char c = chunk_[pos_++];
      if (c == '\n') {
        if (tooLong) {  // descarta e segue para a próxima
          n = 0;
          tooLong = false;
          continue;
        }
        break;
      }
      if (n + 1 < cap) out[n++] = c;
      else tooLong = true;
    }
    if (tooLong) return next(out, cap);  // última linha longa demais: nada
    if (n > 0 && out[n - 1] == '\r') --n;
    out[n] = '\0';
    return true;
  }
  bool ioError() const { return err_; }

 private:
  store::File& f_;
  char chunk_[128];
  size_t pos_ = 0, len_ = 0;
  bool err_ = false;
};

// "<carimbo>\t<caminho>\t<titulo>\t<autor>[\t<marcas>]" -> registro (aponta para dentro de line, que é
// modificada).
bool parseRecord(char* line, CatalogRecord& r) {
  char* f[5];
  int nf = 0;
  f[nf++] = line;
  for (char* p = line; *p && nf < 5; ++p) {
    if (*p == '\t') {
      *p = '\0';
      f[nf++] = p + 1;
    }
  }
  if (nf < 2) return false;
  // As marcas são o último campo: um TAB a mais nelas é lixo (corta).
  if (nf == 5) {
    char* t = std::strchr(f[4], '\t');
    if (t) *t = '\0';
  }
  uint32_t stamp;
  if (!store::detail::parseU32(f[0], 0xFFFFFFFFu, stamp) || f[1][0] != '/') return false;
  r.stamp = stamp;
  r.path = f[1];
  r.title = nf > 2 ? f[2] : "";
  r.author = nf > 3 ? f[3] : "";
  r.read = nf > 4 && std::strchr(f[4], 'L') != nullptr;
  return true;
}

// Linha do catálogo em out (com o LF); false se não couber.
bool formatRecord(char* out, size_t cap, uint32_t stamp, const char* path, const char* title, const char* author,
                  bool read, size_t& len) {
  const int n = std::snprintf(out, cap, "%lu\t%s\t%s\t%s%s\n", static_cast<unsigned long>(stamp), path, title,
                              author, read ? "\tL" : "");
  if (n <= 0 || size_t(n) >= cap) return false;
  len = size_t(n);
  return true;
}

bool hasControl(const char* s) {
  for (; *s; ++s)
    if (*s == '\t' || *s == '\n' || *s == '\r') return true;
  return false;
}

struct Key {
  const char* title;
  const char* author;
  uint32_t stamp;
};

// Bump allocator sobre o rascunho para as chaves de texto.
struct Pool {
  char* p;
  char* end;
  bool shortOf = false;
  const char* dup(const char* s, size_t maxBytes) {
    const size_t want = std::strlen(s) + 1;
    const size_t cap = want < maxBytes ? want : maxBytes;
    if (size_t(end - p) < cap) {
      shortOf = true;
      return nullptr;
    }
    store::copyField(p, cap, s);
    const char* out = p;
    p += std::strlen(p) + 1;
    return out;
  }
};

}  // namespace

void stripBookExtension(const char* name, char* out, size_t cap) {
  if (cap == 0) return;
  std::snprintf(out, cap, "%s", name);
  char* dot = std::strrchr(out, '.');
  if (!dot || dot == out) return;
  if (formatFromName(out) != BookFormat::Unsupported) *dot = '\0';
}

Status forEachCatalog(store::FileSystem& fs, bool (*visit)(const CatalogRecord&, void*), void* ctx) {
  std::unique_ptr<store::File> f = fs.open(kCatalogPath, store::OpenMode::Read);
  if (!f) return fs.exists(kCatalogPath) ? Status::IoError : Status::NotFound;
  LineScanner sc(*f);
  char line[kCatalogLineMax + 1];
  bool header = false;
  while (sc.next(line, sizeof line)) {
    if (!header) {
      if (std::strcmp(line, kHeader) != 0) return Status::Corrupt;
      header = true;
      continue;
    }
    CatalogRecord r;
    if (!parseRecord(line, r)) continue;
    if (!visit(r, ctx)) break;
  }
  if (sc.ioError()) return Status::IoError;
  return header ? Status::Ok : Status::Corrupt;
}

namespace {
// touchCatalog / markCatalogRead: este livro passa a ser o mais recente; setRead acrescenta a marca de lido (a
// que já houver é mantida).
Status upsertCatalog(store::FileSystem& fs, const char* path, const char* title, const char* author, bool setRead,
                     uint32_t* stampOut) {
  if (!path || path[0] != '/' || std::strlen(path) >= kCatalogLineMax / 2 || hasControl(path))
    return Status::Unsupported;
  char t[kCatalogTitleMax], a[kCatalogAuthorMax];
  store::copyField(t, sizeof t, title ? title : "");
  store::copyField(a, sizeof a, author ? author : "");

  // 1ª passada: quantos, o maior carimbo e se o mais recente já é este livro com os mesmos dados.
  struct Scan {
    const char* path;
    const char* t;
    const char* a;
    size_t count = 0;
    bool present = false;
    uint32_t maxStamp = 0;
    bool topIsSame = false;
    bool wasRead = false;
    bool setRead;
  } s{path, t, a};
  s.setRead = setRead;
  const Status st = forEachCatalog(
      fs,
      [](const CatalogRecord& r, void* p) {
        Scan& s = *static_cast<Scan*>(p);
        ++s.count;
        const bool same = std::strcmp(r.path, s.path) == 0;
        if (same) {
          s.present = true;
          s.wasRead = r.read;
        }
        if (s.count == 1 || r.stamp >= s.maxStamp) {
          s.maxStamp = r.stamp;
          s.topIsSame = same && std::strcmp(r.title, s.t) == 0 && std::strcmp(r.author, s.a) == 0 &&
                        (r.read || !s.setRead);
        }
        return true;
      },
      &s);
  if (st == Status::IoError) return st;
  const bool haveOld = st == Status::Ok;  // NotFound/Corrupt: recomeça do zero
  if (haveOld && s.topIsSame) {
    if (stampOut) *stampOut = s.maxStamp;
    return Status::Ok;
  }
  const size_t others = haveOld ? s.count - (s.present ? 1 : 0) : 0;
  size_t drop = others + 1 > kCatalogMax ? others + 1 - kCatalogMax : 0;
  const uint32_t stamp = (haveOld ? s.maxStamp : 0) + 1;
  const bool read = setRead || (haveOld && s.wasRead);

  // 2ª passada: copia os outros (menos os mais antigos que passaram do limite) e põe este no fim.
  if (!fs.mkdirs(kCatalogDir)) return Status::IoError;
  char tmp[64];
  store::tempPathOf(kCatalogPath, tmp, sizeof tmp);
  std::unique_ptr<store::File> out = fs.open(tmp, store::OpenMode::WriteTruncate);
  if (!out) return Status::IoError;
  char line[kCatalogLineMax + 1];
  bool ok = true;
  auto writeStr = [&](const char* str, size_t n) {
    if (ok && out->write(reinterpret_cast<const uint8_t*>(str), n) != int32_t(n)) ok = false;
  };
  writeStr(kHeader, std::strlen(kHeader));
  writeStr("\n", 1);
  if (haveOld) {
    std::unique_ptr<store::File> in = fs.open(kCatalogPath, store::OpenMode::Read);
    if (!in) {
      ok = false;
    } else {
      LineScanner sc(*in);
      char rec[kCatalogLineMax + 1];
      bool header = false;
      while (ok && sc.next(rec, sizeof rec)) {
        if (!header) {
          header = true;
          continue;
        }
        CatalogRecord r;
        if (!parseRecord(rec, r) || std::strcmp(r.path, path) == 0) continue;
        if (drop > 0) {
          --drop;
          continue;
        }
        size_t n = 0;
        if (formatRecord(line, sizeof line, r.stamp, r.path, r.title, r.author, r.read, n)) writeStr(line, n);
      }
      if (sc.ioError()) ok = false;
    }
  }
  size_t n = 0;
  if (!formatRecord(line, sizeof line, stamp, path, t, a, read, n)) ok = false;
  else writeStr(line, n);
  if (ok && !out->flush()) ok = false;
  out.reset();  // fecha antes de renomear
  if (!ok) {
    fs.remove(tmp);
    return Status::IoError;
  }
  const Status cs = store::commitTemp(fs, tmp, kCatalogPath);
  if (cs == Status::Ok && stampOut) *stampOut = stamp;
  return cs;
}
}  // namespace

Status touchCatalog(store::FileSystem& fs, const char* path, const char* title, const char* author,
                    uint32_t* stampOut) {
  return upsertCatalog(fs, path, title, author, false, stampOut);
}

Status markCatalogRead(store::FileSystem& fs, const char* path, const char* title, const char* author,
                       uint32_t* stampOut) {
  return upsertCatalog(fs, path, title, author, true, stampOut);
}

size_t sortScratchMin(size_t n) { return n * (sizeof(Key) + sizeof(uint16_t)) + alignof(Key); }
size_t sortScratchFull(size_t n) { return sortScratchMin(n) + n * (kSortTitleMax + kSortAuthorMax); }

Status sortListing(store::FileSystem& fs, const char* folder, FolderListing& listing, store::LibrarySort order,
                   void* scratch, size_t scratchBytes, SortResult* result, const char* lastPath, char* lastTitle,
                   size_t lastTitleCap) {
  if (lastTitle && lastTitleCap) lastTitle[0] = '\0';
  SortResult res;
  const size_t n = listing.count();
  if (!scratch || scratchBytes < sortScratchMin(n)) return Status::NoMemory;
  // Rascunho: [chaves][permutação][textos].
  uintptr_t base = reinterpret_cast<uintptr_t>(scratch);
  base = (base + alignof(Key) - 1) & ~uintptr_t(alignof(Key) - 1);
  Key* keys = reinterpret_cast<Key*>(base);
  uint16_t* perm = reinterpret_cast<uint16_t*>(keys + n);
  Pool pool{reinterpret_cast<char*>(perm + n), static_cast<char*>(scratch) + scratchBytes};
  for (size_t i = 0; i < n; ++i) keys[i] = Key{nullptr, nullptr, 0};

  struct Ctx {
    const char* folder;
    size_t folderLen;
    FolderListing* listing;
    Key* keys;
    Pool* pool;
    SortResult* res;
    const char* lastPath;
    char* lastTitle;
    size_t lastTitleCap;
  } c{folder, std::strlen(folder), &listing, keys, &pool, &res, lastPath, lastTitle, lastTitleCap};
  const Status st = forEachCatalog(
      fs,
      [](const CatalogRecord& r, void* p) {
        Ctx& c = *static_cast<Ctx*>(p);
        if (c.lastPath && c.lastTitle && c.lastTitleCap && std::strcmp(r.path, c.lastPath) == 0)
          store::copyField(c.lastTitle, c.lastTitleCap, r.title);
        if (std::strncmp(r.path, c.folder, c.folderLen) != 0 || r.path[c.folderLen] != '/') return true;
        const char* name = r.path + c.folderLen + 1;
        if (!*name || std::strchr(name, '/')) return true;  // subpasta: não é desta listagem
        for (size_t i = 0; i < c.listing->count(); ++i) {
          const Entry& e = c.listing->at(i);
          if (e.kind != EntryKind::Book || std::strcmp(e.name, name) != 0) continue;
          Key& k = c.keys[i];
          if (k.stamp == 0 && !k.title) ++c.res->matched;
          c.listing->setRead(i, r.read);
          k.stamp = r.stamp;
          if (r.title[0]) k.title = c.pool->dup(r.title, kSortTitleMax);
          if (r.author[0]) k.author = c.pool->dup(r.author, kSortAuthorMax);
          break;
        }
        return true;
      },
      &c);
  if (st == Status::IoError) return st;  // a listagem fica como estava (por nome)

  for (size_t i = 0; i < n; ++i) {
    const Entry& e = listing.at(i);
    if (!keys[i].title) {
      char name[kSortTitleMax];
      stripBookExtension(e.name, name, sizeof name);
      keys[i].title = e.kind == EntryKind::Book ? pool.dup(name, kSortTitleMax) : nullptr;
      if (!keys[i].title) keys[i].title = e.name;
    }
    if (!keys[i].author) keys[i].author = "";
    perm[i] = uint16_t(i);
  }
  res.shortScratch = pool.shortOf;

  std::sort(perm, perm + n, [&](uint16_t ia, uint16_t ib) {
    const Entry& a = listing.at(ia);
    const Entry& b = listing.at(ib);
    if (a.kind != b.kind) return a.kind == EntryKind::Collection;
    const Key& ka = keys[ia];
    const Key& kb = keys[ib];
    int c = 0;
    if (a.kind == EntryKind::Book) {
      if (order == store::LibrarySort::Recent && ka.stamp != kb.stamp) return ka.stamp > kb.stamp;
      if (order == store::LibrarySort::Author) {
        const bool ea = !ka.author[0], eb = !kb.author[0];
        if (ea != eb) return eb;  // com autor primeiro
        c = text::compareTitles(ka.author, kb.author);
        if (c != 0) return c < 0;
      }
      c = text::compareTitles(ka.title, kb.title);
      if (c != 0) return c < 0;
    }
    c = text::compareTitles(a.name, b.name);
    if (c != 0) return c < 0;
    return ia < ib;
  });
  listing.permute(perm);
  if (result) *result = res;
  return Status::Ok;
}

}  // namespace cyd::library
