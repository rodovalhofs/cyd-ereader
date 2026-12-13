#include "store/AtomicWrite.h"

#include <cstring>

namespace cyd::store {
namespace {
constexpr size_t kMaxPath = 160;

bool withSuffix(const char* path, const char* suffix, char* out) {
  const size_t n = std::strlen(path), s = std::strlen(suffix);
  if (n + s + 1 > kMaxPath) return false;
  std::memcpy(out, path, n);
  std::memcpy(out + n, suffix, s + 1);
  return true;
}

// Lê o arquivo inteiro (até cap). Ok / Truncated / NotFound (não abre) / IoError (falha de leitura).
Status readFile(FileSystem& fs, const char* path, uint8_t* buf, size_t cap, size_t& outLen) {
  auto f = fs.open(path, OpenMode::Read);
  if (!f) return Status::NotFound;
  const uint32_t size = f->size();
  size_t got = 0;
  while (got < cap && got < size) {
    const int32_t r = f->read(buf + got, cap - got);
    if (r < 0) return Status::IoError;
    if (r == 0) break;
    got += static_cast<size_t>(r);
  }
  outLen = size;
  if (got != (size < cap ? size : cap)) return Status::IoError;  // Truncated garante buf cheio (o chamador usa)
  return size > cap ? Status::Truncated : Status::Ok;
}

// Relê o arquivo e confere tamanho e conteúdo contra data (arquivos pequenos; pilha de 64 B).
// Pega o cartão cheio / gravação curta que o buffer de escrita não acusou (write devolveu "sucesso").
bool matches(FileSystem& fs, const char* path, const uint8_t* data, size_t len) {
  auto f = fs.open(path, OpenMode::Read);
  if (!f || f->size() != len) return false;
  uint8_t chunk[64];
  size_t done = 0;
  while (done < len) {
    const size_t want = len - done < sizeof chunk ? len - done : sizeof chunk;
    const int32_t r = f->read(chunk, want);
    if (r <= 0) return false;
    if (std::memcmp(chunk, data + done, static_cast<size_t>(r)) != 0) return false;
    done += static_cast<size_t>(r);
  }
  return true;
}
}  // namespace

Status writeAtomically(FileSystem& fs, const char* path, const uint8_t* data, size_t len) {
  char tmp[kMaxPath], bak[kMaxPath];
  if (!withSuffix(path, ".tmp", tmp) || !withSuffix(path, ".bak", bak)) return Status::Unsupported;

  // 1) grava X.tmp e faz flush (o fechamento é o fim do bloco)
  {
    auto f = fs.open(tmp, OpenMode::WriteTruncate);
    if (!f) return Status::IoError;
    size_t done = 0;
    while (done < len) {
      const int32_t w = f->write(data + done, len - done);
      if (w <= 0) {
        f.reset();
        fs.remove(tmp);
        return Status::IoError;
      }
      done += static_cast<size_t>(w);
    }
    if (!f->flush()) {
      f.reset();
      fs.remove(tmp);
      return Status::IoError;
    }
  }
  // 1b) confere X.tmp relendo: só um X.tmp íntegro pode tomar o lugar de X (e apagar o X.bak)
  if (!matches(fs, tmp, data, len)) {
    fs.remove(tmp);
    return Status::IoError;
  }
  // 2) se X existe, renomeia para X.bak (um .bak velho de corte anterior sai antes)
  const bool hadOld = fs.exists(path);
  if (hadOld) {
    if (fs.exists(bak)) fs.remove(bak);
    if (!fs.rename(path, bak)) {
      fs.remove(tmp);
      return Status::IoError;
    }
  }
  // 3) X.tmp vira X; se falhar, devolve o antigo
  if (!fs.rename(tmp, path)) {
    if (hadOld) fs.rename(bak, path);
    fs.remove(tmp);
    return Status::IoError;
  }
  // 4) apaga X.bak (se sobrar, o próximo ciclo limpa; a leitura prefere X)
  if (fs.exists(bak)) fs.remove(bak);
  return Status::Ok;
}

Status readWithRecovery(FileSystem& fs, const char* path, uint8_t* buf, size_t cap, size_t& outLen) {
  outLen = 0;
  Status st = readFile(fs, path, buf, cap, outLen);
  if (st == Status::Ok || st == Status::Truncated) return st;
  char bak[kMaxPath];
  if (!withSuffix(path, ".bak", bak)) return Status::Unsupported;
  const Status sb = readFile(fs, bak, buf, cap, outLen);
  if (sb == Status::NotFound) return st == Status::IoError ? Status::IoError : Status::NotFound;
  return sb;
}

Status readBackup(FileSystem& fs, const char* path, uint8_t* buf, size_t cap, size_t& outLen) {
  outLen = 0;
  char bak[kMaxPath];
  if (!withSuffix(path, ".bak", bak)) return Status::Unsupported;
  return readFile(fs, bak, buf, cap, outLen);
}

}  // namespace cyd::store
