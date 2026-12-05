#include "ui/ReadingFont.h"

#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

#include "hal/HeapProbe.h"
#include "perf_flags.h"

namespace cyd::ui {
namespace {

constexpr uint32_t kMaxRamFontBytes = 160 * 1024;  // teto de sanidade (o maior bloco livre medido é ~110 KB)

// store::File somente leitura sobre a cópia da fonte na RAM (para o VlwMetrics ler a tabela).
class RamFile : public store::File {
 public:
  RamFile(const uint8_t* d, uint32_t n) : d_(d), n_(n) {}
  int32_t read(uint8_t* dst, size_t n) override {
    const uint32_t left = n_ - pos_;
    const uint32_t k = n < left ? uint32_t(n) : left;
    memcpy(dst, d_ + pos_, k);
    pos_ += k;
    return int32_t(k);
  }
  int32_t write(const uint8_t*, size_t) override { return -1; }
  bool seek(uint32_t pos) override {
    if (pos > n_) return false;
    pos_ = pos;
    return true;
  }
  uint32_t position() const override { return pos_; }
  uint32_t size() const override { return n_; }
  bool flush() override { return true; }

 private:
  const uint8_t* d_;
  uint32_t n_;
  uint32_t pos_ = 0;
};

}  // namespace

int BoundedPointerWrapper::read(uint8_t* buf, uint32_t len) {
  const uint32_t left = _index < _length ? _length - _index : 0;
  const uint32_t n = len < left ? len : left;
  if (n) memcpy(buf, _ptr + _index, n);
  if (n < len) memset(buf + n, 0, len - n);
  _index += n;
  return int(n);
}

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

// Tabela do layout (VlwMetrics) a partir de f, posicionado no início.
Status ReadingFont::loadTable(store::File& f) {
  // Quantidade de glifos (int32 big-endian no início do VLW) para dimensionar a tabela do layout.
  uint8_t hdr[4];
  if (!f.seek(0) || f.read(hdr, 4) != 4) return Status::Corrupt;
  const uint32_t count = (uint32_t(hdr[0]) << 24) | (uint32_t(hdr[1]) << 16) | (uint32_t(hdr[2]) << 8) | hdr[3];
  if (count == 0 || count > 4096) return Status::Corrupt;
  const size_t tableBytes = count * sizeof(font::GlyphEntry);
  table_ = static_cast<uint8_t*>(malloc(tableBytes));  // malloc alinha a 4+ bytes
  if (!table_) return Status::NoMemory;
  if (!f.seek(0)) return Status::IoError;
  return metrics_.load(f, table_, tableBytes);
}

// Copia o arquivo inteiro para a RAM. false (sem log de erro grave) se não houver bloco contíguo.
bool ReadingFont::loadToRam(store::File& f) {
  const uint32_t size = f.size();
  if (size < 24 || size > kMaxRamFontBytes) {
    log_w("fonte: %lu B fora do limite da copia na RAM (24..%lu B); lendo glifos do SD (lento)",
          (unsigned long)size, (unsigned long)kMaxRamFontBytes);
    return false;
  }
  uint8_t* p = static_cast<uint8_t*>(malloc(size));  // heap interno de 8 bits (sem PSRAM nesta placa)
  if (!p) {
    log_w("fonte: sem bloco de %lu B para a copia na RAM (maior bloco %lu B); lendo glifos do SD (lento)",
          (unsigned long)size, (unsigned long)hal::HeapProbe::now().largestB);
    return false;
  }
  uint32_t got = 0;
  bool ok = f.seek(0);
  while (ok && got < size) {
    const int32_t r = f.read(p + got, size - got);
    if (r <= 0) ok = false;
    else got += uint32_t(r);
  }
  if (!ok) {
    free(p);
    log_w("fonte: falha lendo %lu B para a RAM; lendo glifos do SD", (unsigned long)size);
    return false;
  }
  ram_ = p;
  ramLen_ = size;
  return true;
}

// Tabela do layout + VLWfont sobre a cópia na RAM (ram_/ramLen_ já preenchidos).
Status ReadingFont::loadFromRam() {
  RamFile rf(ram_, ramLen_);
  const Status st = loadTable(rf);  // valida o tamanho do arquivo contra os bitmaps (VlwMetrics)
  if (st != Status::Ok) return st;
  ramWrap_.set(ram_, ramLen_);
  return vlw_.loadFont(&ramWrap_) ? Status::Ok : Status::NoMemory;  // a LovyanGFX não diferencia os erros
}

Status ReadingFont::loadFromSd(std::unique_ptr<store::File> f) {
  file_ = std::move(f);
  const Status st = loadTable(*file_);
  if (st != Status::Ok) return st;
  wrap_.attach(file_.get());
  file_->seek(0);
  return vlw_.loadFont(&wrap_) ? Status::Ok : Status::NoMemory;
}

const char* ReadingFont::sourceName() const {
  switch (source_) {
    case Source::Flash: return "flash";
    case Source::Ram: return "ram";
    case Source::Sd: return "sd";
    default: return "nenhuma";
  }
}

Status ReadingFont::loadEmbedded(const uint8_t* data, uint32_t len, const char* name, bool copyToRam) {
  unload();
  const uint32_t t0 = millis();
  bool ram = false;
  if (copyToRam) {
    uint8_t* p = static_cast<uint8_t*>(malloc(len));
    if (p) {
      memcpy(p, data, len);
      ram_ = p;
      ramLen_ = len;
      ram = true;
    } else {
      log_w("fonte: sem bloco de %lu B para a copia na RAM; fica na flash", (unsigned long)len);
    }
  }
  Status st;
  if (ram) {
    st = loadFromRam();
  } else {
    // Direto da flash: o VlwMetrics lê a tabela e a LovyanGFX os glifos do mesmo ponteiro (DROM mapeada).
    RamFile rf(data, len);
    st = loadTable(rf);
    if (st == Status::Ok) {
      ramWrap_.set(data, len);
      st = vlw_.loadFont(&ramWrap_) ? Status::Ok : Status::NoMemory;
    }
  }
  if (st != Status::Ok) {
    unload();
    return st;
  }
  strncpy(path_, name, sizeof path_ - 1);
  path_[sizeof path_ - 1] = '\0';
  loaded_ = true;
  source_ = ram ? Source::Ram : Source::Flash;
  mapped_ = ram ? ram_ : data;
  mappedLen_ = len;
  log_i("fonte: %s em %s (%lu B, %lu ms)", path_, ram ? "RAM" : "flash", (unsigned long)len,
        (unsigned long)(millis() - t0));
  return Status::Ok;
}

Status ReadingFont::load(store::FileSystem& fs, const char* path) {
  unload();
  std::unique_ptr<store::File> f = fs.open(path, store::OpenMode::Read);
  if (!f) return Status::NotFound;

  const uint32_t t0 = millis();
  bool ram = !kPerfLegacy && loadToRam(*f);
  Status st;
  if (ram) {
    f.reset();  // na RAM: o arquivo do SD não fica aberto
    st = loadFromRam();
    if (st == Status::NoMemory) {
      // A cópia (50-68 KB) ocupou o heap que as tabelas precisavam: libera tudo e tenta pelo SD.
      log_w("fonte: sem memoria para as tabelas com a copia na RAM; tentando pelo SD (lento)");
      unload();
      ram = false;
      f = fs.open(path, store::OpenMode::Read);
      st = f ? loadFromSd(std::move(f)) : Status::IoError;
    }
  } else {
    st = loadFromSd(std::move(f));
  }
  if (st != Status::Ok) {
    unload();
    return st;
  }
  strncpy(path_, path, sizeof path_ - 1);
  path_[sizeof path_ - 1] = '\0';
  loaded_ = true;
  source_ = ram ? Source::Ram : Source::Sd;
  if (ram) {
    mapped_ = ram_;
    mappedLen_ = ramLen_;
  }
  log_i("fonte: %s em %s (%lu B, %lu ms)", path_, ram ? "RAM" : "SD", (unsigned long)(ram ? ramLen_ : 0),
        (unsigned long)(millis() - t0));
  return Status::Ok;
}

void ReadingFont::unload() {
  vlw_.unloadFont();
  wrap_.attach(nullptr);
  ramWrap_.set(nullptr, 0);
  file_.reset();
  free(ram_);
  ram_ = nullptr;
  ramLen_ = 0;
  mapped_ = nullptr;
  mappedLen_ = 0;
  free(table_);
  table_ = nullptr;
  loaded_ = false;
  source_ = Source::None;
  path_[0] = '\0';
}

}  // namespace cyd::ui
