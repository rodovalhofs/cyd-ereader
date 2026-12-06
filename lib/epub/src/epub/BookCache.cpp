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
  return parseFlowHeader(h, sizeof h, fh) && f->size() == kFlowHeaderSize + fh.bodySize &&
         fh.sourceCrc == item.entry.crc32;
}

ChapterResult buildChapter(store::FileSystem& fs, store::BookId id, store::File& epub, uint16_t ch,
                           const SpineItem& item, Workspace& ws, const inflate::Window& win) {
  char dir[store::kBookPathMax], path[store::kBookPathMax], tmp[store::kBookPathMax + 8];
  store::flowDirPath(id, kFlowVersion, dir);
  store::chapterFlowPath(id, kFlowVersion, ch, path);
  store::tempPathOf(path, tmp, sizeof tmp);
  if (!fs.mkdirs(dir)) return {Status::IoError, ChapterIssue::Io, 0, 0};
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
