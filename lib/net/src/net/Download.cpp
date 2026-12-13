#include "net/Download.h"

#include <cstring>

namespace cyd::net {
namespace {
constexpr char kPartSuffix[] = ".part";
const uint8_t kZipMagic[4] = {'P', 'K', 3, 4};

bool isHtml(const char* type) { return std::strcmp(type, "text/html") == 0 || std::strcmp(type, "application/xhtml+xml") == 0; }
}  // namespace

DownloadSink::DownloadSink(store::FileSystem& fs, const char* finalPath, const DownloadOptions& opts)
    : fs_(fs), opts_(opts) {
  const size_t n = finalPath ? std::strlen(finalPath) : 0;
  if (n > 0 && n + sizeof kPartSuffix <= kMaxPath) {
    std::memcpy(final_, finalPath, n + 1);
    std::memcpy(part_, finalPath, n);
    std::memcpy(part_ + n, kPartSuffix, sizeof kPartSuffix);
    pathOk_ = true;
  }
  if (opts_.progressStep == 0) opts_.progressStep = 1;
}

DownloadSink::~DownloadSink() {
  if (!committed_) abort();
}

void DownloadSink::abort() {
  file_.reset();
  if (opened_) {
    fs_.remove(part_);
    opened_ = false;
  }
}

Status DownloadSink::failWith(Status st, NetError e) {
  error_ = e;
  abort();
  return st;
}

// Cabe no cartão deixando a reserva (freeBytes 0 = desconhecido: não confere).
bool DownloadSink::fits(uint32_t bytes) const {
  return opts_.freeBytes == 0 || uint64_t(bytes) + opts_.reserveBytes <= opts_.freeBytes;
}

// Registro final do ZIP (EOCD: "PK\5\6", 22 B + comentário) terminando exatamente no último byte.
bool DownloadSink::zipEnds() const {
  const size_t n = written_ < kTail ? written_ : kTail;
  for (size_t i = n >= 22 ? n - 22 + 1 : 0; i-- > 0;) {
    if (tail_[i] != 'P' || tail_[i + 1] != 'K' || tail_[i + 2] != 5 || tail_[i + 3] != 6) continue;
    const size_t comment = size_t(tail_[i + 20]) | (size_t(tail_[i + 21]) << 8);
    if (i + 22 + comment == n) return true;
  }
  return false;
}

Status DownloadSink::onHead(const HttpHead& head) {
  if (isRedirectStatus(head.status)) return Status::End;
  if (head.status != 200) return failWith(Status::Unsupported, NetError::HttpStatus);
  if (isHtml(head.contentType)) return failWith(Status::Unsupported, NetError::UnexpectedContent);
  hasLength_ = head.hasContentLength && !head.chunked;
  untilClose_ = !head.hasContentLength && !head.chunked;
  total_ = hasLength_ ? head.contentLength : 0;
  if (hasLength_ && total_ > opts_.maxBytes) return failWith(Status::NoMemory, NetError::TooLarge);
  if (hasLength_ && !fits(total_)) return failWith(Status::NoMemory, NetError::NoSpace);
  if (!pathOk_) return failWith(Status::IoError, NetError::WriteFailed);
  if (fs_.exists(final_)) return failWith(Status::IoError, NetError::Exists);

  // Pasta do destino (coleção) e .part esquecido por uma queda anterior.
  char dir[kMaxPath];
  std::memcpy(dir, final_, sizeof dir);
  char* slash = std::strrchr(dir, '/');
  if (slash && slash != dir) {
    *slash = '\0';
    if (!fs_.exists(dir) && !fs_.mkdirs(dir)) return failWith(Status::IoError, NetError::WriteFailed);
  }
  if (fs_.exists(part_)) fs_.remove(part_);
  file_ = fs_.open(part_, store::OpenMode::WriteTruncate);
  if (!file_) return failWith(Status::IoError, NetError::WriteFailed);
  opened_ = true;
  written_ = 0;
  nextProgress_ = opts_.progressStep;
  return Status::Ok;
}

Status DownloadSink::onBody(const uint8_t* data, size_t n) {
  if (!file_) return failWith(Status::IoError, NetError::WriteFailed);
  if (n > opts_.maxBytes - written_) return failWith(Status::NoMemory, NetError::TooLarge);
  if (!fits(written_ + uint32_t(n))) return failWith(Status::NoMemory, NetError::NoSpace);  // sem tamanho anunciado
  // Os 4 primeiros bytes podem chegar em pedaços.
  for (size_t i = 0; written_ + i < 4 && i < n; ++i) magic_[written_ + i] = data[i];
  if (opts_.requireZip) {
    const size_t have = written_ + n < 4 ? written_ + n : 4;
    if (std::memcmp(magic_, kZipMagic, have) != 0) return failWith(Status::Unsupported, NetError::UnexpectedContent);
  }
  const int32_t w = file_->write(data, n);
  if (w < 0 || static_cast<size_t>(w) != n) return failWith(Status::IoError, NetError::WriteFailed);
  const size_t have = written_ < kTail ? written_ : kTail;
  if (n >= kTail) {
    std::memcpy(tail_, data + n - kTail, kTail);
  } else {
    const size_t keep = have + n > kTail ? kTail - n : have;
    std::memmove(tail_, tail_ + have - keep, keep);
    std::memcpy(tail_ + keep, data, n);
  }
  written_ += static_cast<uint32_t>(n);
  const bool done = hasLength_ && written_ == total_;
  if (opts_.onProgress && (written_ >= nextProgress_ || done)) {
    while (nextProgress_ <= written_ && nextProgress_ <= 0xFFFFFFFFu - opts_.progressStep) nextProgress_ += opts_.progressStep;
    if (!opts_.onProgress(written_, total_, opts_.ctx)) return failWith(Status::Empty, NetError::Cancelled);
  }
  return Status::Ok;
}

Status DownloadSink::commit() {
  if (committed_) return Status::Ok;
  if (!opened_ || !file_) return Status::Empty;
  if ((hasLength_ && written_ != total_)) return failWith(Status::Truncated, NetError::Incomplete);
  if (opts_.requireZip && (written_ < 4 || std::memcmp(magic_, kZipMagic, 4) != 0))
    return failWith(Status::Unsupported, NetError::UnexpectedContent);
  if (opts_.requireZip && untilClose_ && !zipEnds()) return failWith(Status::Truncated, NetError::Incomplete);
  // Cartão cheio/defeituoso por trás de um buffer pode "aceitar" o write e gravar menos: confere o tamanho.
  if (!file_->flush() || file_->size() != written_) return failWith(Status::IoError, NetError::WriteFailed);
  file_.reset();  // fecha antes de renomear (FatFs)
  if (!fs_.rename(part_, final_)) return failWith(Status::IoError, NetError::WriteFailed);
  opened_ = false;
  committed_ = true;
  if (opts_.onProgress && !hasLength_) opts_.onProgress(written_, written_, opts_.ctx);
  return Status::Ok;
}

}  // namespace cyd::net
