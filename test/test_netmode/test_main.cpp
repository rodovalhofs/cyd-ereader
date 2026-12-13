// Testes de lib/netmode e de net::fetch (fase 3): redes salvas (até 3, blob da NVS), máquina de estados do
// modo rede, pilha de URLs dos catálogos, classificação dos erros (RF-27) e o laço de requisição/download com
// um transporte falso (redirecionamento, corte da conexão, cancelar no meio, cartão cheio, TLS/DNS).
#include <unity.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "net/Download.h"
#include "net/Fetch.h"
#include "netmode/Credentials.h"
#include "netmode/Errors.h"
#include "netmode/Session.h"
#include "netmode/UrlStack.h"
#include "opds/FeedParser.h"
#include "store/MemFileSystem.h"

using namespace cyd;
using namespace cyd::netmode;
using net::NetError;
using net::TransportError;

namespace {

// ---- transporte falso ------------------------------------------------------------------------------
// Uma resposta por conexão, entregue em pedaços de `chunk` bytes; pode cortar (erro) depois de `cutAfter`.
struct FakeTransport : net::Transport {
  struct Reply {
    std::string bytes;
    TransportError connectError = TransportError::None;
    size_t cutAfter = SIZE_MAX;  // bytes entregues antes do erro de leitura
    TransportError cutError = TransportError::Timeout;
  };
  std::vector<Reply> replies;
  std::vector<std::string> hosts, requests;
  std::vector<bool> tlsFlags;
  size_t chunk = 7;
  size_t next = 0, pos = 0;
  Reply* cur = nullptr;
  TransportError err = TransportError::None;
  bool open = false;

