// Fonte de leitura VLW do SD (/.cyd/fonts): o MESMO arquivo alimenta o layout (font::VlwMetrics) e o
// desenho (lgfx::VLWfont, bitmaps lidos sob demanda) — ADR-0004 §2 e §4.
#pragma once
#include <stdint.h>

#include <memory>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "core/Status.h"
#include "font/VlwMetrics.h"
#include "store/FileSystem.h"

namespace cyd::ui {

// DataWrapper da LovyanGFX sobre um store::File (mantém a dependência do SD atrás do store::FileSystem).
class StoreDataWrapper : public lgfx::DataWrapper {
 public:
  void attach(store::File* f) { f_ = f; }
  int read(uint8_t* buf, uint32_t len) override;
  void skip(int32_t offset) override;
  bool seek(uint32_t offset) override;
  void close() override {}
  int32_t tell() override;

 private:
  store::File* f_ = nullptr;
};

class ReadingFont {
 public:
  ~ReadingFont() { unload(); }
  // Ok, NotFound (arquivo ausente), Corrupt (VLW inválido) ou NoMemory.
  Status load(store::FileSystem& fs, const char* path);
  void unload();
  bool loaded() const { return loaded_; }
  const font::FontMetrics& metrics() const { return metrics_; }
  const lgfx::IFont* gfxFont() const { return &vlw_; }
  const char* path() const { return path_; }
  uint32_t glyphCount() const { return metrics_.glyphCount(); }

 private:
  std::unique_ptr<store::File> file_;
  StoreDataWrapper wrap_;
  lgfx::VLWfont vlw_;
  font::VlwMetrics metrics_;
  uint8_t* table_ = nullptr;
  bool loaded_ = false;
  char path_[64] = {0};
};

}  // namespace cyd::ui
