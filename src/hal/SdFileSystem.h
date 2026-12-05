// store::FileSystem sobre a biblioteca SD do core (FatFs), com o cartão sozinho no VSPI (ADR-0003/0012).
#pragma once
#include <stdint.h>

#include "board_cyd2usb.h"
#include "store/FileSystem.h"

namespace cyd::hal {

class SdFileSystem : public store::FileSystem {
 public:
  bool begin();  // monta (ou remonta) o cartão; false se ausente/ilegível (RF-03)
  void end();
  bool mounted() const { return mounted_; }

  // Diagnóstico (§16.7 item 4).
  const char* cardTypeName() const;
  uint64_t cardBytes() const;
  uint64_t totalBytes() const;
  uint64_t usedBytes() const;
  uint32_t freqHz() const { return CYD_SD_FREQ_HZ; }

  std::unique_ptr<store::File> open(const char* path, store::OpenMode mode) override;
  Status list(const char* dir, bool (*onEntry)(const store::DirEntry&, void* ctx), void* ctx) override;
  bool exists(const char* path) override;
  bool mkdirs(const char* path) override;
  bool rename(const char* from, const char* to) override;  // falha se `to` existir (como no FatFs)
  bool remove(const char* path) override;                  // arquivo ou diretório vazio

 private:
  bool mounted_ = false;
};

}  // namespace cyd::hal