  TransportError connect(const char* host, uint16_t, bool tls) override {
    hosts.push_back(host);
    tlsFlags.push_back(tls);
    if (next >= replies.size()) return TransportError::Connect;
    cur = &replies[next++];
    pos = 0;
    if (cur->connectError != TransportError::None) return cur->connectError;
    open = true;
    return TransportError::None;
  }
  bool write(const uint8_t* d, size_t n) override {
    requests.emplace_back(reinterpret_cast<const char*>(d), n);
    return true;
  }
  int32_t read(uint8_t* buf, size_t cap) override {
    if (pos >= cur->cutAfter) {
      err = cur->cutError;
      return -1;
    }
    size_t n = std::min({chunk, cap, cur->bytes.size() - pos, cur->cutAfter - pos});
    if (n == 0) return 0;
    std::memcpy(buf, cur->bytes.data() + pos, n);
    pos += n;
    return int32_t(n);
  }
  TransportError lastError() const override { return err; }
  void close() override { open = false; }
};

std::string epubBody(size_t n) {
  std::string s = "PK\x03\x04";
  while (s.size() < n) s += char('a' + s.size() % 26);
  return s;
}

std::string okEpub(const std::string& body) {
  return "HTTP/1.1 200 OK\r\nContent-Type: application/epub+zip\r\nContent-Length: " + std::to_string(body.size()) +
         "\r\n\r\n" + body;
}

struct CancelAt {
  int calls = 0;
  int at = -1;
  static bool fn(void* ctx) {
    auto* c = static_cast<CancelAt*>(ctx);
    return c->at >= 0 && ++c->calls > c->at;
  }
};

net::FetchResult runDownload(FakeTransport& t, store::MemFileSystem& fs, const char* start, net::DownloadSink& sink,
                             char* url, CancelAt* cancel = nullptr) {
  std::strcpy(url, start);
  net::HttpResponseParser parser;
  uint8_t buf[1024];
  net::FetchOptions o;
  o.version = "0.6.0";
  o.accept = "application/epub+zip";
  if (cancel) {
    o.cancel = &CancelAt::fn;
    o.ctx = cancel;
  }
  (void)fs;
  return net::fetch(t, url, net::kMaxUrl, parser, sink, buf, sizeof buf, o);
}

// ---- Credentials ---------------------------------------------------------------------------------------

void test_credentials_mru_and_limit() {
  Credentials c;
  TEST_ASSERT_TRUE(c.remember("Casa", "senha1"));
  TEST_ASSERT_TRUE(c.remember("Trabalho", "senha2"));
  TEST_ASSERT_TRUE(c.remember("Celular", ""));  // rede aberta
  TEST_ASSERT_EQUAL(3, c.count());
  TEST_ASSERT_EQUAL_STRING("Celular", c.at(0).ssid);
  TEST_ASSERT_TRUE(c.remember("Casa", "nova"));  // atualiza e vai para o 1º
  TEST_ASSERT_EQUAL_STRING("Casa", c.at(0).ssid);
  TEST_ASSERT_EQUAL_STRING("nova", c.at(0).pass);
  TEST_ASSERT_EQUAL(3, c.count());
  TEST_ASSERT_TRUE(c.remember("Biblioteca", "x"));  // a mais antiga (Trabalho) sai
  TEST_ASSERT_EQUAL(-1, c.find("Trabalho"));
  TEST_ASSERT_EQUAL(0, c.find("Biblioteca"));
  TEST_ASSERT_TRUE(c.forget("Casa"));
  TEST_ASSERT_FALSE(c.forget("Casa"));
  TEST_ASSERT_EQUAL(2, c.count());
  TEST_ASSERT_FALSE(c.remember("", "x"));
  TEST_ASSERT_FALSE(c.remember(std::string(33, 'a').c_str(), "x"));
  TEST_ASSERT_FALSE(c.remember("a", std::string(65, 'p').c_str()));
}

void test_credentials_blob_roundtrip_and_corruption() {
  Credentials c;
  c.remember("Rede \xC3\xA7", "p@ss w0rd");
  c.remember(std::string(32, 'S').c_str(), std::string(64, 'f').c_str());
  uint8_t blob[kBlobMax];
  const size_t n = c.encode(blob, sizeof blob);
  TEST_ASSERT_TRUE(n > 3);
  Credentials d;
  TEST_ASSERT_TRUE(d.decode(blob, n));
  TEST_ASSERT_EQUAL(2, d.count());
  TEST_ASSERT_EQUAL_STRING("Rede \xC3\xA7", d.at(1).ssid);
  TEST_ASSERT_EQUAL_STRING("p@ss w0rd", d.at(1).pass);
  // Qualquer corte ou byte extra é recusado (e a lista fica vazia).
  for (size_t k = 0; k < n; ++k) {
    Credentials e;
    TEST_ASSERT_FALSE(e.decode(blob, k));
    TEST_ASSERT_EQUAL(0, e.count());
  }
  blob[n] = 0;
  TEST_ASSERT_FALSE(d.decode(blob, n + 1));
  blob[0] = 'X';
  TEST_ASSERT_FALSE(d.decode(blob, n));
  TEST_ASSERT_EQUAL(0, c.encode(blob, 10));
}

// ---- Session ---------------------------------------------------------------------------------------------

ScanItem item(const char* ssid, int8_t rssi, bool secure) {
  ScanItem s{};
  std::strncpy(s.ssid, ssid, kMaxSsid);
  s.rssi = rssi;
  s.secure = secure;
  return s;
}

void test_scan_tidy_and_bars() {
  ScanItem it[5] = {item("A", -80, true), item("", -40, false), item("B", -50, true), item("A", -60, true),
                    item("C", -90, false)};
  const uint8_t n = tidyScan(it, 5);
  TEST_ASSERT_EQUAL(3, n);
  TEST_ASSERT_EQUAL_STRING("B", it[0].ssid);
  TEST_ASSERT_EQUAL_STRING("A", it[1].ssid);
  TEST_ASSERT_EQUAL(-60, it[1].rssi);  // o melhor sinal do SSID repetido
  TEST_ASSERT_EQUAL_STRING("C", it[2].ssid);
  TEST_ASSERT_EQUAL(4, signalBars(-50));
  TEST_ASSERT_EQUAL(3, signalBars(-65));
  TEST_ASSERT_EQUAL(2, signalBars(-70));
  TEST_ASSERT_EQUAL(1, signalBars(-85));
  TEST_ASSERT_EQUAL(0, signalBars(-95));
}

void test_session_auto_connects_best_saved_then_falls_back() {
  Credentials saved;
  saved.remember("Fraca", "f");
  saved.remember("Forte", "F");
  Session s;
  s.enter(Target::Receive);
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);
  ScanItem it[3] = {item("Forte", -50, true), item("Vizinho", -45, true), item("Fraca", -80, true)};
  s.scanDone(it, 3, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("Forte", s.ssid());
  TEST_ASSERT_EQUAL_STRING("F", s.pass());
  TEST_ASSERT_FALSE(s.shouldSave());
  s.failed(ConnectFail::Timeout);  // tenta a próxima salva visível
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("Fraca", s.ssid());
  s.failed(ConnectFail::WrongPassword);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  TEST_ASSERT_TRUE(s.lastFail() == ConnectFail::WrongPassword);
  TEST_ASSERT_EQUAL_STRING("Fraca", s.failedSsid());
  TEST_ASSERT_EQUAL_STRING("", s.pass());  // a senha não fica na memória
}

// A salva pode faltar na 1ª busca (rádio recém-ligado, beacon perdido): até 2 buscas a mais antes da lista.
void test_session_rescans_when_saved_network_missing() {
  Credentials saved;
  saved.remember("Casa", "c");
  Session s;
  s.enter(Target::Networks);
  ScanItem vizinho[1] = {item("Vizinho", -45, true)};
  s.scanDone(vizinho, 1, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);  // 1ª nova busca
  s.scanDone(vizinho, 1, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);  // 2ª
  s.scanDone(vizinho, 1, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);  // desiste: mostra a lista
  // Na 2ª tentativa a salva aparece: conecta.
  s.enter(Target::Networks);
  s.scanDone(vizinho, 1, saved);
  ScanItem casa[2] = {item("Vizinho", -45, true), item("Casa", -60, true)};
  s.scanDone(casa, 2, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("Casa", s.ssid());
  // Cancelar durante a nova busca vai para a lista; Buscar (manual) não repete.
  s.enter(Target::Networks);
  s.scanDone(vizinho, 1, saved);
  s.cancel();
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  s.rescan();
  s.scanDone(vizinho, 1, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  // A conexão caiu: o mesmo limite vale de novo, a contar do zero.
  s.choose(vizinho[0], saved);
  s.password("v");
  s.connected();
  s.lost();
  s.scanDone(vizinho, 1, saved);
  s.scanDone(vizinho, 1, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);
  s.scanDone(vizinho, 1, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  // Sem nenhuma rede salva não há o que esperar: lista na hora.
  Credentials none;
  s.enter(Target::Networks);
  s.scanDone(vizinho, 1, none);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
}

void test_session_manual_choice_password_and_save() {
  Credentials saved;
  Session s;
  s.enter(Target::Catalogs);
  ScanItem it[2] = {item("Casa", -50, true), item("Aberta", -70, false)};
  s.scanDone(it, 2, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);  // nenhuma salva
  s.choose(it[0], saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Password);
  s.cancel();
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  s.choose(it[0], saved);
  s.password("segredo123");
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("segredo123", s.pass());
  s.connected();
  TEST_ASSERT_TRUE(s.phase() == Phase::Online);
  TEST_ASSERT_TRUE(s.shouldSave());
  TEST_ASSERT_TRUE(s.target() == Target::Catalogs);
  s.forgetSecret();
  TEST_ASSERT_EQUAL_STRING("", s.pass());
  // Rede aberta: conecta direto e salva (sem senha).
  s.changeNetwork();
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);
  saved.remember("Casa", "segredo123");
  s.scanDone(it, 2, saved);  // trocar de rede: mostra a lista mesmo com a salva visível
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  s.choose(it[1], saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_TRUE(s.shouldSave());
  // Salva escolhida na lista: usa a senha guardada, não pede.
  s.cancel();
  s.choose(it[0], saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("segredo123", s.pass());
}

void test_session_wrong_password_from_user_does_not_retry_others() {
  Credentials saved;
  saved.remember("Outra", "o");
  Session s;
  s.enter(Target::Receive);
  ScanItem it[2] = {item("Nova", -40, true), item("Outra", -60, true)};
  s.scanDone(it, 2, saved);
  TEST_ASSERT_EQUAL_STRING("Outra", s.ssid());
  s.failed(ConnectFail::Timeout);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  s.choose(it[0], saved);
  s.password("errada");
  s.failed(ConnectFail::WrongPassword);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);  // volta à lista com a mensagem
  s.rescan();
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);
  s.scanDone(it, 2, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);  // busca pedida pelo usuário: sem conectar sozinho
  s.cancel();
  TEST_ASSERT_TRUE(s.phase() == Phase::Leaving);  // "Voltar" na lista sai do modo rede
}

// Rede salva cuja senha mudou no roteador: a salva é recusada; escolhida de novo na lista, pede a senha nova
// (e não repete a velha); a nova substitui a salva ao conectar.
void test_session_saved_password_rejected_asks_again() {
  Credentials saved;
  saved.remember("Casa", "velha");
  Session s;
  s.enter(Target::Catalogs);
  ScanItem it[2] = {item("Casa", -50, true), item("Outra", -60, true)};
  s.scanDone(it, 2, saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("velha", s.pass());
  s.failed(ConnectFail::WrongPassword);
  TEST_ASSERT_TRUE(s.phase() == Phase::Choosing);
  s.choose(it[0], saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Password);
  TEST_ASSERT_EQUAL_STRING("Casa", s.ssid());
  s.password("nova");
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("nova", s.pass());
  TEST_ASSERT_TRUE(s.shouldSave());
  s.connected();
  // Outro motivo (fora de alcance) ou outra rede: a salva continua valendo.
  s.changeNetwork();
  s.scanDone(it, 2, saved);
  s.choose(it[0], saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  s.failed(ConnectFail::Timeout);
  s.choose(it[0], saved);
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_EQUAL_STRING("velha", s.pass());
}

void test_session_join_lost_and_leave() {
  Credentials saved;
  saved.remember("Casa", "c");
  Session s;
  s.enter(Target::Networks);
  s.join("Console", "senha-do-console");
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  TEST_ASSERT_TRUE(s.shouldSave());
  s.connected();
  s.lost();
  TEST_ASSERT_TRUE(s.phase() == Phase::Scanning);
  ScanItem it[1] = {item("Casa", -50, true)};
  s.scanDone(it, 1, saved);  // caiu: reconecta sozinho numa salva
  TEST_ASSERT_TRUE(s.phase() == Phase::Connecting);
  s.connected();
  s.leave();
  TEST_ASSERT_TRUE(s.phase() == Phase::Leaving);
  TEST_ASSERT_EQUAL_STRING("", s.pass());
  // Eventos fora de hora não mudam nada.
  s.connected();
  s.failed(ConnectFail::Other);
  TEST_ASSERT_TRUE(s.phase() == Phase::Leaving);
}

// ---- UrlStack --------------------------------------------------------------------------------------------

void test_url_stack() {
  UrlStack st;
  TEST_ASSERT_TRUE(st.empty());
  TEST_ASSERT_EQUAL_STRING("", st.top());
  for (int i = 0; i < 10; ++i) {
    std::string u = "https://x/" + std::to_string(i);
    TEST_ASSERT_TRUE(st.push(u.c_str(), uint8_t(i)));
  }
  TEST_ASSERT_EQUAL(UrlStack::kDepth, st.size());
  TEST_ASSERT_EQUAL_STRING("https://x/9", st.top());
  st.setTopPage(4);
  TEST_ASSERT_EQUAL(4, st.topPage());
  for (int i = 9; i >= 2; --i) {
    TEST_ASSERT_EQUAL_STRING(("https://x/" + std::to_string(i)).c_str(), st.top());
    TEST_ASSERT_TRUE(st.pop());
  }
  TEST_ASSERT_FALSE(st.pop());
  TEST_ASSERT_FALSE(st.push(std::string(net::kMaxUrl, 'a').c_str()));
}

// ---- classify --------------------------------------------------------------------------------------------

void test_classify() {
  net::FetchResult r;
  TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::None);
  r.status = Status::IoError;
  r.transport = TransportError::Dns;
  TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::Dns);
  TEST_ASSERT_TRUE(classify(r, NetError::None, false) == ErrorKind::NoWifi);
  r.transport = TransportError::Tls;
  TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::Tls);
  r = net::FetchResult();
  r.status = Status::Unsupported;
  r.httpStatus = 404;
  TEST_ASSERT_TRUE(classify(r, NetError::HttpStatus, true) == ErrorKind::NotFound);
  r.httpStatus = 403;
  TEST_ASSERT_TRUE(classify(r, NetError::HttpStatus, true) == ErrorKind::Denied);
  r.httpStatus = 503;
  TEST_ASSERT_TRUE(classify(r, NetError::HttpStatus, true) == ErrorKind::ServerError);
  r.httpStatus = 418;
  TEST_ASSERT_TRUE(classify(r, NetError::HttpStatus, true) == ErrorKind::ClientError);
  TEST_ASSERT_TRUE(classify(r, NetError::NoSpace, true) == ErrorKind::CardFull);
  TEST_ASSERT_TRUE(classify(r, NetError::WriteFailed, true) == ErrorKind::CardFull);
  TEST_ASSERT_TRUE(classify(r, NetError::UnexpectedContent, true) == ErrorKind::BadContent);
  TEST_ASSERT_TRUE(classify(r, NetError::TooLarge, true) == ErrorKind::TooLarge);
  r = net::FetchResult();
  r.status = Status::Unsupported;
  r.net = NetError::InsecureRedirect;
  TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::Redirect);
  r = net::FetchResult();
  r.status = Status::Corrupt;  // XML quebrado
  TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::BadContent);
  r.cancelled = true;
  TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::Cancelled);
  TEST_ASSERT_EQUAL_STRING("tls", errorCode(ErrorKind::Tls));
  TEST_ASSERT_EQUAL_STRING("cartao_cheio", errorCode(ErrorKind::CardFull));
}

