// Fonte de leitura VLW: o MESMO VLW alimenta o layout (font::VlwMetrics) e o desenho (lgfx::VLWfont) —
// ADR-0004 §2 e §4. Origens (fase 2b):
//   Flash (padrão): os 5 VLW da Literata embutidos no firmware (src/ui/generated), lidos direto da flash
//     mapeada em memória por um PointerWrapper. RAM: só as tabelas (~2,6 KB do layout + ~3 KB da LovyanGFX).
//   Ram: a mesma fonte embutida copiada para a RAM (fonte.memoria=ram; comparação A/B com a bancada) ou um
//     VLW do SD (override /.cyd/fonts/leitura-<px>.vlw) copiado inteiro, como na 0.2.0 (issue #3).
//   Sd: VLW do SD lido glifo a glifo (sem bloco contíguo para a cópia, ou o build CYD_PERF_LEGACY=1).
// unload() libera tudo: chamar antes do modo rede (Fase 3) e, no modo SD, antes de remontar o cartão (Flash e
// Ram não deixam arquivo aberto: a fonte sobrevive à remontagem e não é realocada — fragmentação).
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
  enum class Source : uint8_t { None, Flash, Ram, Sd };

  ~ReadingFont() { unload(); }
  // VLW do SD. Ok, NotFound (arquivo ausente), Corrupt (VLW inválido) ou NoMemory.
  Status load(store::FileSystem& fs, const char* path);
  // VLW embutido no firmware (`data` na flash, vive para sempre). copyToRam: copia para a RAM antes (A/B);
  // sem bloco contíguo, fica na flash. `name` identifica a fonte (path(), ex.: "flash:15").
  Status loadEmbedded(const uint8_t* data, uint32_t len, const char* name, bool copyToRam);
  Source source() const { return source_; }
  const char* sourceName() const;  // "flash", "ram", "sd" ou "nenhuma"
  void unload();
  bool loaded() const { return loaded_; }
  const font::FontMetrics& metrics() const { return metrics_; }
  const lgfx::IFont* gfxFont() const { return &vlw_; }
  const char* path() const { return path_; }
  uint32_t glyphCount() const { return metrics_.glyphCount(); }
  bool inRam() const { return ram_ != nullptr; }
  bool needsCard() const { return source_ == Source::Sd; }  // lê glifos do cartão a cada desenho
  uint32_t ramBytes() const { return inRam() ? ramLen_ : 0; }
  // VLW inteiro endereçável (flash mapeada ou cópia na RAM): permite o desenho rápido de glifos
  // (font::blitAlpha8). nullptr no modo SD (glifo a glifo do cartão).
  const uint8_t* mappedData() const { return loaded_ ? mapped_ : nullptr; }
  uint32_t mappedLen() const { return loaded_ ? mappedLen_ : 0; }
  const lgfx::VLWfont& vlw() const { return vlw_; }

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
  const uint8_t* mapped_ = nullptr;  // = ram_ ou o VLW embutido na flash
  uint32_t mappedLen_ = 0;
  lgfx::VLWfont vlw_;
  font::VlwMetrics metrics_;
  uint8_t* table_ = nullptr;
  bool loaded_ = false;
  Source source_ = Source::None;
  char path_[64] = {0};
};

}  // namespace cyd::ui
