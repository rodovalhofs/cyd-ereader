#include "net/RecvServer.h"

#include <Arduino.h>
#include <errno.h>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <stdio.h>
#include <string.h>

#include <new>

#include "hal/SdFileSystem.h"
#include "recv/FatName.h"
#include "recv/Routes.h"
#include "recv/generated/RecvPage.h"

namespace cyd::net {
namespace {

using recv::jsonEscape;

constexpr uint32_t kSendTimeoutMs = 5000;
constexpr uint8_t kMaxInfoTop = 24;      // coleções de 1º nível listadas em /api/info
constexpr uint8_t kMaxInfoTotal = 48;    // coleções no total (1º e 2º nível)
constexpr size_t kNameCap = 128;
constexpr size_t kInfoCap = RecvServer::kBuf - 4;  // o "]}" final sempre cabe

bool hidden(const char* name) { return name[0] == '.'; }

// Acrescenta a out[len..cap) com NUL; false se não couber (out fica como estava).
bool append(char* out, size_t cap, size_t& len, const char* s) {
  const size_t n = strlen(s);
  if (len + n + 1 > cap) return false;
  memcpy(out + len, s, n + 1);
  len += n;
  return true;
}

bool appendJsonString(char* out, size_t cap, size_t& len, const char* s) {
  char esc[kNameCap * 2 + 8];
  if (!jsonEscape(s, esc, sizeof esc) && *s) return false;
  if (len + strlen(esc) + 3 > cap) return false;
  out[len++] = '"';
  memcpy(out + len, esc, strlen(esc));
  len += strlen(esc);
  out[len++] = '"';
  out[len] = '\0';
  return true;
}

}  // namespace

bool RecvServer::begin(const char* ip, const char* version, const char* key) {
  end();
  strlcpy(ip_, ip ? ip : "", sizeof ip_);
  strlcpy(key_, key ? key : "", sizeof key_);
  version_ = version ? version : "";
  in_ = static_cast<uint8_t*>(malloc(kBuf));
  stage_ = static_cast<uint8_t*>(malloc(kBuf));
  out_ = static_cast<char*>(malloc(kBuf));
  parser_ = new (std::nothrow) recv::RequestParser();
  if (!in_ || !stage_ || !out_ || !parser_) {
    log_e("recv: sem memoria");
    end();
    return false;
  }
  up_ = new (std::nothrow) recv::Upload(sd_, stage_, kBuf);
  if (!up_) {
    end();
    return false;
  }
  listen_ = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listen_ < 0) {
    end();
    return false;
  }
  int one = 1;
  lwip_setsockopt(listen_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kPort);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  if (lwip_bind(listen_, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || lwip_listen(listen_, 3) != 0) {
    log_e("recv: bind/listen falhou errno=%d", errno);
    end();
    return false;
  }
  lwip_fcntl(listen_, F_SETFL, lwip_fcntl(listen_, F_GETFL, 0) | O_NONBLOCK);
  log_i("recv: servidor em http://%s/ (pagina %u B gzip)", ip_, unsigned(recv::kRecvPageGzSize));
  return true;
}

void RecvServer::end() {
  if (up_ && up_->active()) up_->abort();
  closeConn();
  if (listen_ >= 0) lwip_close(listen_);
  listen_ = -1;
  delete up_;
  up_ = nullptr;
  delete parser_;
  parser_ = nullptr;
  free(in_);
  free(stage_);
  free(out_);
  in_ = stage_ = nullptr;
  out_ = nullptr;
}

void RecvServer::acceptOne() {
  sockaddr_in peer{};
  socklen_t len = sizeof peer;
  const int fd = lwip_accept(listen_, reinterpret_cast<sockaddr*>(&peer), &len);
  if (fd < 0) return;
  lwip_fcntl(fd, F_SETFL, lwip_fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  int one = 1;
  lwip_setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  conn_ = fd;
  st_ = St::Head;
  parser_->reset();
  headOnly_ = false;
  lastIo_ = acceptMs_ = millis();
  gotBytes_ = false;
}

void RecvServer::closeConn() {
  if (conn_ >= 0) {
    lwip_shutdown(conn_, SHUT_RDWR);
    lwip_close(conn_);
  }
  conn_ = -1;
  st_ = St::Idle;
}

// Resposta de erro sem RST: fecha só a escrita e descarta o que o cliente ainda mandar (drain).
void RecvServer::refuse(uint16_t status, const char* code) {
  sendError(status, code);
  if (conn_ < 0) return;
  lwip_shutdown(conn_, SHUT_WR);
  st_ = St::Drain;
  acceptMs_ = millis();
  drained_ = 0;
}

bool RecvServer::drain() {
  if (millis() - acceptMs_ > kDrainMs || drained_ >= kDrainBytes) {
    closeConn();
    return false;
  }
  const int n = lwip_recv(conn_, in_, kBuf, MSG_DONTWAIT);
  if (n > 0) {
    drained_ += uint32_t(n);
    return true;
  }
  if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) closeConn();  // o cliente fechou: pronto
  return false;
}

bool RecvServer::poll(uint32_t budgetMs) {
  if (listen_ < 0) return false;
  const uint32_t t0 = millis();
  bool traffic = false;
  do {
    if (conn_ < 0) {
      acceptOne();
      if (conn_ < 0) break;
    }
    const bool progressed = st_ == St::Head   ? readHead()
                            : st_ == St::Body ? readBody()
                            : st_ == St::Drain ? drain()
                                               : false;
    if (progressed) {
      traffic = true;
      lastIo_ = millis();
      continue;
    }
    if (conn_ >= 0 && st_ == St::Head) {  // pré-conexão ociosa ou cabeçalho a conta-gotas: libera a vez
      const uint32_t age = millis() - acceptMs_;
      if ((!gotBytes_ && age > kFirstByteMs) || age > kHeadMs) closeConn();
    }
    if (conn_ >= 0 && millis() - lastIo_ > kIdleMs) {
      if (st_ == St::Body) {
        failUpload(recv::UploadError::Incomplete, false);
      } else {
        closeConn();
      }
    }
    break;
  } while (millis() - t0 < budgetMs);
  return traffic;
}

bool RecvServer::readHead() {
  const int n = lwip_recv(conn_, in_, kBuf, MSG_DONTWAIT);
  if (n == 0) {
    closeConn();
    return false;
  }
  if (n < 0) {
    if (errno != EAGAIN && errno != EWOULDBLOCK) closeConn();
    return false;
  }
  gotBytes_ = true;
  size_t used = 0;
  const Status st = parser_->feed(in_, size_t(n), used);
  if (st == Status::End) {
    dispatch(in_ + used, size_t(n) - used);
  } else if (st != Status::Ok) {
    refuse(parser_->errorStatus() ? parser_->errorStatus() : 400, "pedido");
  }
  return true;
}

void RecvServer::dispatch(const uint8_t* rest, size_t restLen) {
  const recv::RequestHead& h = parser_->head();
  headOnly_ = h.method == recv::Method::Head;
  if (!recv::hostAllowed(h.host, ip_)) {
    refuse(403, "host");  // DNS rebinding: só o IP ou cyd-ereader.local
    return;
  }
  const char* query = nullptr;
  recv::splitTarget(h.target, &query);
  switch (recv::route(h.method, h.target, key_)) {
    case recv::Route::Page:
      if (sendHead(200, "text/html; charset=utf-8", recv::kRecvPageGzSize, true) && !headOnly_) {
        sendAll(recv::kRecvPageGz, recv::kRecvPageGzSize);
      }
      break;
    case recv::Route::Info: serveInfo(); break;
    case recv::Route::List: serveList(query); break;
    case recv::Route::Upload:
      startUpload(query, rest, restLen);
      return;  // a conexão segue no corpo (ou já foi fechada)
    case recv::Route::Favicon: sendHead(204, nullptr, 0); break;
    case recv::Route::MethodNotAllowed: refuse(405, "metodo"); return;
    case recv::Route::NotFound: refuse(404, "nao_encontrado"); return;
    case recv::Route::Forbidden: refuse(403, "codigo"); return;  // sem o código da tela (k)
  }
  closeConn();
}

void RecvServer::startUpload(const char* query, const uint8_t* rest, size_t restLen) {
  const recv::RequestHead& h = parser_->head();
  char col[recv::kMaxUploadPath + 1] = {0};
  char name[recv::kMaxSegment + 1] = {0};
  if (!recv::queryParam(query, "name", name, sizeof name)) name[0] = '\0';
  strlcpy(curName_, name, sizeof curName_);
  if (!recv::optionalParam(query, "col", col, sizeof col)) {  // ausente = /books; inválida não cai lá
    failUpload(recv::UploadError::BadCollection, true);
    return;
  }
  if (!h.hasContentLength || h.chunked) {
    failUpload(recv::UploadError::NoLength, true);
    return;
  }
  recv::UploadLimits lim;
  lim.freeBytes = freeBytes();
  const recv::UploadError e = up_->begin(col, name, h.contentLength, lim);
  if (e != recv::UploadError::None) {
    failUpload(e, true);
    return;
  }
  strlcpy(curName_, up_->name(), sizeof curName_);
  upStartMs_ = millis();
  changed_ = true;
  log_i("recv: recebendo \"%s\" (%lu B)", up_->path(), (unsigned long)h.contentLength);
  if (h.expectContinue) {
    static const char kContinue[] = "HTTP/1.1 100 Continue\r\n\r\n";
    sendAll(kContinue, sizeof kContinue - 1);
  }
  st_ = St::Body;
  if (restLen) {
    const size_t take = restLen < h.contentLength ? restLen : h.contentLength;
    const recv::UploadError we = up_->write(rest, take);
    if (we != recv::UploadError::None) {
      failUpload(we, true);
      return;
    }
  }
  if (up_->received() >= up_->length()) finishUpload();
}

bool RecvServer::readBody() {
  const uint32_t left = up_->length() - up_->received();
  const int n = lwip_recv(conn_, in_, left < kBuf ? left : kBuf, MSG_DONTWAIT);
  if (n == 0) {
    failUpload(recv::UploadError::Incomplete, false);
    return false;
  }
  if (n < 0) {
    if (errno != EAGAIN && errno != EWOULDBLOCK) failUpload(recv::UploadError::Incomplete, false);
    return false;
  }
  const recv::UploadError we = up_->write(in_, size_t(n));
  if (we != recv::UploadError::None) {
    failUpload(we, true);
    return true;
  }
  if (up_->received() >= up_->length()) finishUpload();
  changed_ = true;
  return true;
}

void RecvServer::finishUpload() {
  const recv::UploadError e = up_->finish();
  if (e != recv::UploadError::None) {
    failUpload(e, true);
    return;
  }
  const uint32_t ms = millis() - upStartMs_;
  lastKBps_ = ms ? uint32_t(uint64_t(up_->length()) * 1000u / 1024u / ms) : 0;
  log_i("recv: gravado \"%s\" %lu B em %lu ms (%lu KB/s)", up_->path(), (unsigned long)up_->length(),
        (unsigned long)ms, (unsigned long)lastKBps_);
  size_t len = 0;
  out_[0] = '\0';
  append(out_, kBuf, len, "{\"ok\":true,\"name\":");
  appendJsonString(out_, kBuf, len, up_->name());
  append(out_, kBuf, len, ",\"path\":");
  appendJsonString(out_, kBuf, len, up_->path());
  append(out_, kBuf, len, "}");
  sendJson(201, out_, len);
  addRecent(up_->name(), up_->length(), true, recv::UploadError::None);
  ++okCount_;
  curName_[0] = '\0';
  closeConn();
}

void RecvServer::failUpload(recv::UploadError e, bool respond) {
  const uint32_t got = up_->received();
  up_->abort();
  log_w("recv: envio falhou \"%s\" erro=%s apos %lu B", curName_, recv::errorCode(e), (unsigned long)got);
  addRecent(curName_[0] ? curName_ : "?", got, false, e);
  ++failCount_;
  curName_[0] = '\0';
  if (respond) {
    refuse(recv::httpStatus(e), recv::errorCode(e));  // o corpo pode estar chegando
  } else {
    closeConn();
  }
}

void RecvServer::addRecent(const char* name, uint32_t bytes, bool ok, recv::UploadError err) {
  Recent& r = recent_[recentHead_];
  strlcpy(r.name, name, sizeof r.name);
  r.bytes = bytes;
  r.ok = ok;
  r.error = err;
  recentHead_ = uint8_t((recentHead_ + 1) % kRecent);
  if (recentN_ < kRecent) ++recentN_;
  changed_ = true;
}

bool RecvServer::sendAll(const void* data, size_t n) {
  if (conn_ < 0) return false;
  const uint8_t* p = static_cast<const uint8_t*>(data);
  const uint32_t t0 = millis();
  while (n) {
    const int w = lwip_send(conn_, p, n, MSG_DONTWAIT);
    if (w > 0) {
      p += w;
      n -= size_t(w);
      continue;
    }
    if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK) return false;
    if (millis() - t0 > kSendTimeoutMs) return false;
    delay(1);
  }
  return true;
}