// ---- fetch -------------------------------------------------------------------------------------------------

void test_fetch_download_with_redirect_any_chunk() {
  const std::string body = epubBody(5000);
  for (size_t chunk : {size_t(1), size_t(3), size_t(64), size_t(1024)}) {
    store::MemFileSystem fs;
    FakeTransport t;
    t.chunk = chunk;
    t.replies.push_back({"HTTP/1.1 302 Found\r\nLocation: https://cdn.example/l/1.epub\r\nContent-Length: 0\r\n\r\n"});
    t.replies.push_back({okEpub(body)});
    net::DownloadSink sink(fs, "/books/Downloads/Livro.epub", net::DownloadOptions{});
    char url[net::kMaxUrl];
    const net::FetchResult r = runDownload(t, fs, "http://www.example/ebooks/1.epub", sink, url);
    TEST_ASSERT_EQUAL(Status::Ok, r.status);
    TEST_ASSERT_EQUAL(1, r.redirects);
    TEST_ASSERT_EQUAL(200, r.httpStatus);
    TEST_ASSERT_EQUAL_STRING("https://cdn.example/l/1.epub", url);
    TEST_ASSERT_EQUAL(Status::Ok, sink.commit());
    std::string got;
    TEST_ASSERT_TRUE(fs.get("/books/Downloads/Livro.epub", got));
    TEST_ASSERT_TRUE(got == body);
    TEST_ASSERT_EQUAL_STRING("www.example", t.hosts[0].c_str());
    TEST_ASSERT_FALSE(t.tlsFlags[0]);
    TEST_ASSERT_TRUE(t.tlsFlags[1]);
    TEST_ASSERT_TRUE(t.requests[1].find("GET /l/1.epub HTTP/1.1\r\n") == 0);
    TEST_ASSERT_TRUE(t.requests[1].find("User-Agent: cyd-ereader/0.6.0 (+https://") != std::string::npos);
    TEST_ASSERT_FALSE(t.open);
  }
}

