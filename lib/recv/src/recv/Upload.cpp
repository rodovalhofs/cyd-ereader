#include "recv/Upload.h"

#include <cstdio>
#include <cstring>

namespace cyd::recv {

uint16_t httpStatus(UploadError e) {
  switch (e) {
    case UploadError::None: return 201;
    case UploadError::NoLength: return 411;
    case UploadError::Empty:
    case UploadError::BadName:
    case UploadError::BadCollection:
    case UploadError::PathTooLong:
    case UploadError::Incomplete: return 400;
    case UploadError::BadExtension: return 415;
    case UploadError::NameTaken: return 409;
    case UploadError::TooLarge: return 413;
    case UploadError::NoSpace:
    case UploadError::Write: return 507;
    case UploadError::Busy: return 503;
    case UploadError::Mkdir:
    case UploadError::Open:
    case UploadError::Rename: return 500;
  }
  return 500;
}

const char* errorCode(UploadError e) {
  switch (e) {
    case UploadError::None: return "ok";
    case UploadError::NoLength: return "sem_tamanho";
    case UploadError::Empty: return "vazio";
    case UploadError::BadName: return "nome_invalido";
    case UploadError::BadExtension: return "formato";
    case UploadError::BadCollection: return "colecao_invalida";
    case UploadError::PathTooLong: return "caminho_longo";
    case UploadError::NameTaken: return "nome_ocupado";
    case UploadError::TooLarge: return "grande_demais";
    case UploadError::NoSpace: return "sem_espaco";
    case UploadError::Mkdir: return "pasta";
    case UploadError::Open: return "abrir";
    case UploadError::Write: return "escrita";
    case UploadError::Incomplete: return "incompleto";
    case UploadError::Rename: return "renomear";
    case UploadError::Busy: return "ocupado";
  }
  return "erro";
}

namespace {

constexpr uint8_t kMaxStale = 2;  // por volta; o FatFs não apaga com segurança no meio da listagem
constexpr size_t kPathCap = kMaxUploadPath + 8;

struct Stale {
  char found[kMaxStale][kPathCap];
  uint8_t n = 0;
  bool more = false;
};

struct Level {
  store::FileSystem& fs;
  Stale& stale;
  const char* dir;
  uint8_t depth;
};

bool visitStale(const store::DirEntry& e, void* p);

void sweep(store::FileSystem& fs, Stale& s, const char* dir, uint8_t depth) {
  Level l{fs, s, dir, depth};
  fs.list(dir, visitStale, &l);
}

bool visitStale(const store::DirEntry& e, void* p) {
  auto* l = static_cast<Level*>(p);
  if (e.name[0] == '.') return true;  // ".", "..", pastas e arquivos ocultos
  char path[kPathCap];
  const int pn = std::snprintf(path, sizeof path, "%s/%s", l->dir, e.name);
  if (pn < 0 || size_t(pn) >= sizeof path) return true;
  if (e.isDir) {
    if (l->depth < kMaxCollectionDepth) sweep(l->fs, l->stale, path, uint8_t(l->depth + 1));
    return true;
  }
  const size_t n = std::strlen(e.name);
  if (n <= 5 || std::strcmp(e.name + n - 5, ".part") != 0) return true;
  if (l->stale.n < kMaxStale) std::memcpy(l->stale.found[l->stale.n++], path, size_t(pn) + 1);
  else l->stale.more = true;
  return true;
}

}  // namespace

uint16_t removeStaleParts(store::FileSystem& fs) {
  uint16_t removed = 0;
  for (uint8_t round = 0; round < 8; ++round) {  // teto: um .part que não apaga não prende o laço
    Stale s;
    sweep(fs, s, kBooksRoot, 0);
    for (uint8_t i = 0; i < s.n; ++i)
      if (fs.remove(s.found[i])) ++removed;
    if (!s.more) break;
  }
  return removed;
}

Upload::Upload(store::FileSystem& fs, uint8_t* stage, size_t stageCap) : fs_(fs), stage_(stage), stageCap_(stage ? stageCap : 0) {}

Upload::~Upload() {
  if (!committed_) abort();
}

const char* Upload::name() const {
  const char* s = std::strrchr(final_, '/');
  return s ? s + 1 : final_;
}

UploadError Upload::fail(UploadError e) {
  if (error_ == UploadError::None) error_ = e;
  abort();
  return error_;
}

void Upload::abort() {
  if (file_) file_.reset();
  if (part_[0] && !committed_) fs_.remove(part_);
  staged_ = 0;
}

UploadError Upload::begin(const char* collection, const char* fileName, uint32_t length, const UploadLimits& lim) {
  if (file_) return UploadError::Busy;
  abort();
  error_ = UploadError::None;
  committed_ = false;
  received_ = 0;
  length_ = length;
  final_[0] = part_[0] = coll_[0] = '\0';
  if (!fileName || !*fileName) return error_ = UploadError::BadName;
  if (!isBookFile(fileName, std::strlen(fileName))) return error_ = UploadError::BadExtension;
  if (length == 0) return error_ = UploadError::Empty;
  if (length > lim.maxBytes) return error_ = UploadError::TooLarge;
  if (lim.freeBytes && uint64_t(length) + lim.reserveBytes > lim.freeBytes) return error_ = UploadError::NoSpace;
  const char* c = collection ? collection : "";
  const Status cs = parseCollection(c, std::strlen(c), coll_, sizeof coll_);
  if (cs != Status::Ok) return error_ = UploadError::BadCollection;
  const Status ps = buildUploadPath(fs_, coll_, fileName, final_, sizeof final_);
  if (ps == Status::Truncated) return error_ = UploadError::PathTooLong;
  if (ps != Status::Ok) return error_ = UploadError::NameTaken;
  char dir[kMaxUploadPath + 1];
  std::snprintf(dir, sizeof dir, "%s", final_);
  if (char* slash = std::strrchr(dir, '/')) *slash = '\0';
  if (!fs_.mkdirs(dir)) return error_ = UploadError::Mkdir;
  std::snprintf(part_, sizeof part_, "%s.part", final_);
  file_ = fs_.open(part_, store::OpenMode::WriteTruncate);
  if (!file_) {
    part_[0] = '\0';  // nada foi criado
    return error_ = UploadError::Open;
  }
  return UploadError::None;
}

bool Upload::flushStage() {
  if (!staged_) return true;
  const bool ok = file_->write(stage_, staged_) == int32_t(staged_);
  staged_ = 0;
  return ok;
}

UploadError Upload::write(const uint8_t* data, size_t n) {
  if (!file_) return error_ != UploadError::None ? error_ : UploadError::Open;
  if (n == 0) return UploadError::None;
  if (uint64_t(received_) + n > length_) return fail(UploadError::TooLarge);
  received_ += uint32_t(n);
  if (!stageCap_) {
    if (file_->write(data, n) != int32_t(n)) return fail(UploadError::Write);
    return UploadError::None;
  }
  while (n) {
    const size_t k = (stageCap_ - staged_) < n ? (stageCap_ - staged_) : n;
    std::memcpy(stage_ + staged_, data, k);
    staged_ += k;
    data += k;
    n -= k;
    if (staged_ == stageCap_ && !flushStage()) return fail(UploadError::Write);
  }
  return UploadError::None;
}

UploadError Upload::finish() {
  if (!file_) return error_ != UploadError::None ? error_ : UploadError::Open;
  if (received_ != length_) return fail(UploadError::Incomplete);
  if (!flushStage() || !file_->flush()) return fail(UploadError::Write);
  const uint32_t size = file_->size();
  file_.reset();  // fecha antes de renomear
  if (size != length_) return fail(UploadError::Write);
  if (!fs_.rename(part_, final_)) return fail(UploadError::Rename);
  committed_ = true;
  return UploadError::None;
}

}  // namespace cyd::recv