bool RecvServer::sendHead(uint16_t status, const char* type, size_t len, bool gzip, const char* extra) {
  char h[320];
  int n = snprintf(h, sizeof h,
                   "HTTP/1.1 %u %s\r\nContent-Length: %u\r\nConnection: close\r\nCache-Control: no-store\r\n"
                   "X-Content-Type-Options: nosniff\r\n",
                   unsigned(status), recv::reasonPhrase(status), unsigned(len));
  if (type && n > 0 && size_t(n) < sizeof h) n += snprintf(h + n, sizeof h - size_t(n), "Content-Type: %s\r\n", type);
  if (gzip && n > 0 && size_t(n) < sizeof h) {
    n += snprintf(h + n, sizeof h - size_t(n),
                  "Content-Encoding: gzip\r\nContent-Security-Policy: default-src 'self'; style-src 'unsafe-inline'; "
                  "script-src 'unsafe-inline'\r\n");
  }
  if (extra && n > 0 && size_t(n) < sizeof h) n += snprintf(h + n, sizeof h - size_t(n), "%s", extra);
  if (n <= 0 || size_t(n) + 2 >= sizeof h) return false;
  h[n++] = '\r';
  h[n++] = '\n';
  return sendAll(h, size_t(n));
}

void RecvServer::sendJson(uint16_t status, const char* json, size_t len) {
  if (sendHead(status, "application/json; charset=utf-8", len) && !headOnly_) sendAll(json, len);
}