// Conexão cortada em qualquer ponto: nada fica no cartão (nem o .part).
void test_fetch_cut_anywhere_leaves_nothing() {
  const std::string resp = okEpub(epubBody(600));
  for (size_t cut = 0; cut < resp.size(); cut += 13) {
    store::MemFileSystem fs;
    FakeTransport t;
    t.chunk = 50;
    t.replies.push_back({resp, TransportError::None, cut, TransportError::Timeout});
    char url[net::kMaxUrl];
    net::FetchResult r;
    {
      net::DownloadSink sink(fs, "/books/Downloads/L.epub", net::DownloadOptions{});
      r = runDownload(t, fs, "https://h/x.epub", sink, url);
      TEST_ASSERT_EQUAL(Status::IoError, r.status);
      TEST_ASSERT_TRUE(r.transport == TransportError::Timeout);
      sink.abort();
    }
    TEST_ASSERT_EQUAL(0, fs.fileCount());
    TEST_ASSERT_TRUE(classify(r, NetError::None, true) == ErrorKind::Timeout);
  }
  // Servidor fecha antes do Content-Length: Truncated -> Incomplete.
  store::MemFileSystem fs;
  FakeTransport t;
  t.replies.push_back({resp.substr(0, resp.size() - 10)});
  net::DownloadSink sink(fs, "/books/Downloads/L.epub", net::DownloadOptions{});
  char url[net::kMaxUrl];
  const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url);
  TEST_ASSERT_EQUAL(Status::Truncated, r.status);
  TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::Incomplete);
  sink.abort();
  TEST_ASSERT_EQUAL(0, fs.fileCount());
}

