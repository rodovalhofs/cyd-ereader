#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "store/FileSystem.h"

namespace cyd::store {
// FileSystem em memória para testes nativos (usa heap; NÃO usar no firmware).
// Caminhos são strings opacas, comparadas exatamente. Diretórios implícitos pelos prefixos de mkdirs/arquivos.
class MemFileSystem : public FileSystem {
 public:
  // ShortWrite/CorruptWrite: o write "dá certo" (devolve n), mas grava só metade / grava bytes trocados —
  // como um cartão cheio ou defeituoso por trás de um buffer que só falha depois (ou nunca avisa).
  enum class Op : uint8_t { Open, Read, Write, Flush, Seek, List, Mkdirs, Rename, Remove, ShortWrite, CorruptWrite };

  std::unique_ptr<File> open(const char* path, OpenMode mode) override;
  Status list(const char* dir, bool (*onEntry)(const DirEntry&, void* ctx), void* ctx) override;
  bool exists(const char* path) override;
  bool mkdirs(const char* path) override;
  bool rename(const char* from, const char* to) override;
  bool remove(const char* path) override;

  // Injeção de falhas: a (skip+1)-ésima próxima chamada de `op` falha (open->nullptr, write->-1, etc.).
  void failNextOp(Op op, uint32_t skip = 0);
  void clearFailures();
  // Auxiliares de teste.
  void put(const std::string& path, const std::string& content);       // cria/sobrescreve (e diretórios pais)
  bool get(const std::string& path, std::string& out) const;           // false se não existir
  size_t fileCount() const { return files_.size(); }

  using Blob = std::vector<uint8_t>;

 private:
  friend class MemFile;
  bool shouldFail(Op op);

  std::map<std::string, std::shared_ptr<Blob>> files_;
  std::set<std::string> dirs_;
  struct Failure { Op op; uint32_t skip; bool armed; };
  Failure failure_{Op::Open, 0, false};
};
}  // namespace cyd::store
