#include "epub/BookCache.h"

#include <cstring>

#include "store/BookFiles.h"

namespace cyd::epub {

int32_t HookedFile::read(uint8_t* dst, size_t n) {
  if (hook_ && !hook_(ctx_, in_.position(), false)) return -1;
  return in_.read(dst, n);
}

int32_t HookedFile::write(const uint8_t* src, size_t n) {
  if (hook_ && !hook_(ctx_, in_.position(), true)) return -1;
  return in_.write(src, n);
}

Status loadIndex(store::FileSystem& fs, store::BookId id, BookInfo& info) {
  char path[store::kBookPathMax];
  store::bookIndexPath(id, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return fs.exists(path) ? Status::IoError : Status::NotFound;
  BookIndex bi;
  return bi.open(*f, info);
}

IndexResult ensureIndex(store::FileSystem& fs, store::BookId id, store::File& epub, Workspace& ws,
                        const inflate::Window& win, BookInfo& info, bool& created) {
  created = false;
  const Status ls = loadIndex(fs, id, info);
  if (ls == Status::Ok) return IndexResult{Status::Ok, Problem::None, 0};
  if (ls == Status::IoError) return IndexResult{Status::IoError, Problem::Io, 0};
  // Ausente ou inválido (outra versão do formato): indexa de novo.
  char dir[store::kBookPathMax], path[store::kBookPathMax], tmp[store::kBookPathMax + 8];
  store::bookDirPath(id, dir);
  store::bookIndexPath(id, path);
  store::tempPathOf(path, tmp, sizeof tmp);
  if (!fs.mkdirs(dir)) return IndexResult{Status::IoError, Problem::Io, 0};
  IndexResult r{Status::IoError, Problem::Io, 0};
  {
    auto out = fs.open(tmp, store::OpenMode::WriteTruncate);
    if (!out) return r;
    r = indexBook(epub, *out, ws, win, info);
  }  // fecha antes de renomear
  if (r.status != Status::Ok) {
    fs.remove(tmp);
    return r;
  }
  if (store::commitTemp(fs, tmp, path) != Status::Ok) return IndexResult{Status::IoError, Problem::Io, 0};
  created = true;
  return r;
}

Status spineItemOf(store::FileSystem& fs, store::BookId id, uint16_t ch, SpineItem& out) {
  char path[store::kBookPathMax];
  store::bookIndexPath(id, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return fs.exists(path) ? Status::IoError : Status::NotFound;
  BookIndex bi;
  BookInfo info;
  const Status st = bi.open(*f, info);
  if (st != Status::Ok) return st;
  return bi.spineItem(ch, out);
}

Status spineSizes(store::FileSystem& fs, store::BookId id, uint32_t* sizes, uint16_t n) {
  char path[store::kBookPathMax];
  store::bookIndexPath(id, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return Status::IoError;
  BookIndex bi;
  BookInfo info;
  Status st = bi.open(*f, info);
  if (st != Status::Ok) return st;
  for (uint16_t i = 0; i < n; ++i) {
    SpineItem it;
    st = bi.spineItem(i, it);
    if (st != Status::Ok) return st;
    sizes[i] = it.present ? it.entry.uncompressedSize : 0;
  }
  return Status::Ok;
}

bool chapterReady(store::FileSystem& fs, store::BookId id, uint16_t ch, const SpineItem& item) {
  char path[store::kBookPathMax];
  store::chapterFlowPath(id, kFlowVersion, ch, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return false;
  uint8_t h[kFlowHeaderSize];
  size_t got = 0;
  while (got < sizeof h) {
    const int32_t r = f->read(h + got, sizeof h - got);
    if (r <= 0) return false;
    got += static_cast<size_t>(r);
  }
  FlowHeader fh;
  if (!parseFlowHeader(h, sizeof h, fh) || f->size() != kFlowHeaderSize + fh.bodySize ||
      fh.sourceCrc != item.entry.crc32)
    return false;
  f.reset();
  uint16_t n = 0;
  return loadAnchors(fs, id, ch, nullptr, 0, n) == Status::Ok;  // sem as âncoras (cache antigo): reconverter
}

namespace {
constexpr uint32_t kAnchorHeader = 8;
void put32le(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t get32le(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
bool readFull(store::File& f, uint8_t* dst, size_t n) {
  size_t got = 0;
  while (got < n) {
    const int32_t r = f.read(dst + got, n - got);
    if (r <= 0) return false;
    got += static_cast<size_t>(r);
  }
  return true;
}
// Fragmentos do sumário que apontam para o capítulo ch (sem repetição), em ws.anchors.
struct WantCtx {
  AnchorScratch* a;
  uint16_t ch;
};
bool wantVisit(const TocEntry& e, void* p) {
  auto* c = static_cast<WantCtx*>(p);
  if (e.spineIndex != c->ch || e.fragment == 0) return true;
  for (uint16_t i = 0; i < c->a->n; ++i)
    if (c->a->want[i] == e.fragment) return true;
  if (c->a->n >= kMaxAnchors) return false;
  c->a->want[c->a->n++] = e.fragment;
  return true;
}
void loadWanted(store::FileSystem& fs, store::BookId id, uint16_t ch, AnchorScratch& a) {
  a.n = 0;
  char path[store::kBookPathMax];
  store::bookIndexPath(id, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return;
  BookIndex bi;
  BookInfo info;
  if (bi.open(*f, info) != Status::Ok) return;
  WantCtx c{&a, ch};
  bi.forEachToc(wantVisit, &c);
}
}  // namespace

Status loadAnchors(store::FileSystem& fs, store::BookId id, uint16_t ch, Anchor* out, uint16_t cap, uint16_t& n) {
  n = 0;
  char path[store::kBookPathMax];
  store::chapterAnchorPath(id, kFlowVersion, ch, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return Status::NotFound;
  uint8_t h[kAnchorHeader];
  if (!readFull(*f, h, sizeof h) || std::memcmp(h, "CYDA", 4) != 0) return Status::Corrupt;
  const uint32_t count = get32le(h + 4);
  if (count > kMaxAnchors || f->size() != kAnchorHeader + count * 8u) return Status::Corrupt;
  for (uint32_t i = 0; i < count && n < cap; ++i) {
    uint8_t r[8];
    if (!readFull(*f, r, sizeof r)) return Status::IoError;
    out[n].hash = get32le(r);
    out[n].offset = get32le(r + 4);
    ++n;
  }
  return Status::Ok;
}

namespace {
struct LocateCtx {
  uint16_t ch;
  uint32_t pos;
  const Anchor* a;
  uint16_t n;
  int32_t idx = 0;
  int32_t found = -1;
};
bool locateVisit(const TocEntry& e, void* p) {
  auto* c = static_cast<LocateCtx*>(p);
  bool before = e.spineIndex < c->ch;
  if (e.spineIndex == c->ch) {
    uint32_t off = 0;
    bool known = e.fragment == 0;
    for (uint16_t i = 0; !known && i < c->n; ++i)
      if (c->a[i].hash == e.fragment) {
        off = c->a[i].offset;
        known = true;
      }
    before = known && off <= c->pos;  // âncora que não existe no capítulo: não marca posição nenhuma
  }
  if (before) c->found = c->idx;
  ++c->idx;
  return true;
}
}  // namespace

int32_t locateToc(BookIndex& bi, uint16_t ch, uint32_t pos, const Anchor* anchors, uint16_t n) {
  LocateCtx c{ch, pos, anchors, n};
  if (bi.forEachToc(locateVisit, &c) != Status::Ok) return -1;
  return c.found;
}

Status anchorOffset(store::FileSystem& fs, store::BookId id, uint16_t ch, uint32_t fragment, uint32_t& off) {
  off = 0;
  if (fragment == 0) return Status::Ok;
  char path[store::kBookPathMax];
  store::chapterAnchorPath(id, kFlowVersion, ch, path);
  auto f = fs.open(path, store::OpenMode::Read);
  if (!f) return Status::NotFound;
  uint8_t h[kAnchorHeader];
  if (!readFull(*f, h, sizeof h) || std::memcmp(h, "CYDA", 4) != 0) return Status::Corrupt;
  const uint32_t count = get32le(h + 4);
  if (count > kMaxAnchors || f->size() != kAnchorHeader + count * 8u) return Status::Corrupt;
  for (uint32_t i = 0; i < count; ++i) {
    uint8_t r[8];
    if (!readFull(*f, r, sizeof r)) return Status::IoError;
    if (get32le(r) == fragment) {
      off = get32le(r + 4);
      return Status::Ok;
    }
  }
  return Status::NotFound;
}

ChapterResult buildChapter(store::FileSystem& fs, store::BookId id, store::File& epub, uint16_t ch,
                           const SpineItem& item, Workspace& ws, const inflate::Window& win) {
  char dir[store::kBookPathMax], path[store::kBookPathMax], tmp[store::kBookPathMax + 8];
  store::flowDirPath(id, kFlowVersion, dir);
  store::chapterFlowPath(id, kFlowVersion, ch, path);
  store::tempPathOf(path, tmp, sizeof tmp);
  if (!fs.mkdirs(dir)) return {Status::IoError, ChapterIssue::Io, 0, 0};
  loadWanted(fs, id, ch, ws.anchors);
  ChapterResult r{Status::IoError, ChapterIssue::Io, 0, 0};
  {
    auto out = fs.open(tmp, store::OpenMode::WriteTruncate);
    if (!out) return r;
    r = convertChapter(epub, item, *out, ws, win);
    if (r.status == Status::Ok && !out->flush()) r = {Status::IoError, ChapterIssue::Io, 0, 0};
  }  // fecha antes de renomear
  if (r.status != Status::Ok) {
    fs.remove(tmp);  // o .tmp com bodySize = 0 não fica para trás
    return r;
  }
  // Âncoras achadas -> chNNNN.anc (antes do .flw: .flw pronto implica .anc pronto).
  char anc[store::kBookPathMax], atmp[store::kBookPathMax + 8];
  store::chapterAnchorPath(id, kFlowVersion, ch, anc);
  store::tempPathOf(anc, atmp, sizeof atmp);
  bool ok = false;
  {
    auto out = fs.open(atmp, store::OpenMode::WriteTruncate);
    if (out) {
      uint32_t count = 0;
      for (uint16_t i = 0; i < ws.anchors.n; ++i)
        if (ws.anchors.off[i] != kNoAnchor) ++count;
      uint8_t h[kAnchorHeader] = {'C', 'Y', 'D', 'A', 0, 0, 0, 0};
      put32le(h + 4, count);
      ok = out->write(h, sizeof h) == static_cast<int32_t>(sizeof h);
      for (uint16_t i = 0; ok && i < ws.anchors.n; ++i) {
        if (ws.anchors.off[i] == kNoAnchor) continue;
        uint8_t rec[8];
        put32le(rec, ws.anchors.want[i]);
        put32le(rec + 4, ws.anchors.off[i]);
        ok = out->write(rec, sizeof rec) == static_cast<int32_t>(sizeof rec);
      }
      ok = ok && out->flush();
    }
  }
  if (!ok || store::commitTemp(fs, atmp, anc) != Status::Ok) {
    if (!ok) fs.remove(atmp);
    fs.remove(tmp);
    return {Status::IoError, ChapterIssue::Io, 0, 0};
  }
  if (store::commitTemp(fs, tmp, path) != Status::Ok) return {Status::IoError, ChapterIssue::Io, 0, 0};
  return r;
}

// ------------------------------------------------------------------------------------------------------
bool JpegProbe::write(const uint8_t* data, size_t n) {
  for (size_t i = 0; i < n && st_ != St::Done && st_ != St::Bad; ++i) {
    const uint8_t b = data[i];
    switch (st_) {
      case St::Soi0: st_ = b == 0xFF ? St::Soi1 : St::Bad; break;
      case St::Soi1: st_ = b == 0xD8 ? St::Marker : St::Bad; break;
      case St::Marker: st_ = b == 0xFF ? St::Code : St::Bad; break;
      case St::Code:
        if (b == 0xFF) break;  // preenchimento
        code_ = b;
        if (b == 0xD8 || b == 0x01 || (b >= 0xD0 && b <= 0xD7)) {
          st_ = St::Marker;  // sem comprimento
        } else if (b == 0xD9 || b == 0xDA) {
          st_ = St::Bad;  // fim ou dados antes de qualquer SOF
        } else {
          st_ = St::Len0;
        }
        break;
      case St::Len0: len_ = static_cast<uint16_t>(b << 8); st_ = St::Len1; break;
      case St::Len1: {
        len_ = static_cast<uint16_t>(len_ | b);
        if (len_ < 2) {
          st_ = St::Bad;
          break;
        }
        const bool sof = code_ >= 0xC0 && code_ <= 0xCF && code_ != 0xC4 && code_ != 0xC8 && code_ != 0xCC;
        if (sof) {
          sofN_ = 0;
          st_ = len_ >= 7 ? St::Sof : St::Bad;
        } else {
          skip_ = len_ - 2u;
          st_ = skip_ ? St::Skip : St::Marker;
        }
        break;
      }
      case St::Skip:
        if (--skip_ == 0) st_ = St::Marker;
        break;
      case St::Sof:
        sof_[sofN_++] = b;  // precisão, altura (2), largura (2)
        if (sofN_ == 5) {
          h_ = static_cast<uint16_t>((sof_[1] << 8) | sof_[2]);
          w_ = static_cast<uint16_t>((sof_[3] << 8) | sof_[4]);
          baseline_ = code_ == 0xC0 || code_ == 0xC1;
          st_ = St::Done;
        }
        break;
      case St::Done:
      case St::Bad: break;
    }
  }
  if (st_ == St::Bad || (st_ == St::Done && !usable())) return false;
  return next_ ? next_->write(data, n) : true;
}

}  // namespace cyd::epub
