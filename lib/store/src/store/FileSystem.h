#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include "core/Status.h"

namespace cyd::store {
enum class OpenMode : uint8_t { Read, WriteTruncate };

class File {
 public:
  virtual ~File() = default;
  virtual int32_t read(uint8_t* dst, size_t n) = 0;  // < 0 = erro de E/S; 0 = fim
  virtual int32_t write(const uint8_t* src, size_t n) = 0;
  virtual bool seek(uint32_t pos) = 0;
  virtual uint32_t position() const = 0;
  virtual uint32_t size() const = 0;
  virtual bool flush() = 0;
};

struct DirEntry {
  const char* name;  // válido só durante o callback
  bool isDir;
  uint32_t size;
};

class FileSystem {
 public:
  virtual ~FileSystem() = default;
  virtual std::unique_ptr<File> open(const char* path, OpenMode mode) = 0;  // nullptr se falhar
  // onEntry devolve false para parar a listagem.
  virtual Status list(const char* dir, bool (*onEntry)(const DirEntry&, void* ctx), void* ctx) = 0;
  virtual bool exists(const char* path) = 0;
  virtual bool mkdirs(const char* path) = 0;
  virtual bool rename(const char* from, const char* to) = 0;  // falha se `to` existir (como no FatFs)
  virtual bool remove(const char* path) = 0;
};
}  // namespace cyd::store