void test_fetch_cancel_in_the_middle() {
  store::MemFileSystem fs;
  FakeTransport t;
  t.chunk = 100;
  t.replies.push_back({okEpub(epubBody(5000))});
  CancelAt c;
  c.at = 5;  // 2 consultas (antes e depois de conectar) + 3 leituras
  char url[net::kMaxUrl];
  net::DownloadSink sink(fs, "/books/Downloads/L.epub", net::DownloadOptions{});
  const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url, &c);
  TEST_ASSERT_TRUE(r.cancelled);
  TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::Cancelled);
  TEST_ASSERT_FALSE(t.open);
  sink.abort();
  TEST_ASSERT_EQUAL(0, fs.fileCount());
}

// A conexão bloqueia (DNS, TCP, TLS) sem consultar o toque: o Cancelar apertado nela vale assim que ela volta,
// inclusive se ela falhou (a mensagem é "cancelado", não a do erro de conexão).
void test_fetch_cancel_right_after_connect() {
  store::MemFileSystem fs;
  char url[net::kMaxUrl];
  for (TransportError ce : {TransportError::None, TransportError::Tls}) {
    FakeTransport t;
    t.replies.push_back({okEpub(epubBody(500)), ce});
    CancelAt c;
    c.at = 1;  // a consulta antes de conectar passa; a de depois cancela
    net::DownloadSink sink(fs, "/books/Downloads/L.epub", net::DownloadOptions{});
    const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url, &c);
    TEST_ASSERT_TRUE(r.cancelled);
    TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::Cancelled);
    TEST_ASSERT_FALSE(t.open);
    TEST_ASSERT_EQUAL(0, t.requests.size());
  }
  TEST_ASSERT_EQUAL(0, fs.fileCount());
}

