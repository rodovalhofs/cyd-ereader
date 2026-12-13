#include "store/BookFiles.h"

#include <cstdio>
#include <cstring>

#include "store/AtomicWrite.h"
#include "store/KeyValue.h"
#include "store/Parse.h"

namespace cyd::store {
namespace {
constexpr uint32_t kFormatVersion = 1;

void bookDir(BookId id, char out[40]) {
  char hex[17];
  bookIdToHex(id, hex);
  std::snprintf(out, 40, "/.cyd/books/%s", hex);
}
void bookFile(BookId id, const char* name, char out[64]) {
  char dir[40];
  bookDir(id, dir);
  std::snprintf(out, 64, "%s/%s", dir, name);
}

// Lê e interpreta um arquivo de livro. NotFound se ausente; Corrupt se ilegível/inválido.
template <typename Parser>
Status loadFile(FileSystem& fs, BookId id, const char* name, Parser& parser) {
  char path[64];
  bookFile(id, name, path);
  uint8_t buf[256];
  size_t n = 0;
  const auto parse = [&]() {
    parser = Parser{};
    parseKeyValues(reinterpret_cast<const char*>(buf), n,
                   [](const char* k, const char* v, void* c) { static_cast<Parser*>(c)->pair(k, v); }, &parser);
    return parser.valid();
  };
  const Status st = readWithRecovery(fs, path, buf, sizeof buf, n);
  if (st == Status::NotFound || st == Status::IoError) return st;
  if (st == Status::Ok && parse()) return Status::Ok;
  // X legível mas inválido (ou grande demais): ADR-0012 §4 manda usar X.bak.
  if (readBackup(fs, path, buf, sizeof buf, n) == Status::Ok && parse()) return Status::Ok;
  return Status::Corrupt;
}

Status saveFile(FileSystem& fs, BookId id, const char* name, const char* text, int len) {
  if (len < 0) return Status::IoError;
  char dir[40], path[64];
  bookDir(id, dir);
  if (!fs.mkdirs(dir)) return Status::IoError;
  bookFile(id, name, path);
  return writeAtomically(fs, path, reinterpret_cast<const uint8_t*>(text), static_cast<size_t>(len));
}

struct MetaParser {
  bool haveVersion = false, haveEnc = false, haveMode = false;
  BookMeta m{text::Encoding::Utf8, 0};
  void pair(const char* k, const char* v) {
    uint32_t n;
    if (!std::strcmp(k, "versao")) {
      haveVersion = detail::parseU32(v, 0xFFFFFFFFu, n) && n == kFormatVersion;
    } else if (!std::strcmp(k, "codificacao")) {
      if (!std::strcmp(v, "utf8")) { m.encoding = text::Encoding::Utf8; haveEnc = true; }
      else if (!std::strcmp(v, "cp1252")) { m.encoding = text::Encoding::Cp1252; haveEnc = true; }
      else haveEnc = false;
    } else if (!std::strcmp(k, "modo_paragrafo")) {
      haveMode = detail::parseU32(v, 255, n);
      if (haveMode) m.paragraphMode = static_cast<uint8_t>(n);
    }
  }
  bool valid() const { return haveVersion && haveEnc && haveMode; }
};

struct ProgressParser {
  bool haveVersion = false, haveChapter = false, haveOffset = false, havePermille = false,
       haveFlow = false, haveProblem = false;
  BookProgress p{0, 0, 0, 0, false};
  void pair(const char* k, const char* v) {
    uint32_t n;
    if (!std::strcmp(k, "versao")) {
      haveVersion = detail::parseU32(v, 0xFFFFFFFFu, n) && n == kFormatVersion;
    } else if (!std::strcmp(k, "capitulo")) {
      haveChapter = detail::parseU32(v, 0xFFFF, n);
      if (haveChapter) p.chapter = static_cast<uint16_t>(n);
    } else if (!std::strcmp(k, "offset")) {
      haveOffset = detail::parseU32(v, 0xFFFFFFFFu, n);
      if (haveOffset) p.offset = n;
    } else if (!std::strcmp(k, "permille")) {
      havePermille = detail::parseU32(v, 1000, n);
      if (havePermille) p.permille = static_cast<uint16_t>(n);
    } else if (!std::strcmp(k, "versao_fluxo")) {
      haveFlow = detail::parseU32(v, 0xFFFFFFFFu, n);
      if (haveFlow) p.flowVersion = n;
    } else if (!std::strcmp(k, "problema")) {
      haveProblem = detail::parseBool(v, p.problem);
    }
  }
  bool valid() const {
    return haveVersion && haveChapter && haveOffset && havePermille && haveFlow && haveProblem;
  }
};
}  // namespace

Status loadMeta(FileSystem& fs, BookId id, BookMeta& out) {
  MetaParser p;
  const Status st = loadFile(fs, id, "meta.txt", p);
  if (st == Status::Ok) out = p.m;
  return st;
}

Status saveMeta(FileSystem& fs, BookId id, const BookMeta& meta) {
  char text[96];
  const int n = std::snprintf(text, sizeof text, "versao=%u\ncodificacao=%s\nmodo_paragrafo=%u\n",
                              static_cast<unsigned>(kFormatVersion),
                              meta.encoding == text::Encoding::Cp1252 ? "cp1252" : "utf8",
                              static_cast<unsigned>(meta.paragraphMode));
  return saveFile(fs, id, "meta.txt", text, n);
}

Status loadProgress(FileSystem& fs, BookId id, BookProgress& out) {
  ProgressParser p;
  const Status st = loadFile(fs, id, "progress.txt", p);
  if (st == Status::Ok) out = p.p;
  return st;
}

Status saveProgress(FileSystem& fs, BookId id, const BookProgress& p) {
  char text[160];
  const int n = std::snprintf(
      text, sizeof text, "versao=%u\ncapitulo=%u\noffset=%lu\npermille=%u\nversao_fluxo=%lu\nproblema=%u\n",
      static_cast<unsigned>(kFormatVersion), static_cast<unsigned>(p.chapter),
      static_cast<unsigned long>(p.offset), static_cast<unsigned>(p.permille),
      static_cast<unsigned long>(p.flowVersion), p.problem ? 1u : 0u);
  return saveFile(fs, id, "progress.txt", text, n);
}

void bookDirPath(BookId id, char out[kBookPathMax]) {
  char hex[17];
  bookIdToHex(id, hex);
  std::snprintf(out, kBookPathMax, "/.cyd/books/%s", hex);
}
void bookIndexPath(BookId id, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/book.idx", dir);
}
void bookThumbPath(BookId id, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/thumb.565", dir);
}
void flowDirPath(BookId id, uint32_t flowVersion, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/flow/%lu", dir, static_cast<unsigned long>(flowVersion));
}
void chapterFlowPath(BookId id, uint32_t flowVersion, uint16_t chapter, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  flowDirPath(id, flowVersion, dir);
  std::snprintf(out, kBookPathMax, "%s/ch%04u.flw", dir, static_cast<unsigned>(chapter));
}
void chapterAnchorPath(BookId id, uint32_t flowVersion, uint16_t chapter, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  flowDirPath(id, flowVersion, dir);
  std::snprintf(out, kBookPathMax, "%s/ch%04u.anc", dir, static_cast<unsigned>(chapter));
}
void chapterImagesPath(BookId id, uint32_t flowVersion, uint16_t chapter, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  flowDirPath(id, flowVersion, dir);
  std::snprintf(out, kBookPathMax, "%s/ch%04u.img", dir, static_cast<unsigned>(chapter));
}
void bookImageDirPath(BookId id, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/img", dir);
}
void bookImagePath(BookId id, uint32_t key, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookImageDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/%08lx.bin", dir, static_cast<unsigned long>(key));
}
void bookCoverPath(BookId id, char out[kBookPathMax]) {
  char dir[kBookPathMax];
  bookDirPath(id, dir);
  std::snprintf(out, kBookPathMax, "%s/cover.jpg", dir);
}
void tempPathOf(const char* path, char* out, size_t cap) { std::snprintf(out, cap, "%s.tmp", path); }

Status commitTemp(FileSystem& fs, const char* tmp, const char* path) {
  if (fs.exists(path) && !fs.remove(path)) {
    fs.remove(tmp);
    return Status::IoError;
  }
  if (!fs.rename(tmp, path)) {
    fs.remove(tmp);
    return Status::IoError;
  }
  return Status::Ok;
}

}  // namespace cyd::store
