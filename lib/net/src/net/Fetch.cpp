#include "net/Fetch.h"

#include <cstring>

#include "net/Url.h"

namespace cyd::net {
namespace {

bool cancelled(const FetchOptions& o) { return o.cancel && o.cancel(o.ctx); }

FetchResult& markCancelled(FetchResult& r) {
  r.status = Status::Empty;
  r.cancelled = true;
  r.net = NetError::Cancelled;
  return r;
}

}  // namespace

FetchResult fetch(Transport& t, char* url, size_t cap, HttpResponseParser& parser, HttpBodySink& sink, uint8_t* buf,
                  size_t bufCap, const FetchOptions& opts) {
  FetchResult r;
  Redirects redirs(opts.maxRedirects);
  for (;;) {
    Url u;
    const Status ps = parseUrl(url, u);
    if (ps != Status::Ok) {
      r.status = Status::Unsupported;
      r.net = ps == Status::Unsupported ? NetError::UnsupportedScheme : NetError::BadUrl;
      return r;
    }
    char host[256];
    if (u.hostLen + 1 > sizeof host) {
      r.status = Status::Unsupported;
      r.net = NetError::BadUrl;
      return r;
    }
    std::memcpy(host, u.host, u.hostLen);
    host[u.hostLen] = '\0';
    if (cancelled(opts)) return markCancelled(r);
    const TransportError ce = t.connect(host, u.port, u.scheme == Scheme::Https);
    if (cancelled(opts)) {  // o Cancelar tocado durante a conexão vale assim que ela volta
      t.close();
      return markCancelled(r);
    }
    if (ce != TransportError::None) {
      r.status = Status::IoError;
      r.transport = ce;
      return r;
    }
    size_t len = 0;
    if (buildGetRequest(u, opts.version, opts.accept, reinterpret_cast<char*>(buf), bufCap, len) != Status::Ok) {
      t.close();
      r.status = Status::Unsupported;
      r.net = NetError::BadUrl;
      return r;
    }
    if (!t.write(buf, len)) {
      r.transport = t.lastError() != TransportError::None ? t.lastError() : TransportError::Io;
      t.close();
      r.status = Status::IoError;
      return r;
    }
    parser.reset();
    Status st = Status::Ok;
    for (;;) {
      if (cancelled(opts)) {
        t.close();
        r.httpStatus = parser.head().status;
        r.bodyBytes = parser.bodyBytes();
        return markCancelled(r);
      }
      const int32_t n = t.read(buf, bufCap);
      if (n > 0) {
        st = parser.feed(buf, size_t(n), sink);
        if (st != Status::Ok) break;
        if (opts.maxBody && parser.bodyBytes() >= opts.maxBody) {
          st = Status::End;
          break;
        }
      } else if (n == 0) {
        st = parser.finish(sink);
        break;
      } else {
        r.transport = t.lastError() != TransportError::None ? t.lastError() : TransportError::Io;
        t.close();
        r.status = Status::IoError;
        r.httpStatus = parser.head().status;
        r.bodyBytes = parser.bodyBytes();
        r.net = NetError::Incomplete;
        return r;
      }
    }
    t.close();
    r.httpStatus = parser.head().status;
    r.bodyBytes = parser.bodyBytes();
    r.net = parser.error();
    if (st == Status::End && parser.headComplete() && isRedirectStatus(parser.head().status)) {
      const NetError e = redirs.next(url, parser.head(), url, cap);
      r.redirects = redirs.hops();
      if (e != NetError::None) {
        r.status = Status::Unsupported;
        r.net = e;
        return r;
      }
      continue;
    }
    r.status = st == Status::End ? Status::Ok : st;
    if (st == Status::Truncated && r.net == NetError::None) r.net = NetError::Incomplete;
    return r;
  }
}

}  // namespace cyd::net