void test_fetch_card_full_mid_download() {
  store::MemFileSystem fs;
  FakeTransport t;
  t.chunk = 512;
  t.replies.push_back({okEpub(epubBody(8000))});
  char url[net::kMaxUrl];
  net::DownloadSink sink(fs, "/books/Downloads/L.epub", net::DownloadOptions{});
  fs.failNextOp(store::MemFileSystem::Op::Write, 3);
  const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url);
  TEST_ASSERT_NOT_EQUAL(Status::Ok, r.status);
  TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::CardFull);
  sink.abort();
  TEST_ASSERT_EQUAL(0, fs.fileCount());
}

void test_fetch_transport_errors_and_redirect_limits() {
  store::MemFileSystem fs;
  char url[net::kMaxUrl];
  {
    FakeTransport t;
    t.replies.push_back({"", TransportError::Tls});
    net::DownloadSink sink(fs, "/books/a.epub", net::DownloadOptions{});
    const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url);
    TEST_ASSERT_TRUE(r.transport == TransportError::Tls);
    TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::Tls);
  }
  {  // https -> http é recusado
    FakeTransport t;
    t.replies.push_back({"HTTP/1.1 301 Moved\r\nLocation: http://h/x.epub\r\n\r\n"});
    net::DownloadSink sink(fs, "/books/a.epub", net::DownloadOptions{});
    const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url);
    TEST_ASSERT_TRUE(r.net == NetError::InsecureRedirect);
    TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::Redirect);
  }
  {  // laço de redirecionamentos
    FakeTransport t;
    for (int i = 0; i < 8; ++i) t.replies.push_back({"HTTP/1.1 302 F\r\nLocation: /again\r\nContent-Length: 0\r\n\r\n"});
    net::DownloadSink sink(fs, "/books/a.epub", net::DownloadOptions{});
    const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url);
    TEST_ASSERT_TRUE(r.net == NetError::TooManyRedirects);
    TEST_ASSERT_EQUAL(6, t.hosts.size());  // a original + 5 saltos
  }
  {  // URL inválida não conecta
    FakeTransport t;
    net::DownloadSink sink(fs, "/books/a.epub", net::DownloadOptions{});
    const net::FetchResult r = runDownload(t, fs, "ftp://h/x", sink, url);
    TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::BadUrl);
    TEST_ASSERT_EQUAL(0, t.hosts.size());
  }
  {  // portal cativo: HTML no lugar do EPUB
    FakeTransport t;
    t.replies.push_back({"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 6\r\n\r\n<html>"});
    net::DownloadSink sink(fs, "/books/a.epub", net::DownloadOptions{});
    const net::FetchResult r = runDownload(t, fs, "https://h/x.epub", sink, url);
    TEST_ASSERT_TRUE(classify(r, sink.error(), true) == ErrorKind::BadContent);
  }
  TEST_ASSERT_EQUAL(0, fs.fileCount());
}

