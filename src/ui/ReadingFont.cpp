#include "ui/ReadingFont.h"

#include <stdlib.h>
#include <string.h>

namespace cyd::ui {

int StoreDataWrapper::read(uint8_t* buf, uint32_t len) {
  if (!f_) return 0;
  const int32_t r = f_->read(buf, len);
  return r < 0 ? 0 : int(r);
}

void StoreDataWrapper::skip(int32_t offset) {
  if (f_) f_->seek(uint32_t(int32_t(f_->position()) + offset));
}

bool StoreDataWrapper::seek(uint32_t offset) { return f_ && f_->seek(offset); }

int32_t StoreDataWrapper::tell() { return f_ ? int32_t(f_->position()) : 0; }

Status ReadingFont::load(store::FileSystem& fs, const char* path) {
  unload();
  file_ = fs.open(path, store::OpenMode::Read);
  if (!file_) return Status::NotFound;

  // Quantidade de glifos (int32 big-endian no início do VLW) para dimensionar a tabela do layout.
  uint8_t hdr[4];
  if (file_->read(hdr, 4) != 4) {
    file_.reset();
    return Status::Corrupt;
  }
  const uint32_t count = (uint32_t(hdr[0]) << 24) | (uint32_t(hdr[1]) << 16) | (uint32_t(hdr[2]) << 8) | hdr[3];
  if (count == 0 || count > 4096) {
    file_.reset();
    return Status::Corrupt;
  }
  const size_t tableBytes = count * sizeof(font::GlyphEntry);
  table_ = static_cast<uint8_t*>(malloc(tableBytes));  // malloc alinha a 4+ bytes
  if (!table_) {
    file_.reset();
    return Status::NoMemory;
  }
  Status st = metrics_.load(*file_, table_, tableBytes);
  if (st != Status::Ok) {
    unload();
    return st;
  }

  wrap_.attach(file_.get());
  file_->seek(0);
  if (!vlw_.loadFont(&wrap_)) {
    unload();
    return Status::NoMemory;  // a LovyanGFX não diferencia: cabeçalho inválido ou sem memória
  }
  strncpy(path_, path, sizeof path_ - 1);
  path_[sizeof path_ - 1] = '\0';
  loaded_ = true;
  return Status::Ok;
}

void ReadingFont::unload() {
  vlw_.unloadFont();
  wrap_.attach(nullptr);
  file_.reset();
  free(table_);
  table_ = nullptr;
  loaded_ = false;
  path_[0] = '\0';
}

}  // namespace cyd::ui