void RecvServer::sendError(uint16_t status, const char* code) {
  char j[64];
  const int n = snprintf(j, sizeof j, "{\"ok\":false,\"error\":\"%s\"}", code);
  sendJson(status, j, size_t(n));
}

uint64_t RecvServer::freeBytes() {
  const uint64_t total = sd_.totalBytes(), used = sd_.usedBytes();
  return total > used ? total - used : 1;  // 1 = "quase nada" (0 desligaria a conferência)
}

void RecvServer::serveInfo() {
  // Nomes do 1º nível guardados no bloco do cartão (livre: não há envio nesta conexão).
  struct Ctx {
    char* names;
    uint8_t n;
  } top{reinterpret_cast<char*>(stage_), 0};
  sd_.list(recv::kBooksRoot,
           [](const store::DirEntry& e, void* p) {
             auto* c = static_cast<Ctx*>(p);
             if (!e.isDir || hidden(e.name) || strlen(e.name) >= kNameCap) return true;
             if (c->n >= kMaxInfoTop) return false;
             strlcpy(c->names + size_t(c->n) * kNameCap, e.name, kNameCap);
             ++c->n;
             return true;
           },
           &top);
  size_t len = 0;
  snprintf(out_, kBuf, "{\"app\":\"cyd-ereader\",\"version\":\"%s\",\"free\":%llu,\"max\":%lu,\"collections\":[",
           version_, (unsigned long long)freeBytes(), (unsigned long)recv::UploadLimits{}.maxBytes);
  len = strlen(out_);
  uint8_t total = 0;
  bool first = true;
  for (uint8_t i = 0; i < top.n && total < kMaxInfoTotal; ++i) {
    const char* name = top.names + size_t(i) * kNameCap;
    const size_t keep = len;  // vírgula e nome juntos: sem um, nenhum (senão o JSON terminaria em ",]")
    if ((!first && !append(out_, kInfoCap, len, ",")) || !appendJsonString(out_, kInfoCap, len, name)) {
      len = keep;
      out_[keep] = '\0';
      break;
    }
    first = false;
    ++total;
    // 2º nível: "Coleção/Sub".
    char dir[recv::kMaxUploadPath + 1];
    if (snprintf(dir, sizeof dir, "%s/%s", recv::kBooksRoot, name) >= int(sizeof dir)) continue;
    struct Sub {
      char* out;
      size_t* len;
      const char* parent;
      uint8_t* total;
    } sub{out_, &len, name, &total};
    sd_.list(dir,
             [](const store::DirEntry& e, void* p) {
               auto* s = static_cast<Sub*>(p);
               if (!e.isDir || hidden(e.name)) return true;
               if (*s->total >= kMaxInfoTotal) return false;
               char full[kNameCap * 2];
               if (snprintf(full, sizeof full, "%s/%s", s->parent, e.name) >= int(sizeof full)) return true;
               const size_t keep = *s->len;
               if (!append(s->out, kInfoCap, *s->len, ",") || !appendJsonString(s->out, kInfoCap, *s->len, full)) {
                 *s->len = keep;
                 s->out[keep] = '\0';
                 return false;
               }
               ++*s->total;
               return true;
             },
             &sub);
  }
  if (!append(out_, kBuf, len, "]}")) {
    sendError(500, "lista");
    return;
  }
  sendJson(200, out_, len);
}