void test_fetch_feed_through_feed_sink() {
  const std::string xml =
      "<?xml version=\"1.0\"?><feed xmlns=\"http://www.w3.org/2005/Atom\"><title>Cat\xC3\xA1logo</title>"
      "<entry><title>Dom Casmurro</title><author><name>Machado</name></author>"
      "<link rel=\"http://opds-spec.org/acquisition\" type=\"application/epub+zip\" href=\"/e/55752.epub.noimages\"/>"
      "</entry></feed>";
  FakeTransport t;
  t.chunk = 5;
  t.replies.push_back({"HTTP/1.1 200 OK\r\nContent-Type: application/atom+xml; charset=utf-8\r\nTransfer-Encoding: chunked\r\n\r\n" +
                       [&] {
                         char hex[16];
                         std::snprintf(hex, sizeof hex, "%zx\r\n", xml.size());
                         return std::string(hex) + xml + "\r\n0\r\n\r\n";
                       }()});
  auto* page = new opds::Page;
  opds::FeedParser parser(*page);
  opds::FeedSink sink(parser);
  char url[net::kMaxUrl] = "https://www.gutenberg.org/ebooks.opds/";
  net::HttpResponseParser http;
  uint8_t buf[1024];
  net::FetchOptions o;
  const net::FetchResult r = net::fetch(t, url, sizeof url, http, sink, buf, sizeof buf, o);
  TEST_ASSERT_EQUAL(Status::Ok, r.status);
  TEST_ASSERT_EQUAL(Status::Ok, sink.finish());
  TEST_ASSERT_EQUAL(1, page->count);
  TEST_ASSERT_EQUAL_STRING("Dom Casmurro", page->str(page->entries[0].title));
  TEST_ASSERT_EQUAL_STRING("Machado", page->str(page->entries[0].author));
  delete page;
}

