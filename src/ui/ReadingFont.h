// Fonte de leitura VLW do SD (/.cyd/fonts): o MESMO arquivo alimenta o layout (font::VlwMetrics) e o
// desenho (lgfx::VLWfont) — ADR-0004 §2 e §4.
// Desempenho (issue #3): o arquivo inteiro é copiado para a RAM (50-68 KB hoje) e a LovyanGFX lê glifos
// por um PointerWrapper — o desenho nunca toca no SD. Sem bloco contíguo para isso, cai para a leitura
// sob demanda do SD (log de aviso; ~2 seeks + 2 leituras por glifo, o que trava a virada). O build
// CYD_PERF_LEGACY=1 força a leitura do SD (comparação A/B na placa).
// unload() libera tudo: chamar antes do modo rede (Fase 3) e, no modo SD, antes de remontar o cartão (na RAM
// nenhum arquivo fica aberto: a fonte sobrevive à remontagem e não é realocada — fragmentação).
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

// PointerWrapper da LovyanGFX com leitura limitada: o original calcula `_length - _index` em uint32 e, com
// _index > _length (seek além do fim), lê fora do buffer. Aqui, fora do buffer devolve 0 bytes e zera o
// destino (o glifo sai em branco, nunca lixo da memória).
class BoundedPointerWrapper : public lgfx::PointerWrapper {
 public:
  int read(uint8_t* buf, uint32_t len) override;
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
  bool inRam() const { return ram_ != nullptr; }
  uint32_t ramBytes() const { return inRam() ? ramLen_ : 0; }

 private:
  Status loadTable(store::File& f);
  bool loadToRam(store::File& f);
  Status loadFromRam();
  Status loadFromSd(std::unique_ptr<store::File> f);

  std::unique_ptr<store::File> file_;  // só no modo SD (fallback/legado)
  StoreDataWrapper wrap_;
  BoundedPointerWrapper ramWrap_;
  uint8_t* ram_ = nullptr;
  uint32_t ramLen_ = 0;
  lgfx::VLWfont vlw_;
  font::VlwMetrics metrics_;
  uint8_t* table_ = nullptr;
  bool loaded_ = false;
  char path_[64] = {0};
};

}  // namespace cyd::ui
