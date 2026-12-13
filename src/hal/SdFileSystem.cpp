#include "hal/SdFileSystem.h"

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <SPI.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace cyd::hal {
namespace {

SPIClass g_vspi(VSPI);
bool g_spiStarted = false;
constexpr const char* kMount = "/sd";  // ponto de montagem do VFS (SD.begin abaixo)

// "/sd" + path; false se não couber.
bool vfsPath(const char* path, char* out, size_t cap) {
  const int n = snprintf(out, cap, "%s%s", kMount, path);
  return n > 0 && size_t(n) < cap;
}

// Leitura pelo fs::File do core (caminho validado no hardware; FatFs devolve 0 bytes com o cartão fora).
class SdReadFile : public store::File {
 public:
  explicit SdReadFile(fs::File f) : f_(f), size_(f.size()) {}
  ~SdReadFile() override { f_.close(); }

  int32_t read(uint8_t* dst, size_t n) override {
    if (n == 0) return 0;
    const size_t got = f_.read(dst, n);
    if (got == 0 && f_.position() < size_) return -1;  // cartão removido / erro de E/S (RF-12)
    return int32_t(got);
  }
  int32_t write(const uint8_t*, size_t) override { return -1; }
  bool seek(uint32_t pos) override { return f_.seek(pos); }
  uint32_t position() const override { return uint32_t(f_.position()); }
  uint32_t size() const override { return size_; }
  bool flush() override { return true; }

 private:
  mutable fs::File f_;  // a API do core não é const-correta
  uint32_t size_;
};

// Escrita por descritor POSIX sobre o VFS FAT, não pelo fs::File/FILE* do core: o fwrite é bufferizado e
// devolve "sucesso" mesmo com o cartão cheio, e flush()/close() do core engolem o erro do fflush/fsync/
// fclose. Aqui cada retorno é conferido (ADR-0012): write curto = erro (f_write grava menos bytes com o
// cartão cheio); flush = fsync (f_sync) com o resultado real. A troca segura ainda relê o .tmp.
class SdWriteFile : public store::File {
 public:
  explicit SdWriteFile(int fd) : fd_(fd) {}
  ~SdWriteFile() override {
    if (::close(fd_) != 0) log_e("SD: close falhou (errno=%d)", errno);  // destrutor: só registra
  }

  int32_t read(uint8_t*, size_t) override { return -1; }
  int32_t write(const uint8_t* src, size_t n) override {
    if (n == 0) return 0;
    if (failed_) return -1;
    const ssize_t w = ::write(fd_, src, n);
    if (w < 0 || size_t(w) != n) {
      failed_ = true;
      return -1;
    }
    pos_ += uint32_t(w);
    if (pos_ > size_) size_ = pos_;
    return int32_t(w);
  }
  bool seek(uint32_t pos) override {
    if (::lseek(fd_, off_t(pos), SEEK_SET) != off_t(pos)) return false;
    pos_ = pos;
    return true;
  }
  uint32_t position() const override { return pos_; }
  uint32_t size() const override { return size_; }
  bool flush() override {
    if (failed_ || ::fsync(fd_) != 0) {
      failed_ = true;
      return false;
    }
    return true;
  }

 private:
  int fd_;
  uint32_t size_ = 0;
  uint32_t pos_ = 0;
  bool failed_ = false;  // algum write falhou: o arquivo não está íntegro
};

}  // namespace

bool SdFileSystem::begin(uint8_t maxFiles) {
  if (mounted_) end();
  if (!g_spiStarted) {
    g_vspi.begin(board::kSdSck, board::kSdMiso, board::kSdMosi, board::kSdCs);
    g_spiStarted = true;
  }
  // 6 arquivos abertos ao mesmo tempo (fase 2c): a tarefa do EPUB (livro + .tmp do capítulo) enquanto a leitura
  // tem o capítulo aberto e grava o progresso (troca segura), com folga para o "put" do console, e o WAV de
  // ligar que a tarefa do som lê do cartão durante a abertura.
  // O FatFs aloca de uma vez, na montagem, FATFS + 6 FIL, cada um com cache de setor de 4 KB (~28 KB medidos
  // com 5; CONFIG_FATFS_SECTOR_4096 + PER_FILE_CACHE no SDK do Arduino). Sem cuidado esse bloco sai do maior bloco
  // livre (110 -> 82 KB medidos no boot). Se houver outro bloco que comporte a montagem com folga, o maior
  // fica segurado durante o SD.begin e a montagem vai para o outro; se não houver, monta como sempre.
  constexpr size_t kOtherMin = 48 * 1024;
  const size_t before = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  void* hold = before > kOtherMin ? heap_caps_malloc(before, MALLOC_CAP_8BIT) : nullptr;
  if (hold && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < kOtherMin) {
    free(hold);
    hold = nullptr;
  }
  const bool held = hold != nullptr;
  mounted_ = SD.begin(board::kSdCs, g_vspi, CYD_SD_FREQ_HZ, kMount, maxFiles, false);
  free(hold);
  log_i("SD: montagem (%u arquivos) %s; maior bloco %u -> %u B", unsigned(maxFiles),
        held ? "fora do maior bloco" : "sem segurar o maior bloco", unsigned(before), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
  if (mounted_ && SD.cardType() == CARD_NONE) {
    SD.end();
    mounted_ = false;
  }
  return mounted_;
}

void SdFileSystem::end() {
  SD.end();
  mounted_ = false;
}

const char* SdFileSystem::cardTypeName() const {
  if (!mounted_) return "-";
  switch (SD.cardType()) {
    case CARD_MMC: return "MMC";
    case CARD_SD: return "SDSC";
    case CARD_SDHC: return "SDHC/SDXC";
    default: return "?";
  }
}

uint64_t SdFileSystem::cardBytes() const { return mounted_ ? SD.cardSize() : 0; }
uint64_t SdFileSystem::totalBytes() const { return mounted_ ? SD.totalBytes() : 0; }
uint64_t SdFileSystem::usedBytes() const { return mounted_ ? SD.usedBytes() : 0; }

std::unique_ptr<store::File> SdFileSystem::open(const char* path, store::OpenMode mode) {
  if (!mounted_ || !path || path[0] != '/') return nullptr;
  if (mode == store::OpenMode::Read) {
    // Sem SD.exists antes: no core 3.3.12 o open de arquivo ausente só falha, sem log (o exists custava outro open).
    fs::File f = SD.open(path, FILE_READ);
    if (!f) return nullptr;
    if (f.isDirectory()) {
      f.close();
      return nullptr;
    }
    return std::unique_ptr<store::File>(new SdReadFile(f));
  }
  char full[200];
  if (!vfsPath(path, full, sizeof full)) return nullptr;
  const int fd = ::open(full, O_WRONLY | O_CREAT | O_TRUNC, 0644);  // cria ou trunca
  if (fd < 0) return nullptr;
  return std::unique_ptr<store::File>(new SdWriteFile(fd));
}

Status SdFileSystem::list(const char* dir, bool (*onEntry)(const store::DirEntry&, void* ctx), void* ctx) {
  if (!mounted_) return Status::IoError;
  fs::File d = SD.open(dir, FILE_READ);
  if (!d) return Status::NotFound;  // ausente (o SD.exists de antes dava o mesmo, com outro open)
  if (!d.isDirectory()) {
    d.close();
    return Status::NotFound;
  }
  for (;;) {
    if (!listSizes_) {
      bool isDir = false;
      const String full = d.getNextFileName(&isDir);  // só o readdir (o FAT sempre dá arquivo ou pasta)
      if (full.isEmpty()) break;
      const store::DirEntry de{full.c_str() + full.lastIndexOf('/') + 1, isDir, 0};
      if (!onEntry(de, ctx)) break;
      continue;
    }
    fs::File e = d.openNextFile();
    if (!e) break;
    const char* full = e.name();
    const char* slash = full ? strrchr(full, '/') : nullptr;
    store::DirEntry de{slash ? slash + 1 : (full ? full : ""), e.isDirectory(), uint32_t(e.size())};
    const bool more = onEntry(de, ctx);
    e.close();
    if (!more) break;
  }
  d.close();
  return Status::Ok;
}

bool SdFileSystem::exists(const char* path) { return mounted_ && path && SD.exists(path); }

bool SdFileSystem::mkdirs(const char* path) {
  if (!mounted_ || !path || path[0] != '/') return false;
  char buf[192];
  size_t len = strlen(path);
  if (len >= sizeof buf) return false;
  memcpy(buf, path, len + 1);
  while (len > 1 && buf[len - 1] == '/') buf[--len] = '\0';  // comprimento rastreado: "//" vira "/"
  if (len <= 1) return true;                                  // a raiz sempre existe
  for (char* p = buf + 1;; ++p) {
    const bool end = (*p == '\0');
    if (*p == '/' || end) {
      const char saved = *p;
      *p = '\0';
      if (!SD.exists(buf) && !SD.mkdir(buf)) return false;
      *p = saved;
      if (end) break;
    }
  }
  return true;
}

bool SdFileSystem::rename(const char* from, const char* to) {
  if (!mounted_ || !from || !to) return false;
  if (!SD.exists(from) || SD.exists(to)) return false;  // semântica do f_rename (ADR-0012)
  return SD.rename(from, to);
}

bool SdFileSystem::remove(const char* path) {
  if (!mounted_ || !path) return false;
  fs::File f = SD.open(path, FILE_READ);
  if (!f) return false;  // ausente
  const bool isDir = f.isDirectory();
  f.close();
  return isDir ? SD.rmdir(path) : SD.remove(path);
}

}  // namespace cyd::hal
