#include "recv/HttpRequest.h"

#include <cstring>

namespace cyd::recv {
namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }

bool eqi(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b)
    if (lower(*a) != lower(*b)) return false;
  return *a == *b;
}

// Token do RFC 9110 (nome de cabeçalho e método).
bool isTchar(char c) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
  return std::strchr("!#$%&'*+-.^_`|~", c) != nullptr && c != '\0';
}

// Corta espaços/tabs nas pontas (in place).
void trim(char* s) {
  size_t n = std::strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = '\0';
  size_t b = 0;
  while (s[b] == ' ' || s[b] == '\t') ++b;
  if (b) std::memmove(s, s + b, n - b + 1);
}

}  // namespace

void RequestParser::reset() {
  head_ = RequestHead();
  st_ = St::Method;
  hdr_ = Hdr::Other;
  error_ = 0;
  total_ = 0;
  len_ = 0;
  sawCr_ = false;
  clSeen_ = false;
  tok_[0] = name_[0] = val_[0] = '\0';
}

Status RequestParser::fail(uint16_t status) {
  st_ = St::Failed;
  error_ = status;
  return Status::Corrupt;
}

// Fim de uma linha de cabeçalho com nome/valor completos. false = erro (fail já chamado).
bool RequestParser::endHeaderLine() {
  val_[len_] = '\0';
  trim(val_);
  switch (hdr_) {
    case Hdr::Host:
      if (head_.host[0]) return fail(400), false;  // Host repetido (RFC 9112 §3.2)
      for (size_t i = 0; val_[i] && i + 1 < sizeof head_.host; ++i) head_.host[i] = lower(val_[i]);
      head_.host[sizeof head_.host - 1] = '\0';
      break;
    case Hdr::ContentLength: {
      if (!val_[0]) return fail(400), false;
      uint64_t v = 0;
      for (const char* p = val_; *p; ++p) {
        if (*p < '0' || *p > '9') return fail(400), false;
        v = v * 10 + uint64_t(*p - '0');
        if (v > 0xFFFFFFFFull) return fail(413), false;
      }
      if (clSeen_ && head_.contentLength != uint32_t(v)) return fail(400), false;
      clSeen_ = true;
      head_.hasContentLength = true;
      head_.contentLength = uint32_t(v);
      break;
    }
    case Hdr::TransferEncoding:
      head_.chunked = true;  // qualquer Transfer-Encoding: o envio exige Content-Length
      break;
    case Hdr::Expect:
      if (eqi(val_, "100-continue")) head_.expectContinue = true;
      else return fail(417), false;
      break;
    case Hdr::Other:
      break;
  }
  return true;
}

Status RequestParser::feed(const uint8_t* data, size_t n, size_t& consumed) {
  consumed = 0;
  if (st_ == St::Done) return Status::End;
  if (st_ == St::Failed) return Status::Corrupt;
  for (size_t i = 0; i < n; ++i) {
    const char c = char(data[i]);
    if (++total_ > kMaxRequestHead) return fail(431);
    // Fim de linha: CRLF (ou LF sozinho, tolerado como no RFC 9112 §2.2).
    if (c == '\r') {
      if (sawCr_) return fail(400);
      sawCr_ = true;
      continue;
    }
    const bool eol = c == '\n';
    if (sawCr_ && !eol) return fail(400);  // CR solto
    sawCr_ = false;
    switch (st_) {
      case St::Method:
        if (c == ' ') {
          tok_[len_] = '\0';
          if (len_ == 0) return fail(400);
          if (!std::strcmp(tok_, "GET")) head_.method = Method::Get;
          else if (!std::strcmp(tok_, "HEAD")) head_.method = Method::Head;
          else if (!std::strcmp(tok_, "PUT")) head_.method = Method::Put;
          else if (!std::strcmp(tok_, "POST")) head_.method = Method::Post;
          else if (!std::strcmp(tok_, "OPTIONS")) head_.method = Method::Options;
          else head_.method = Method::Other;
          len_ = 0;
          st_ = St::Target;
        } else if (eol && len_ == 0 && total_ <= 2) {
          // linha vazia antes do pedido (RFC 9112 §2.2): ignora
        } else if (!isTchar(c) || size_t(len_) + 1 >= sizeof tok_) {
          return fail(c == ' ' || isTchar(c) ? 501 : 400);
        } else {
          tok_[len_++] = c;
        }
        break;
      case St::Target:
        if (c == ' ') {
          if (len_ == 0) return fail(400);
          head_.target[len_] = '\0';
          len_ = 0;
          st_ = St::Version;
        } else if (eol || uint8_t(c) <= 0x20 || uint8_t(c) >= 0x7F) {
          return fail(400);
        } else if (size_t(len_) + 1 >= sizeof head_.target) {
          return fail(414);
        } else {
          head_.target[len_++] = c;
        }
        break;
      case St::Version:
        if (eol) {
          tok_[len_] = '\0';
          if (std::strncmp(tok_, "HTTP/", 5) != 0) return fail(400);
          if (tok_[5] != '1' || tok_[6] != '.' || tok_[7] < '0' || tok_[7] > '9' || tok_[8]) return fail(505);
          head_.minor = uint8_t(tok_[7] - '0');
          if (head_.target[0] != '/' && !(head_.method == Method::Options && !std::strcmp(head_.target, "*")))
            return fail(400);  // só a forma de origem ("/caminho")
          len_ = 0;
          st_ = St::Name;
        } else if (size_t(len_) + 1 >= sizeof tok_) {
          return fail(400);
        } else {
          tok_[len_++] = c;
        }
        break;
      case St::Name:
        if (eol) {
          if (len_ != 0) return fail(400);
          if (head_.minor >= 1 && !head_.host[0]) return fail(400);  // HTTP/1.1 exige Host
          st_ = St::Done;
          consumed = i + 1;
          return Status::End;
        }
        if (c == ':') {
          if (len_ == 0) return fail(400);
          name_[len_] = '\0';
          if (eqi(name_, "host")) hdr_ = Hdr::Host;
          else if (eqi(name_, "content-length")) hdr_ = Hdr::ContentLength;
          else if (eqi(name_, "transfer-encoding")) hdr_ = Hdr::TransferEncoding;
          else if (eqi(name_, "expect")) hdr_ = Hdr::Expect;
          else hdr_ = Hdr::Other;
          len_ = 0;
          st_ = hdr_ == Hdr::Other ? St::Skip : St::Value;
          break;
        }
        if (!isTchar(c)) return fail(400);  // inclui espaço antes do ":" e dobra de linha (obs-fold)
        if (size_t(len_) + 1 < sizeof name_) name_[len_++] = c;
        else name_[sizeof name_ - 1] = '\0', len_ = uint16_t(sizeof name_ - 1);  // nome longo: vira "Other"
        break;
      case St::Value:
        if (eol) {
          if (!endHeaderLine()) return Status::Corrupt;
          len_ = 0;
          st_ = St::Name;
        } else if (size_t(len_) + 1 < sizeof val_) {
          if (uint8_t(c) < 0x20 && c != '\t') return fail(400);
          val_[len_++] = c;
        } else {
          return fail(431);  // valor de cabeçalho que nos interessa longo demais
        }
        break;
      case St::Skip:
        if (eol) {
          len_ = 0;
          st_ = St::Name;
        } else if (uint8_t(c) < 0x20 && c != '\t') {
          return fail(400);
        }
        break;
      case St::LineEnd:
      case St::Done:
      case St::Failed:
        break;
    }
  }
  consumed = n;
  return Status::Ok;
}

}  // namespace cyd::recv
