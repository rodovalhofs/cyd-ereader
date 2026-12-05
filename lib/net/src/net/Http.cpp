#include "net/Http.h"

#include <cstdio>
#include <cstring>

namespace cyd::net {
namespace {

constexpr uint16_t kMaxChunkExt = 1024;

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isOws(char c) { return c == ' ' || c == '\t'; }

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Remove espaços/tabs das pontas, no lugar. Devolve o novo início.
char* trim(char* s) {
  while (isOws(*s)) ++s;
  size_t n = std::strlen(s);
  while (n > 0 && isOws(s[n - 1])) s[--n] = '\0';
  return s;
}

void copyBounded(char* dst, size_t cap, const char* src, size_t n) {
  if (n >= cap) n = cap - 1;
  std::memcpy(dst, src, n);
  dst[n] = '\0';
}

}  // namespace

HttpClass classifyStatus(uint16_t s) {
  if (s < 100 || s > 599) return HttpClass::Invalid;
  if (s < 200) return HttpClass::Informational;
  if (s < 300) return HttpClass::Ok;
  if (s < 400) return HttpClass::Redirect;
  if (s == 401 || s == 403 || s == 407) return HttpClass::AuthRequired;
  if (s == 404 || s == 410) return HttpClass::NotFound;
  if (s < 500) return HttpClass::ClientError;
  return HttpClass::ServerError;
}

bool isRedirectStatus(uint16_t s) { return s == 301 || s == 302 || s == 303 || s == 307 || s == 308; }

void HttpResponseParser::reset() {
  head_ = HttpHead{};
  st_ = St::StatusLine;
  body_ = Body::None;
  hdr_ = Hdr::Other;
  result_ = Status::Ok;
  error_ = NetError::None;
  headDone_ = false;
  lineEmpty_ = true;
  chunkDigits_ = false;
  headerBytes_ = 0;
  remaining_ = 0;
  bodyBytes_ = 0;
  nameLen_ = 0;
  valLen_ = 0;
}

Status HttpResponseParser::fail(Status st, NetError e) {
  result_ = st;
  error_ = e;
  st_ = St::Failed;
  return st;
}

// Interpreta o cabeçalho acumulado (nome em name_, valor em val_ ou head_.location).
void HttpResponseParser::endOfHeaderLine() {
  switch (hdr_) {
    case Hdr::Location: {
      if (head_.locationTooLong) {
        head_.location[0] = '\0';
        break;
      }
      head_.location[valLen_] = '\0';
      char* t = trim(head_.location);
      if (t != head_.location) std::memmove(head_.location, t, std::strlen(t) + 1);
      break;
    }
    case Hdr::ContentLength: {
      val_[valLen_] = '\0';
      const char* t = trim(val_);
      uint64_t v = 0;
      bool ok = *t != '\0' && valLen_ < sizeof val_ - 1;
      for (const char* d = t; ok && *d; ++d) {
        if (!isDigit(*d)) ok = false;
        else v = v * 10 + static_cast<uint64_t>(*d - '0');
        if (v > 0xFFFFFFFFull) ok = false;
      }
      if (!ok || (head_.hasContentLength && head_.contentLength != v)) {
        fail(Status::Corrupt, NetError::Protocol);
        return;
      }
      head_.hasContentLength = true;
      head_.contentLength = static_cast<uint32_t>(v);
      break;
    }
    case Hdr::TransferEncoding: {
      val_[valLen_] = '\0';
      if (valLen_ >= sizeof val_ - 1) {
        head_.unsupportedEncoding = true;
        break;
      }
      // Tokens separados por vírgula; só "chunked" (no fim) e "identity" são aceitos.
      char* p = val_;
      bool lastChunked = false;
      while (*p) {
        char* comma = std::strchr(p, ',');
        if (comma) *comma = '\0';
        char* tok = trim(p);
        for (char* c = tok; *c; ++c) *c = lower(*c);
        lastChunked = std::strcmp(tok, "chunked") == 0;
        if (!lastChunked && *tok && std::strcmp(tok, "identity") != 0) head_.unsupportedEncoding = true;
        if (!comma) break;
        p = comma + 1;
      }
      head_.chunked = lastChunked;
      break;
    }
    case Hdr::ContentType: {
      val_[valLen_] = '\0';
      for (char* c = val_; *c; ++c) *c = lower(*c);
      char* semi = std::strchr(val_, ';');
      if (semi) *semi = '\0';
      const char* type = trim(val_);
      copyBounded(head_.contentType, sizeof head_.contentType, type, std::strlen(type));
      head_.charset[0] = '\0';
      while (semi) {
        char* param = semi + 1;
        semi = std::strchr(param, ';');
        if (semi) *semi = '\0';
        param = trim(param);
        if (std::strncmp(param, "charset=", 8) == 0) {
          char* v = param + 8;
          size_t n = std::strlen(v);
          if (n >= 2 && v[0] == '"' && v[n - 1] == '"') {
            ++v;
            n -= 2;
          }
          copyBounded(head_.charset, sizeof head_.charset, v, n);
        }
      }
      break;
    }
    case Hdr::ContentEncoding: {
      val_[valLen_] = '\0';
      char* t = trim(val_);
      for (char* c = t; *c; ++c) *c = lower(*c);
      if (*t && std::strcmp(t, "identity") != 0) head_.unsupportedEncoding = true;
      break;
    }
    case Hdr::Other:
      break;
  }
}

Status HttpResponseParser::endOfHeaders(HttpBodySink& sink) {
  if (head_.status < 200) {
    if (head_.status == 101) return fail(Status::Corrupt, NetError::Protocol);
    head_ = HttpHead{};  // 1xx: a resposta de verdade vem a seguir
    st_ = St::StatusLine;
    valLen_ = 0;
    return Status::Ok;
  }
  headDone_ = true;
  if (head_.status == 204 || head_.status == 304) body_ = Body::None;
  else if (head_.chunked) body_ = Body::Chunked;
  else if (head_.hasContentLength) body_ = head_.contentLength ? Body::Length : Body::None;
  else body_ = Body::UntilClose;
  remaining_ = body_ == Body::Length ? head_.contentLength : 0;

  const Status s = sink.onHead(head_);
  if (s == Status::End) {
    st_ = St::Done;
    return result_ = Status::End;
  }
  if (s != Status::Ok) return fail(s, NetError::None);
  if (body_ != Body::None && head_.unsupportedEncoding) return fail(Status::Unsupported, NetError::UnsupportedEncoding);
  if (body_ == Body::None) {
    st_ = St::Done;
    return result_ = Status::End;
  }
  if (body_ == Body::Chunked) {
    st_ = St::ChunkSize;
    remaining_ = 0;
    chunkDigits_ = false;
  } else {
    st_ = St::Body;
  }
  return Status::Ok;
}

Status HttpResponseParser::feed(const uint8_t* data, size_t n, HttpBodySink& sink) {
  if (result_ != Status::Ok) return result_;
  size_t i = 0;
  while (i < n) {
    if (st_ == St::Body || st_ == St::ChunkData) {
      size_t take = n - i;
      if (body_ != Body::UntilClose && take > remaining_) take = remaining_;
      if (take > 0) {
        bodyBytes_ += static_cast<uint32_t>(take);
        const Status s = sink.onBody(data + i, take);
        if (s != Status::Ok) return fail(s, NetError::None);
        i += take;
      }
      if (body_ == Body::UntilClose) continue;
      remaining_ -= static_cast<uint32_t>(take);
      if (remaining_ == 0) {
        if (st_ == St::ChunkData) {
          st_ = St::ChunkDataCr;
        } else {
          st_ = St::Done;
          return result_ = Status::End;
        }
      }
      continue;
    }

    const char c = static_cast<char>(data[i++]);
    const bool inHeaders = st_ == St::StatusLine || st_ == St::StatusRest || st_ == St::HeaderName ||
                           st_ == St::HeaderValue || st_ == St::HeaderSkip || st_ == St::Trailer;
    if (inHeaders && ++headerBytes_ > kMaxHeaderBytes) return fail(Status::Corrupt, NetError::HeadersTooLarge);

    switch (st_) {
      case St::StatusLine:
      case St::StatusRest: {
        static const char kPrefix[] = "HTTP/1.";
        if (c == '\n') {
          // val_ = "HTTP/1.x NNN[ motivo]"
          val_[valLen_ < sizeof val_ ? valLen_ : sizeof val_ - 1] = '\0';
          if (valLen_ < 12 || !isDigit(val_[7]) || val_[8] != ' ' || !isDigit(val_[9]) || !isDigit(val_[10]) ||
              !isDigit(val_[11]) || (valLen_ > 12 && val_[12] != ' '))
            return fail(Status::Corrupt, NetError::Protocol);
          head_.status = static_cast<uint16_t>((val_[9] - '0') * 100 + (val_[10] - '0') * 10 + (val_[11] - '0'));
          if (head_.status < 100) return fail(Status::Corrupt, NetError::Protocol);
          st_ = St::HeaderName;
          nameLen_ = 0;
          lineEmpty_ = true;
          break;
        }
        if (c == '\r') break;
        if (valLen_ < 7 && c != kPrefix[valLen_]) return fail(Status::Corrupt, NetError::Protocol);
        if (valLen_ < sizeof val_ - 1) val_[valLen_++] = c;
        break;
      }
      case St::HeaderName: {
        if (c == '\r') break;
        if (c == '\n') {
          if (lineEmpty_) {
            const Status s = endOfHeaders(sink);
            if (s != Status::Ok) return s;
            break;
          }
          nameLen_ = 0;  // linha sem ":" — ignorada
          lineEmpty_ = true;
          break;
        }
        if (lineEmpty_ && isOws(c)) {  // continuação obsoleta (obs-fold): ignorada
          lineEmpty_ = false;
          st_ = St::HeaderSkip;
          break;
        }
        lineEmpty_ = false;
        if (c == ':') {
          name_[nameLen_ < sizeof name_ ? nameLen_ : sizeof name_ - 1] = '\0';
          hdr_ = Hdr::Other;
          if (nameLen_ < sizeof name_) {
            if (!std::strcmp(name_, "content-length")) hdr_ = Hdr::ContentLength;
            else if (!std::strcmp(name_, "transfer-encoding")) hdr_ = Hdr::TransferEncoding;
            else if (!std::strcmp(name_, "location")) hdr_ = Hdr::Location;
            else if (!std::strcmp(name_, "content-type")) hdr_ = Hdr::ContentType;
            else if (!std::strcmp(name_, "content-encoding")) hdr_ = Hdr::ContentEncoding;
          }
          valLen_ = 0;
          if (hdr_ == Hdr::Location) head_.locationTooLong = false;
          st_ = hdr_ == Hdr::Other ? St::HeaderSkip : St::HeaderValue;
          break;
        }
        if (nameLen_ < sizeof name_ - 1) name_[nameLen_] = lower(c);
        if (nameLen_ < sizeof name_) ++nameLen_;
        break;
      }
      case St::HeaderValue: {
        if (c == '\r') break;
        if (c == '\n') {
          endOfHeaderLine();
          if (result_ != Status::Ok) return result_;
          st_ = St::HeaderName;
          nameLen_ = 0;
          lineEmpty_ = true;
          break;
        }
        if (valLen_ == 0 && isOws(c)) break;
        if (hdr_ == Hdr::Location) {
          if (valLen_ < sizeof head_.location - 1) head_.location[valLen_++] = c;
          else head_.locationTooLong = true;
        } else if (valLen_ < sizeof val_ - 1) {
          val_[valLen_++] = c;
        }
        break;
      }
      case St::HeaderSkip:
        if (c == '\n') {
          st_ = St::HeaderName;
          nameLen_ = 0;
          lineEmpty_ = true;
        }
        break;
      case St::ChunkSize: {
        if (c == '\r') break;
        const int h = hexValue(c);
        if (h >= 0) {
          if (remaining_ > 0x07FFFFFFu) return fail(Status::Corrupt, NetError::Protocol);
          remaining_ = remaining_ * 16 + static_cast<uint32_t>(h);
          chunkDigits_ = true;
          break;
        }
        if (!chunkDigits_) return fail(Status::Corrupt, NetError::Protocol);
        if (c == ';' || isOws(c)) {
          st_ = St::ChunkExt;
          valLen_ = 0;
          break;
        }
        if (c != '\n') return fail(Status::Corrupt, NetError::Protocol);
        [[fallthrough]];
      }
      case St::ChunkExt: {
        if (c != '\n') {
          if (++valLen_ > kMaxChunkExt) return fail(Status::Corrupt, NetError::Protocol);
          break;
        }
        if (remaining_ == 0) {
          st_ = St::Trailer;
          lineEmpty_ = true;
        } else {
          st_ = St::ChunkData;
        }
        break;
      }
      case St::ChunkDataCr:
        if (c == '\r') st_ = St::ChunkDataLf;
        else if (c == '\n') st_ = St::ChunkSize;
        else return fail(Status::Corrupt, NetError::Protocol);
        chunkDigits_ = false;
        remaining_ = 0;
        break;
      case St::ChunkDataLf:
        if (c != '\n') return fail(Status::Corrupt, NetError::Protocol);
        st_ = St::ChunkSize;
        break;
      case St::Trailer:
        if (c == '\r') break;
        if (c == '\n') {
          if (lineEmpty_) {
            st_ = St::Done;
            return result_ = Status::End;
          }
          lineEmpty_ = true;
        } else {
          lineEmpty_ = false;
        }
        break;
      case St::Body:
      case St::ChunkData:
      case St::Done:
      case St::Failed:
        break;
    }
  }
  return Status::Ok;
}

Status HttpResponseParser::finish(HttpBodySink& sink) {
  (void)sink;
  if (result_ != Status::Ok) return result_;
  if (st_ == St::Body && body_ == Body::UntilClose) {
    st_ = St::Done;
    return result_ = Status::End;
  }
  return fail(Status::Truncated, NetError::Incomplete);
}

NetError Redirects::next(const char* currentUrl, const HttpHead& head, char* out, size_t cap) {
  if (!isRedirectStatus(head.status)) return NetError::HttpStatus;
  if (head.locationTooLong || head.location[0] == '\0') return NetError::MissingLocation;
  if (hops_ >= max_) return NetError::TooManyRedirects;
  // `out` pode ser o próprio buffer de currentUrl: resolve num temporário.
  char tmp[kMaxUrl];
  const Status s = resolveUrl(currentUrl, head.location, tmp, sizeof tmp);
  if (s == Status::Unsupported) return NetError::UnsupportedScheme;
  if (s != Status::Ok) return NetError::BadUrl;
  Url cur, nxt;
  if (parseUrl(currentUrl, cur) != Status::Ok || parseUrl(tmp, nxt) != Status::Ok) return NetError::BadUrl;
  if (cur.scheme == Scheme::Https && nxt.scheme == Scheme::Http) return NetError::InsecureRedirect;
  const size_t n = std::strlen(tmp);
  if (n >= cap) return NetError::BadUrl;
  std::memmove(out, tmp, n + 1);
  ++hops_;
  return NetError::None;
}

Status formatUserAgent(const char* version, char* out, size_t cap) {
  if (cap == 0) return Status::Truncated;
  const int n = std::snprintf(out, cap, "cyd-ereader/%s (+%s)", version ? version : "0", kProjectUrl);
  if (n < 0 || static_cast<size_t>(n) >= cap) {
    out[0] = '\0';
    return Status::Truncated;
  }
  return Status::Ok;
}

Status buildGetRequest(const Url& url, const char* version, const char* accept, char* out, size_t cap, size_t& len) {
  len = 0;
  if (cap == 0) return Status::Truncated;
  char userAgent[96];
  if (formatUserAgent(version, userAgent, sizeof userAgent) != Status::Ok) {
    out[0] = '\0';
    return Status::Truncated;
  }
  char port[8] = {0};
  const bool defaultPort = (url.scheme == Scheme::Https && url.port == 443) || (url.scheme == Scheme::Http && url.port == 80);
  if (!defaultPort) std::snprintf(port, sizeof port, ":%u", static_cast<unsigned>(url.port));
  const int n = std::snprintf(out, cap,
                              "GET %.*s%.*s HTTP/1.1\r\nHost: %.*s%s\r\nUser-Agent: %s\r\nAccept: %s\r\n"
                              "Accept-Encoding: identity\r\nConnection: close\r\n\r\n",
                              static_cast<int>(url.pathLen), url.path, static_cast<int>(url.queryLen), url.query,
                              static_cast<int>(url.hostLen), url.host, port, userAgent, accept);
  if (n < 0 || static_cast<size_t>(n) >= cap) {
    out[0] = '\0';
    return Status::Truncated;
  }
  len = static_cast<size_t>(n);
  return Status::Ok;
}

}  // namespace cyd::net