// Feed sem fim (ou enorme): ao passar do teto o fetch para e devolve Ok com o que veio; as entradas completas
// ficam (finish = Truncated, que a tela aceita com entradas).
void test_fetch_body_ceiling_keeps_what_arrived() {
  std::string xml = "<feed xmlns=\"http://www.w3.org/2005/Atom\"><title>Grande</title>";
  for (int i = 0; i < 400; ++i)
    xml += "<entry><title>Livro " + std::to_string(i) + "</title><link rel=\"subsection\" "
           "type=\"application/atom+xml\" href=\"/l/" + std::to_string(i) + "\"/></entry>";
  xml += "</feed>";
  FakeTransport t;
  t.chunk = 512;
  t.replies.push_back({"HTTP/1.1 200 OK\r\nContent-Type: application/atom+xml\r\n\r\n" + xml});
  auto* page = new opds::Page;
  opds::FeedParser parser(*page);
  opds::FeedSink sink(parser);
  char url[net::kMaxUrl] = "https://h/feed";
  net::HttpResponseParser http;
  uint8_t buf[1024];
  net::FetchOptions o;
  o.maxBody = 4000;
  const net::FetchResult r = net::fetch(t, url, sizeof url, http, sink, buf, sizeof buf, o);
  TEST_ASSERT_EQUAL(Status::Ok, r.status);
  TEST_ASSERT_TRUE(r.bodyBytes >= 4000 && r.bodyBytes < 4000 + 512);
  TEST_ASSERT_FALSE(t.open);
  TEST_ASSERT_EQUAL(Status::Truncated, sink.finish());
  TEST_ASSERT_TRUE(page->count > 10);
  TEST_ASSERT_EQUAL_STRING("Livro 0", page->str(page->entries[0].title));
  delete page;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_session_set_target_keeps_phase() {
  Session s;
  s.enter(Target::Networks);
  s.join("casa", "segredo123");
  TEST_ASSERT_EQUAL(int(Phase::Connecting), int(s.phase()));
  s.setTarget(Target::Receive);  // console "recv on" no meio da conexão
  TEST_ASSERT_EQUAL(int(Phase::Connecting), int(s.phase()));
  TEST_ASSERT_EQUAL(int(Target::Receive), int(s.target()));
  s.connected();
  TEST_ASSERT_EQUAL(int(Phase::Online), int(s.phase()));
  TEST_ASSERT_TRUE(s.shouldSave());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_credentials_mru_and_limit);
  RUN_TEST(test_credentials_blob_roundtrip_and_corruption);
  RUN_TEST(test_scan_tidy_and_bars);
  RUN_TEST(test_session_auto_connects_best_saved_then_falls_back);
  RUN_TEST(test_session_rescans_when_saved_network_missing);
  RUN_TEST(test_session_manual_choice_password_and_save);
  RUN_TEST(test_session_wrong_password_from_user_does_not_retry_others);
  RUN_TEST(test_session_saved_password_rejected_asks_again);
  RUN_TEST(test_session_join_lost_and_leave);
  RUN_TEST(test_url_stack);
  RUN_TEST(test_classify);
  RUN_TEST(test_fetch_download_with_redirect_any_chunk);
  RUN_TEST(test_fetch_cut_anywhere_leaves_nothing);
  RUN_TEST(test_fetch_cancel_in_the_middle);
  RUN_TEST(test_fetch_cancel_right_after_connect);
  RUN_TEST(test_fetch_card_full_mid_download);
  RUN_TEST(test_fetch_transport_errors_and_redirect_limits);
  RUN_TEST(test_fetch_feed_through_feed_sink);
  RUN_TEST(test_fetch_body_ceiling_keeps_what_arrived);
  RUN_TEST(test_session_set_target_keeps_phase);
  return UNITY_END();
}
