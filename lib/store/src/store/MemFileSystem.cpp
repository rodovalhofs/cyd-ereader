#include "store/MemFileSystem.h"

#include <algorithm>
#include <cstring>

namespace cyd::store {

class MemFile : public File {
 public:
  MemFile(MemFileSystem* fs, std::shared_ptr<MemFileSystem::Blob> blob, bool writable)
      : fs_(fs), blob_(std::move(blob)), writable_(writable) {}

  int32_t read(uint8_t* dst, size_t n) override {
    if (fs_->shouldFail(MemFileSystem::Op::Read) || writable_) return -1;
    const size_t avail = pos_ < blob_->size() ? blob_->size() - pos_ : 0;
    const size_t k = std::min(n, avail);
    if (k) std::memcpy(dst, blob_->data() + pos_, k);
    pos_ += k;
    return static_cast<int32_t>(k);
  }
  int32_t write(const uint8_t* src, size_t n) override {
    if (fs_->shouldFail(MemFileSystem::Op::Write) || !writable_) return -1;
    const size_t reported = n;
    if (fs_->shouldFail(MemFileSystem::Op::ShortWrite)) n /= 2;  // mente: devolve n, grava metade
    const bool corrupt = fs_->shouldFail(MemFileSystem::Op::CorruptWrite);
    if (pos_ + n > blob_->size()) blob_->resize(pos_ + n);
    if (n) std::memcpy(blob_->data() + pos_, src, n);
    if (corrupt && n) (*blob_)[pos_] ^= 0xFF;  // mente: devolve n, grava o 1º byte trocado
    pos_ += n;
    return static_cast<int32_t>(reported);
  }
  bool seek(uint32_t pos) override {
    if (fs_->shouldFail(MemFileSystem::Op::Seek) || pos > blob_->size()) return false;
    pos_ = pos;
    return true;
  }
  uint32_t position() const override { return static_cast<uint32_t>(pos_); }
  uint32_t size() const override { return static_cast<uint32_t>(blob_->size()); }
  bool flush() override { return !fs_->shouldFail(MemFileSystem::Op::Flush); }

 private:
  MemFileSystem* fs_;
  std::shared_ptr<MemFileSystem::Blob> blob_;
  bool writable_;
  size_t pos_ = 0;
};

bool MemFileSystem::shouldFail(Op op) {
  if (!failure_.armed || failure_.op != op) return false;
  if (failure_.skip > 0) {
    --failure_.skip;
    return false;
  }
  failure_.armed = false;
  return true;
}

void MemFileSystem::failNextOp(Op op, uint32_t skip) { failure_ = Failure{op, skip, true}; }
void MemFileSystem::clearFailures() { failure_.armed = false; }

static std::string stripSlash(const char* p) {
  std::string s = p;
  while (!s.empty() && s.back() == '/') s.pop_back();
  return s;
}

// Diretório existe se é raiz, foi criado por mkdirs ou é prefixo de algum arquivo/diretório.
static bool isDirIn(const std::map<std::string, std::shared_ptr<MemFileSystem::Blob>>& files,
                    const std::set<std::string>& dirs, const std::string& d) {
  if (d.empty()) return true;
  if (dirs.count(d)) return true;
  const std::string prefix = d + "/";
  auto it = files.lower_bound(prefix);
  if (it != files.end() && it->first.compare(0, prefix.size(), prefix) == 0) return true;
  auto jt = dirs.lower_bound(prefix);
  return jt != dirs.end() && jt->compare(0, prefix.size(), prefix) == 0;
}

std::unique_ptr<File> MemFileSystem::open(const char* path, OpenMode mode) {
  if (shouldFail(Op::Open)) return nullptr;
  const std::string p = path;
  if (mode == OpenMode::Read) {
    auto it = files_.find(p);
    if (it == files_.end()) return nullptr;
    return std::make_unique<MemFile>(this, it->second, false);
  }
  if (dirs_.count(p)) return nullptr;
  auto& slot = files_[p];
  if (!slot) slot = std::make_shared<Blob>();
  slot->clear();
  return std::make_unique<MemFile>(this, slot, true);
}

Status MemFileSystem::list(const char* dir, bool (*onEntry)(const DirEntry&, void* ctx), void* ctx) {
  if (shouldFail(Op::List)) return Status::IoError;
  const std::string d = stripSlash(dir);
  if (!isDirIn(files_, dirs_, d)) return Status::NotFound;
  const std::string prefix = d + "/";
  struct Child { bool isDir; uint32_t size; };
  std::map<std::string, Child> kids;
  auto add = [&](const std::string& full, bool isFile, uint32_t size) {
    if (full.compare(0, prefix.size(), prefix) != 0) return;
    const std::string rest = full.substr(prefix.size());
    if (rest.empty()) return;
    const size_t slash = rest.find('/');
    if (slash == std::string::npos) {
      if (isFile) kids[rest] = Child{false, size};
      else kids.emplace(rest, Child{true, 0});
    } else {
      kids.emplace(rest.substr(0, slash), Child{true, 0});
    }
  };
  for (const auto& kv : files_) add(kv.first, true, static_cast<uint32_t>(kv.second->size()));
  for (const auto& dd : dirs_) add(dd, false, 0);
  for (const auto& kv : kids) {
    DirEntry e{kv.first.c_str(), kv.second.isDir, kv.second.size};
    if (!onEntry(e, ctx)) break;
  }
  return Status::Ok;
}

bool MemFileSystem::exists(const char* path) {
  const std::string p = stripSlash(path);
  return files_.count(p) != 0 || isDirIn(files_, dirs_, p);
}

bool MemFileSystem::mkdirs(const char* path) {
  if (shouldFail(Op::Mkdirs)) return false;
  const std::string p = stripSlash(path);
  if (files_.count(p)) return false;
  for (size_t i = 1; i <= p.size(); ++i) {
    if (i == p.size() || p[i] == '/') dirs_.insert(p.substr(0, i));
  }
  return true;
}

bool MemFileSystem::rename(const char* from, const char* to) {
  if (shouldFail(Op::Rename)) return false;
  auto it = files_.find(from);
  if (it == files_.end() || files_.count(to) || dirs_.count(to)) return false;
  files_[to] = it->second;
  files_.erase(std::string(from));
  return true;
}

bool MemFileSystem::remove(const char* path) {
  if (shouldFail(Op::Remove)) return false;
  const std::string p = path;
  if (files_.erase(p)) return true;
  const std::string d = stripSlash(path);
  if (dirs_.count(d)) {  // diretório só sai se vazio: nenhum filho
    const std::string prefix = d + "/";
    for (const auto& kv : files_)
      if (kv.first.compare(0, prefix.size(), prefix) == 0) return false;
    for (const auto& dd : dirs_)
      if (dd.compare(0, prefix.size(), prefix) == 0) return false;
    dirs_.erase(d);
    return true;
  }
  return false;
}

void MemFileSystem::put(const std::string& path, const std::string& content) {
  files_[path] = std::make_shared<Blob>(content.begin(), content.end());
}

bool MemFileSystem::get(const std::string& path, std::string& out) const {
  auto it = files_.find(path);
  if (it == files_.end()) return false;
  out.assign(it->second->begin(), it->second->end());
  return true;
}

}  // namespace cyd::store