void RecvServer::serveList(const char* query) {
  char raw[recv::kMaxUploadPath + 1] = {0};
  char col[recv::kMaxUploadPath + 1];
  if (!recv::optionalParam(query, "col", raw, sizeof raw) ||
      recv::parseCollection(raw, strlen(raw), col, sizeof col) != Status::Ok) {
    sendError(400, "colecao_invalida");
    return;
  }
  char dir[recv::kMaxUploadPath + 8];
  snprintf(dir, sizeof dir, "%s%s%s", recv::kBooksRoot, col[0] ? "/" : "", col);
  size_t len = 0;
  out_[0] = '\0';
  append(out_, kBuf, len, "{\"col\":");
  appendJsonString(out_, kBuf, len, col);
  append(out_, kBuf, len, ",\"books\":[");
  // Livros primeiro; as subcoleções numa 2ª passada (o JSON é escrito em ordem).
  struct Ctx {
    char* out;
    size_t* len;
    bool first;
    bool more;
    bool dirs;
  } c{out_, &len, true, false, false};
  auto visit = [](const store::DirEntry& e, void* p) {
    auto* c = static_cast<Ctx*>(p);
    if (hidden(e.name)) return true;
    const size_t keep = *c->len;
    char num[24];
    bool ok;
    if (c->dirs) {
      if (!e.isDir) return true;
      ok = (c->first || append(c->out, kBuf - 16, *c->len, ",")) && appendJsonString(c->out, kBuf - 16, *c->len, e.name);
    } else {
      if (e.isDir || !recv::isBookFile(e.name, strlen(e.name))) return true;
      snprintf(num, sizeof num, ",\"s\":%lu}", (unsigned long)e.size);
      ok = (c->first || append(c->out, kBuf - 32, *c->len, ",")) && append(c->out, kBuf - 32, *c->len, "{\"n\":") &&
           appendJsonString(c->out, kBuf - 32, *c->len, e.name) && append(c->out, kBuf - 32, *c->len, num);
    }
    if (!ok) {
      *c->len = keep;
      c->out[keep] = '\0';
      c->more = true;
      return false;
    }
    c->first = false;
    return true;
  };
  sd_.list(dir, visit, &c);
  append(out_, kBuf, len, "],\"dirs\":[");
  c.first = true;
  c.dirs = true;
  sd_.list(dir, visit, &c);
  append(out_, kBuf, len, c.more ? "],\"more\":true}" : "]}");
  sendJson(200, out_, len);
}

}  // namespace cyd::net
