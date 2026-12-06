#include "store/Bookmarks.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "store/Parse.h"

namespace cyd::store {
namespace {
constexpr uint32_t kFormatVersion = 1;
constexpr const char* kHeader = "versao=1\n";
// Pior linha: 5 + 10 + 10 + 4 dígitos, 5 TABs, o LF, rótulo e trecho sem o NUL.
constexpr size_t kLineMax = 5 + 10 + 10 + 4 + 6 + (kBookmarkLabelMax - 1) + (kBookmarkSnippetMax - 1);
constexpr size_t kFileMax = 16 + size_t(kMaxBookmarks) * kLineMax;

void bookmarksPath(BookId id, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/bookmarks.txt", dir);
}

bool before(const Bookmark& a, const Bookmark& b) {
  return a.chapter != b.chapter ? a.chapter < b.chapter : a.offset < b.offset;
}

// Campo [b, e) de uma linha, sem o separador.
bool nextField(const char*& p, const char* end, const char*& b, const char*& e) {
  if (p > end) return false;
  b = p;
  while (p < end && *p != '\t') ++p;
  e = p;
  ++p;  // pula o TAB (ou passa do fim: o próximo nextField falha)
  return true;
}

bool fieldU32(const char* b, const char* e, uint32_t max, uint32_t& out) {
  char num[12];
  const size_t n = size_t(e - b);
  if (n == 0 || n >= sizeof num) return false;
  std::memcpy(num, b, n);
  num[n] = '\0';
  return detail::parseU32(num, max, out);
}

void fieldText(const char* b, const char* e, char* dst, size_t cap) {
  char tmp[kBookmarkSnippetMax > kBookmarkLabelMax ? kBookmarkSnippetMax : kBookmarkLabelMax];
  size_t n = size_t(e - b);
  if (n >= sizeof tmp) n = sizeof tmp - 1;
  std::memcpy(tmp, b, n);
  tmp[n] = '\0';
  copyField(dst, cap, tmp);
}

bool parseLine(const char* b, const char* end, Bookmark& m) {
  const char* p = b;
  const char *fb, *fe;
  uint32_t v;
  m = Bookmark{};
  if (!nextField(p, end, fb, fe) || !fieldU32(fb, fe, 0xFFFF, v)) return false;
  m.chapter = uint16_t(v);
  if (!nextField(p, end, fb, fe) || !fieldU32(fb, fe, 0xFFFFFFFFu, m.offset)) return false;
  if (!nextField(p, end, fb, fe) || !fieldU32(fb, fe, 0xFFFFFFFFu, m.flowVersion)) return false;
  if (!nextField(p, end, fb, fe) || !fieldU32(fb, fe, 1000, v)) return false;
  m.permille = uint16_t(v);
  if (nextField(p, end, fb, fe)) fieldText(fb, fe, m.label, sizeof m.label);
  if (nextField(p, end, fb, fe)) fieldText(fb, fe, m.snippet, sizeof m.snippet);
  return true;
}

// Interpreta o arquivo inteiro. false se não tem o cabeçalho (não é um bookmarks.txt nosso).
bool parse(const char* text, size_t n, BookmarkList& out) {
  out.count = 0;
  const char* p = text;
  const char* end = text + n;
  bool header = false;
  while (p < end) {
    const char* nl = static_cast<const char*>(std::memchr(p, '\n', size_t(end - p)));
    const char* le = nl ? nl : end;
    const char* lineEnd = (le > p && le[-1] == '\r') ? le - 1 : le;
    if (!header) {
      uint32_t ver = 0;
      char h[16];
      const size_t hn = size_t(lineEnd - p);
      if (hn > 7 && hn < sizeof h && std::memcmp(p, "versao=", 7) == 0) {
        std::memcpy(h, p + 7, hn - 7);
        h[hn - 7] = '\0';
        header = detail::parseU32(h, 0xFFFFFFFFu, ver) && ver == kFormatVersion;
      }
      if (!header) return false;
    } else if (lineEnd > p) {
      Bookmark m;
      if (parseLine(p, lineEnd, m)) out.add(m);  // add mantém a ordem e o limite
    }
    p = le + 1;
  }
  return header;
}
}  // namespace

void copyField(char* dst, size_t cap, const char* src) {
  if (cap == 0) return;
  size_t n = 0;
  bool space = true;  // tira os espaços do começo
  for (const char* s = src; *s; ++s) {
    char c = *s;
    if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    if (c == ' ') {
      if (space) continue;
      space = true;
    } else {
      space = false;
    }
    if (n + 1 >= cap) break;
    dst[n++] = c;
  }
  // Não corta um code point no meio: recua até o início de uma sequência completa.
  if (n > 0) {
    size_t i = n;
    while (i > 0 && (uint8_t(dst[i - 1]) & 0xC0) == 0x80) --i;  // bytes de continuação no fim
    if (i > 0) {
      const uint8_t lead = uint8_t(dst[i - 1]);
      const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
      if (n - (i - 1) < need) n = i - 1;
    }
  }
  while (n > 0 && dst[n - 1] == ' ') --n;
  dst[n] = '\0';
}

int BookmarkList::findInPage(uint16_t chapter, uint32_t start, uint32_t end, uint32_t flowVersion) const {
  for (uint8_t i = 0; i < count; ++i) {
    const Bookmark& b = items[i];
    if (b.chapter != chapter) continue;
    const uint32_t off = effectiveOffset(b, flowVersion);
    if (end > start ? (off >= start && off < end) : off == start) return i;
  }
  return -1;
}

bool BookmarkList::add(const Bookmark& b) {
  if (count >= kMaxBookmarks) return false;
  uint8_t i = count;
  while (i > 0 && before(b, items[i - 1])) {
    items[i] = items[i - 1];
    --i;
  }
  items[i] = b;
  ++count;
  return true;
}

void BookmarkList::removeAt(uint8_t i) {
  if (i >= count) return;
  for (uint8_t j = i; j + 1 < count; ++j) items[j] = items[j + 1];
  --count;
}

uint8_t BookmarkList::removeInPage(uint16_t chapter, uint32_t start, uint32_t end, uint32_t flowVersion) {
  uint8_t removed = 0;
  for (int i; (i = findInPage(chapter, start, end, flowVersion)) >= 0;) {
    removeAt(uint8_t(i));
    ++removed;
  }
  return removed;
}

Status loadBookmarks(FileSystem& fs, BookId id, BookmarkList& out) {
  out.count = 0;
  char path[kBookPathMax];
  bookmarksPath(id, path);
  char* buf = static_cast<char*>(std::malloc(kFileMax));
  if (!buf) return Status::NoMemory;
  size_t n = 0;
  Status st = readWithRecovery(fs, path, reinterpret_cast<uint8_t*>(buf), kFileMax, n);
  if (st == Status::Ok && parse(buf, n, out)) {
    st = Status::Ok;
  } else if (st == Status::NotFound || st == Status::IoError) {
    // st fica
  } else if (readBackup(fs, path, reinterpret_cast<uint8_t*>(buf), kFileMax, n) == Status::Ok &&
             parse(buf, n, out)) {
    st = Status::Ok;  // X ilegível ou inválido: ADR-0012 §4 manda usar X.bak
  } else {
    out.count = 0;
    st = Status::Corrupt;
  }
  std::free(buf);
  return st;
}

Status saveBookmarks(FileSystem& fs, BookId id, const BookmarkList& list) {
  char dir[kBookPathMax], path[kBookPathMax];
  bookDirPath(id, dir);
  bookmarksPath(id, path);
  char* buf = static_cast<char*>(std::malloc(kFileMax));
  if (!buf) return Status::NoMemory;
  size_t n = std::strlen(kHeader);
  std::memcpy(buf, kHeader, n);
  for (uint8_t i = 0; i < list.count && i < kMaxBookmarks; ++i) {
    const Bookmark& b = list.items[i];
    char label[kBookmarkLabelMax], snippet[kBookmarkSnippetMax];
    copyField(label, sizeof label, b.label);
    copyField(snippet, sizeof snippet, b.snippet);
    const int w = std::snprintf(buf + n, kFileMax - n, "%u\t%lu\t%lu\t%u\t%s\t%s\n", unsigned(b.chapter),
                                static_cast<unsigned long>(b.offset), static_cast<unsigned long>(b.flowVersion),
                                unsigned(b.permille > 1000 ? 1000 : b.permille), label, snippet);
    if (w < 0 || size_t(w) >= kFileMax - n) break;  // não acontece (kFileMax cobre a pior linha)
    n += size_t(w);
  }
  Status st = fs.mkdirs(dir) ? writeAtomically(fs, path, reinterpret_cast<const uint8_t*>(buf), n) : Status::IoError;
  std::free(buf);
  return st;
}

}  // namespace cyd::store
