#include "app/NetMode.h"

#include <Arduino.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <string.h>

#include <new>

#include "catalog/DownloadPath.h"
#include "hal/CydDisplay.h"
#include "hal/CydTouch.h"
#include "hal/HeapProbe.h"
#include "hal/SdFileSystem.h"
#include "hal/WallClock.h"
#include "net/Download.h"
#include "net/Url.h"
#include "opds/OpenSearch.h"
#include "opds/Opds2Parser.h"
#include "qr/QrCode.h"
#include "recv/Routes.h"
#include "recv/Upload.h"
#include "ui/KeyboardView.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::app {
namespace {

using ui::Rect;
using ui::kFooterH;
using ui::kHeaderH;
using ui::kRowH;
using ui::kScreenH;
using ui::kScreenW;
namespace str = ui::str;

constexpr size_t kBuf = 2048;
constexpr uint8_t kRows = (kScreenH - kHeaderH - kFooterH) / kRowH;  // 6
constexpr const char* kAcceptFeed =
    "application/atom+xml;profile=opds-catalog, application/opds+json, application/atom+xml;q=0.9, application/xml;q=0.8, "
    "*/*;q=0.5";
constexpr const char* kAcceptBook = "application/epub+zip, text/plain;q=0.9, */*;q=0.5";
constexpr const char* kAcceptOsd = "application/opensearchdescription+xml, application/xml;q=0.9, */*;q=0.5";
constexpr size_t kSearchMax = 64;
// Teto do corpo do feed e do OSD: a página só guarda 32 entradas e 6 KB de textos; um servidor que manda
// megabytes (ou não para) prenderia a tela. Passou do teto: fica o que já foi lido.
constexpr uint32_t kMaxFeedBody = 1024u * 1024u;

// Teclado: campo de texto e botão "Mostrar" acima dele (y < kbd::kTop).
constexpr Rect kField{4, 40, 232, 36};
constexpr Rect kShowBtn{140, 80, 96, 38};

// Painel de rede (Hub).
constexpr Rect kHubCatalogs{8, 112, 224, 40};
constexpr Rect kHubReceive{8, 156, 224, 40};
constexpr Rect kHubChange{8, 200, 224, 40};

// Receber: QR (versão 2-L, 25 módulos + 2 de margem de cada lado, 4 px por módulo = 116 px). O endereço com o
// código ("http://255.255.255.255/?k=1234", 30 B) cabe nos 32 B da 2-L; na M iria à versão 3 e invadiria o status.
constexpr int16_t kQrTop = 98;
constexpr int16_t kQrScale = 4;
constexpr int16_t kRecvStatusY = 218;

Rect rowRect(uint8_t r) { return Rect{4, int16_t(kHeaderH + r * kRowH + 2), 232, int16_t(kRowH - 4)}; }
int rowAt(int16_t y) {
  if (y < kHeaderH || y >= kScreenH - kFooterH) return -1;
  return (y - kHeaderH) / kRowH;
}
Rect forgetRect(uint8_t r) { return Rect{152, int16_t(kHeaderH + r * kRowH + 3), 80, int16_t(kRowH - 6)}; }

void footer(uint8_t n, Rect out[]) { ui::footerRects(n, out); }

// Rodapé de 4 com os botões de seta (bits de `narrow`) estreitos, para "Voltar" e "Buscar" caberem inteiros.
void footer4(uint8_t narrow, Rect out[]) {
  ui::footerRects(4, out);
  constexpr int16_t kGap = 4, kNarrowW = 36;
  const int nn = __builtin_popcount(narrow);
  const int16_t wide = int16_t((kScreenW - kGap * 5 - kNarrowW * nn) / (4 - nn));
  int16_t x = kGap;
  for (uint8_t i = 0; i < 4; ++i) {
    out[i].x = x;
    out[i].w = (narrow >> i) & 1 ? kNarrowW : wide;
    x = int16_t(x + out[i].w + kGap);
  }
}

// Botões do rodapé com uma fonte só (como na biblioteca): se um rótulo não cabe na normal, todos vão na pequena.
void drawFooterButtons(lgfx::LovyanGFX& g, const Rect b[], const char* const labels[], const bool on[], uint8_t n) {
  bool small = false;
  for (uint8_t i = 0; i < n; ++i) small = small || ui::groupNeedsSmallFont(g, b[i], &labels[i], 1);
  for (uint8_t i = 0; i < n; ++i) ui::drawButtonOn(g, b[i], labels[i], ui::pal().panel, on[i], false, small);
}

// Fundo da área da lista: cor sólida sob as `used` linhas de cima (sem lascas do decorado entre os cards).
void listBackdrop(lgfx::LovyanGFX& g, size_t used) {
  if (used > kRows) used = kRows;
  ui::drawListBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)}, int16_t(used * kRowH));
}

void footerBar(lgfx::LovyanGFX& g) {
  const theme::Palette& p = ui::pal();
  g.fillRect(0, kScreenH - kFooterH, kScreenW, kFooterH, p.panel);
  g.drawFastHLine(0, kScreenH - kFooterH, kScreenW, p.panelBorder);
}

// Cadeado (rede protegida) desenhado por código: a fonte da interface não tem o símbolo.
void drawLock(lgfx::LovyanGFX& g, int16_t x, int16_t y, uint16_t c) {
  g.drawRoundRect(x + 2, y, 8, 9, 3, c);
  g.drawRoundRect(x + 3, y + 1, 6, 8, 2, c);
  g.fillRoundRect(x, y + 6, 12, 9, 2, c);
}

// Barras de sinal (0..4). As inativas ficam apagadas: o cinza do tema (muted) puxado para a cor de fundo,
// porque o panelBorder de alguns temas é quase preto e as 4 barras pareciam sempre cheias.
void drawBars(lgfx::LovyanGFX& g, int16_t x, int16_t y, uint8_t bars, uint16_t on, uint16_t under) {
  const uint16_t off = theme::mix565(ui::pal().muted, under, 170);
  for (uint8_t i = 0; i < 4; ++i) {
    const int16_t h = int16_t(4 + i * 4);
    g.fillRect(x + i * 5, y + 16 - h, 3, h, i < bars ? on : off);
  }
}

const char* nextCp(const char* s) {
  ++s;
  while ((uint8_t(*s) & 0xC0) == 0x80) ++s;
  return s;
}

// Texto quebrado por palavras com teto de linhas; a última linha que não couber termina em "...".
int16_t wrapLines(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t w, uint8_t maxLines,
                  int16_t lineH) {
  char line[128];
  for (uint8_t n = 0; *s && n < maxLines; ++n) {
    const char* end = s;
    const char* fit = s;
    while (*end) {
      const char* we = end;
      while (*we == ' ') ++we;
      while (*we && *we != ' ') we = nextCp(we);
      const size_t len = size_t(we - s);
      if (len >= sizeof line) break;
      memcpy(line, s, len);
      line[len] = '\0';
      if (g.textWidth(line) > w) break;
      fit = we;
      end = we;
    }
    if (fit == s) {  // palavra maior que a linha: corta por caractere
      fit = s;
      while (*fit) {
        const char* nx = nextCp(fit);
        const size_t len = size_t(nx - s);
        if (len >= sizeof line) break;
        memcpy(line, s, len);
        line[len] = '\0';
        if (g.textWidth(line) > w && fit != s) break;
        fit = nx;
      }
    }
    const bool last = n + 1 == maxLines && *fit;
    size_t len = size_t(fit - s);
    if (len >= sizeof line) len = sizeof line - 1;
    memcpy(line, s, len);
    line[len] = '\0';
    if (last) {
      ui::drawClipped(g, s, x, y, w);  // corta com "..."
    } else {
      g.drawString(line, x, y);
    }
    y = int16_t(y + lineH);
    s = fit;
    while (*s == ' ') ++s;
  }
  return y;
}

void fmtSize(uint32_t b, char* out, size_t cap) {
  if (b < 1024u * 1024u) {
    snprintf(out, cap, "%lu KB", (unsigned long)((b + 1023) / 1024));
  } else {
    const uint32_t tenths = uint32_t((uint64_t(b) * 10 + 524288) / 1048576);
    snprintf(out, cap, "%lu,%lu MB", (unsigned long)(tenths / 10), (unsigned long)(tenths % 10));
  }
}

const char* phaseName(netmode::Phase p) {
  switch (p) {
    case netmode::Phase::Off: return "desligado";
    case netmode::Phase::Scanning: return "buscando";
    case netmode::Phase::Choosing: return "escolhendo";
    case netmode::Phase::Password: return "senha";
    case netmode::Phase::Connecting: return "conectando";
    case netmode::Phase::Online: return "conectado";
    case netmode::Phase::Leaving: return "saindo";
  }
  return "?";
}

const char* failName(netmode::ConnectFail f) {
  switch (f) {
    case netmode::ConnectFail::None: return "nenhuma";
    case netmode::ConnectFail::NotFound: return "rede_ausente";
    case netmode::ConnectFail::WrongPassword: return "senha";
    case netmode::ConnectFail::Timeout: return "tempo";
    case netmode::ConnectFail::Other: return "outra";
  }
  return "?";
}

// Motivo de um envio que falhou, em português (o código da API fica no log e na resposta JSON).
const char* recvErrorText(recv::UploadError e) {
  using recv::UploadError;
  switch (e) {
    case UploadError::None:
    case UploadError::NoLength: return str::kRecvErrRequest;
    case UploadError::Empty: return str::kRecvErrEmpty;
    case UploadError::BadName:
    case UploadError::PathTooLong: return str::kRecvErrName;
    case UploadError::BadExtension: return str::kRecvErrFormat;
    case UploadError::BadCollection: return str::kRecvErrCollection;
    case UploadError::NameTaken: return str::kRecvErrNameTaken;
    case UploadError::TooLarge: return str::kRecvErrTooLarge;
    case UploadError::NoSpace: return str::kRecvErrCardFull;
    case UploadError::Mkdir:
    case UploadError::Open:
    case UploadError::Write:
    case UploadError::Rename: return str::kRecvErrCard;
    case UploadError::Incomplete: return str::kRecvErrIncomplete;
    case UploadError::Busy: return str::kRecvErrBusy;
  }
  return str::kRecvErrRequest;
}

// Corpo descartado, só contado (console "net get").
class CountSink : public net::HttpBodySink {
 public:
  Status onHead(const net::HttpHead& h) override {
    status = h.status;
    return net::isRedirectStatus(h.status) ? Status::End : Status::Ok;
  }
  Status onBody(const uint8_t*, size_t n) override {
    bytes += n;
    return Status::Ok;
  }
  uint16_t status = 0;
  uint32_t bytes = 0;
};

// Documento OpenSearch (busca de catálogos como o calibre).
class OsdSink : public net::HttpBodySink {
 public:
  explicit OsdSink(opds::OpenSearchParser& p) : p_(p) {}
  Status onHead(const net::HttpHead& h) override {
    if (net::isRedirectStatus(h.status)) return Status::End;
    if (h.status != 200) {
      error = net::NetError::HttpStatus;
      return Status::Unsupported;
    }
    p_.reset();
    return Status::Ok;
  }
  Status onBody(const uint8_t* d, size_t n) override {
    const Status st = p_.feed(d, n);
    return st == Status::Ok || st == Status::End ? Status::Ok : st;
  }
  net::NetError error = net::NetError::None;

 private:
  opds::OpenSearchParser& p_;
};

void printQuoted(const char* key, const char* v) {
  // Valor entre aspas para o console, sem quebras de linha.
  Serial.printf(" %s=\"", key);
  for (const char* s = v; *s; ++s) Serial.write(*s == '"' ? '\'' : (uint8_t(*s) < 0x20 ? ' ' : *s));
  Serial.write('"');
}

}  // namespace

NetMode::NetMode(ui::UiContext& ctx, const char* version) : ctx_(ctx), version_(version), kb_(kbd::kMaxText) {}

NetMode::~NetMode() {
  if (watch_) {
    stopCancelWatch();
    esp_timer_delete(watch_);
  }
  shutdown();
  delete server_;
  delete transport_;
  delete stack_;
  delete http_;
  delete opds2_;
  delete parser_;
  delete page_;
  delete cats_;
  free(buf_);
  free(url_);
  free(target_);
  free(scratch_);
}

const char* NetMode::begin(netmode::Target t) {
  cats_ = new (std::nothrow) catalog::CatalogList();
  page_ = new (std::nothrow) opds::Page();
  parser_ = page_ ? new (std::nothrow) opds::FeedParser(*page_) : nullptr;
  opds2_ = parser_ ? new (std::nothrow) opds::Opds2Parser(*parser_) : nullptr;
  http_ = new (std::nothrow) net::HttpResponseParser();
  stack_ = new (std::nothrow) netmode::UrlStack();
  transport_ = new (std::nothrow) net::NetTransport();
  buf_ = static_cast<uint8_t*>(malloc(kBuf));
  url_ = static_cast<char*>(malloc(net::kMaxUrl));
  target_ = static_cast<char*>(malloc(net::kMaxUrl));
  scratch_ = static_cast<char*>(malloc(4 * net::kMaxUrl));
  if (!cats_ || !page_ || !parser_ || !opds2_ || !http_ || !stack_ || !transport_ || !buf_ || !url_ || !target_ || !scratch_) {
    log_e("rede: sem memoria para as estruturas");
    return str::kNetNoMemory;
  }
  url_[0] = '\0';
  stack_->clear();
  // Envio ou download cortado por queda de energia deixa o .part no cartão (nada transfere ainda).
  const uint32_t t0 = millis();
  const uint16_t stale = recv::removeStaleParts(ctx_.sd);
  log_i("rede: %u .part esquecidos apagados em %lu ms", unsigned(stale), (unsigned long)(millis() - t0));
  hal::WifiHal::loadSaved(creds_);
  esp_timer_create_args_t wa = {};
  wa.callback = &NetMode::watchTouch;
  wa.arg = this;
  wa.name = "cancelar";
  if (esp_timer_create(&wa, &watch_) != ESP_OK) {
    log_e("rede: timer do Cancelar nao criado");
    return str::kNetNoMemory;
  }
  if (!wifi_.start()) return str::kNetWifiFail;
  transport_->setAbort(&NetMode::cancelCheck, this);
  session_.enter(t);
  view_ = View::Status;
  draw();
  return nullptr;
}

void NetMode::shutdown() {
  if (server_) server_->end();
  wifi_.stop();
}

bool NetMode::busy() const { return server_ && server_->receiving(); }

void NetMode::leave(Exit e) {
  exit_ = e;
  session_.leave();
}

// ---- Wi-Fi ----------------------------------------------------------------------------------------

void NetMode::startScanIfNeeded() {
  if (scanRunning_) return;
  scanRunning_ = wifi_.startScan();
  if (!scanRunning_) {
    log_w("wifi: busca nao iniciou");
    scanN_ = 0;
    session_.scanDone(scan_, 0, creds_);
    afterScan();
    return;
  }
  view_ = View::Status;
  draw();
}

void NetMode::afterScan() {
  if (session_.phase() == netmode::Phase::Connecting) {
    connectNow();
  } else if (session_.phase() == netmode::Phase::Scanning) {
    log_i("wifi: nenhuma rede salva na busca, buscando de novo");  // o próximo tick começa a busca
  } else {
    view_ = View::Networks;
    draw();
  }
}

void NetMode::pollScan() {
  int n = wifi_.scanResult(scan_, netmode::kMaxScan);
  if (n == -1) return;
  scanRunning_ = false;
  if (n < 0) n = 0;
  scanN_ = netmode::tidyScan(scan_, uint8_t(n));
  if (consoleScan_) {
    printScan(scan_, scanN_);
    consoleScan_ = false;
  }
  if (session_.phase() != netmode::Phase::Scanning) {  // busca só do console (já conectado)
    if (view_ == View::Networks) draw();
    return;
  }
  session_.scanDone(scan_, scanN_, creds_);
  lost_ = false;
  listPage_ = 0;
  afterScan();
}

void NetMode::connectNow() {
  wifi_.connect(session_.ssid(), session_.pass());
  view_ = View::Status;
  draw();
}

void NetMode::saveCreds() {
  if (!creds_.remember(session_.ssid(), session_.pass())) return;
  if (!hal::WifiHal::storeSaved(creds_)) log_w("wifi: nao gravou a rede na NVS");
}

void NetMode::pollLink() {
  const hal::WifiLink link = wifi_.poll();
  const netmode::Phase ph = session_.phase();
  if (ph == netmode::Phase::Connecting) {
    if (link == hal::WifiLink::Connected) {
      if (session_.shouldSave()) saveCreds();
      session_.forgetSecret();
      session_.connected();
      if (consoleJoin_) {
        char ip[16];
        wifi_.ipString(ip, sizeof ip);
        Serial.printf("WIFI conectado ip=%s rssi=%d", ip, int(wifi_.rssi()));
        printQuoted("ssid", wifi_.ssid());
        Serial.println();
        consoleJoin_ = false;
      }
      onOnline();
    } else if (link == hal::WifiLink::Failed) {
      const netmode::ConnectFail why = wifi_.failReason();
      if (consoleJoin_) {
        Serial.printf("WIFI falha motivo=%s", failName(why));
        printQuoted("ssid", session_.ssid());
        Serial.println();
        consoleJoin_ = false;
      }
      session_.failed(why);
      if (session_.phase() == netmode::Phase::Connecting) {
        connectNow();
      } else {
        listPage_ = 0;
        view_ = View::Networks;
        draw();
      }
    }
  } else if (ph == netmode::Phase::Online && link == hal::WifiLink::Failed) {
    if (server_) server_->end();
    session_.lost();
    lost_ = true;
    scanRunning_ = false;
    view_ = View::Status;
    draw();
  }
}

void NetMode::onOnline() {
  wifi_.ipString(ip_, sizeof ip_);
  wifi_.startClock(ctx_.settings.ntpServer);
  ctx_.heap.mark("H7c");  // conectado (antes de qualquer TLS)
  switch (session_.target()) {
    case netmode::Target::Receive: enterReceive(); return;
    case netmode::Target::Catalogs:
      if (!stack_->empty() && page_->count && !pageDirty_) {  // reconectou no meio da navegação: a página continua
        view_ = View::Feed;
        draw();
        return;
      }
      enterCatalogs();
      return;
    case netmode::Target::Networks:
      view_ = View::Hub;
      draw();
      return;
  }
}

void NetMode::printScan(const netmode::ScanItem* items, uint8_t n) {
  Serial.printf("WIFI busca redes=%u\n", unsigned(n));
  for (uint8_t i = 0; i < n; ++i) {
    Serial.printf("WIFI rede i=%u rssi=%d barras=%u protegida=%d salva=%d", unsigned(i), int(items[i].rssi),
                  unsigned(netmode::signalBars(items[i].rssi)), int(items[i].secure),
                  int(creds_.find(items[i].ssid) >= 0));
    printQuoted("ssid", items[i].ssid);
    Serial.println();
  }
}

// ---- laço -----------------------------------------------------------------------------------------

void NetMode::tick(uint32_t nowMs) {
  switch (session_.phase()) {
    case netmode::Phase::Scanning:
      startScanIfNeeded();
      pollScan();
      break;
    case netmode::Phase::Connecting: pollLink(); break;
    case netmode::Phase::Online:
      pollLink();
      if (view_ == View::Receive && server_ && server_->running()) {
        if (server_->poll(server_->receiving() ? 40 : 4)) activity_ = true;
        // Progresso no máximo 4 vezes por segundo (o desenho rouba tempo do socket); início/fim na hora.
        const bool changed = server_->takeChanged();
        const bool due = nowMs - lastServerDrawMs_ >= 250;
        if ((changed && (!server_->receiving() || due)) || (server_->receiving() && due)) {
          lastServerDrawMs_ = nowMs;
          drawReceiveStatus();
        }
      }
      break;
    case netmode::Phase::Leaving:
      if (exit_ == Exit::None) exit_ = Exit::Leave;
      return;
    default: break;
  }
  if (consoleScan_ && session_.phase() != netmode::Phase::Scanning) {
    const int n = wifi_.scanResult(scan_, netmode::kMaxScan);
    if (n != -1) {
      scanN_ = n > 0 ? netmode::tidyScan(scan_, uint8_t(n)) : 0;
      printScan(scan_, scanN_);
      consoleScan_ = false;
      scanRunning_ = false;
      if (view_ == View::Networks) draw();
    }
  }
  // Relógio no cabeçalho (minuto a minuto) nas vistas que o mostram.
  if (nowMs - lastClockMs_ >= 1000) {
    lastClockMs_ = nowMs;
    static char s_last[8] = "";
    char now[8] = "";
    hal::wallclock::hhmm(now, sizeof now);
    if (strcmp(now, s_last) != 0) {
      strlcpy(s_last, now, sizeof s_last);
      if (view_ == View::Hub) header(str::kNetInfoTitle);
      else if (view_ == View::Catalogs) header(str::kCatTitle);
      else if (view_ == View::Receive) header(str::kRecvTitle);
    }
  }
}

// ---- desenho --------------------------------------------------------------------------------------

void NetMode::header(const char* title) {
  char clock[8] = "";
  hal::wallclock::hhmm(clock, sizeof clock);
  ui::drawHeader(ctx_.display.gfx(), title, clock[0] ? clock : nullptr);
}

void NetMode::draw() {
  switch (view_) {
    case View::Status: drawStatus(); break;
    case View::Networks: drawNetworks(); break;
    case View::Saved: drawSaved(); break;
    case View::Password: drawPassword(true); break;
    case View::Hub: drawHub(); break;
    case View::Catalogs: drawCatalogs(); break;
    case View::Feed: drawFeed(); break;
    case View::Details: drawDetails(); break;
    case View::Done: drawDone(); break;
    case View::Error: drawError(); break;
    case View::Search: drawSearch(true); break;
    case View::Receive: drawReceive(); break;
  }
}

void NetMode::drawBusy(const char* title, const char* label, bool cancel, uint8_t maxLines) {
  auto& g = ctx_.display.gfx();
  ui::drawHeader(g, title);
  ui::drawBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)});
  const Rect card{12, 80, 216, 120};
  ui::drawCard(g, card);
  ui::useUiFont(g, ui::pal().fg, ui::pal().panel);
  wrapLines(g, label, card.x + 10, card.y + 14, card.w - 20, maxLines, int16_t(ui::uiLineHeight() + 2));
  footerBar(g);
  if (cancel) {
    Rect b[1];
    footer(1, b);
    ui::drawButtonOn(g, b[0], str::kNetCancel, ui::pal().panel);
  }
  ui::useUiFont(g);
}

void NetMode::drawProgress(uint32_t done, uint32_t total) {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  const Rect bar{24, 156, 192, 14};
  g.fillRect(bar.x, bar.y, bar.w, bar.h + 24, p.panel);
  g.drawRect(bar.x, bar.y, bar.w, bar.h, p.panelBorder);
  if (total) {
    const uint32_t w = uint32_t(uint64_t(bar.w - 2) * (done > total ? total : done) / total);
    g.fillRect(bar.x + 1, bar.y + 1, int16_t(w), bar.h - 2, p.accent);
  }
  char a[16], b[16], line[48];
  fmtSize(done, a, sizeof a);
  if (total) {
    fmtSize(total, b, sizeof b);
    snprintf(line, sizeof line, str::kCatOfFmt, a, b);
  } else {
    strlcpy(line, a, sizeof line);
  }
  ui::useUiFont(g, p.muted, p.panel);
  g.setFont(ui::uiFontSmall());
  g.setTextDatum(lgfx::textdatum_t::top_center);
  g.drawString(line, kScreenW / 2, bar.y + bar.h + 4);
  g.setTextDatum(lgfx::textdatum_t::top_left);
  ui::useUiFont(g);
}

void NetMode::drawStatus() {
  char line[96];
  const char* label = str::kNetPreparing;
  switch (session_.phase()) {
    case netmode::Phase::Scanning: label = lost_ ? str::kNetLost : str::kNetScanning; break;
    case netmode::Phase::Connecting:
      snprintf(line, sizeof line, str::kNetConnectingFmt, session_.ssid());
      label = line;
      break;
    default: break;
  }
  drawBusy(str::kNetTitle, label, true);
}

void NetMode::drawNetworks() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  const uint8_t banner = session_.lastFail() != netmode::ConnectFail::None && session_.failedSsid()[0] ? 1 : 0;
  const uint8_t rows = uint8_t(kRows - banner);
  const uint8_t pages = scanN_ ? uint8_t((scanN_ + rows - 1) / rows) : 1;
  if (listPage_ >= pages) listPage_ = 0;
  char pg[12];
  snprintf(pg, sizeof pg, str::kPageFmt, unsigned(listPage_ + 1), unsigned(pages));
  ui::drawHeader(g, str::kNetWifiTitle, pg);
  const size_t first = size_t(listPage_) * rows;
  listBackdrop(g, banner + (scanN_ > first ? scanN_ - first : 0));
  if (banner) {
    char msg[96];
    const char* fmt = str::kNetFailOther;
    switch (session_.lastFail()) {
      case netmode::ConnectFail::WrongPassword: fmt = str::kNetFailWrongPass; break;
      case netmode::ConnectFail::NotFound: fmt = str::kNetFailNotFound; break;
      case netmode::ConnectFail::Timeout: fmt = str::kNetFailTimeout; break;
      default: break;
    }
    snprintf(msg, sizeof msg, fmt, session_.failedSsid());
    ui::drawCard(g, rowRect(0));
    ui::useUiFont(g, ui::accentText(), p.panel);
    g.setFont(ui::uiFontSmall());
    wrapLines(g, msg, 10, kHeaderH + 4, 220, 2, 16);
  }
  if (scanN_ == 0) {
    ui::useUiFont(g, p.muted, p.bg);
    wrapLines(g, str::kNetNoNetworks, 12, kHeaderH + 12 + banner * kRowH, 216, 3, int16_t(ui::uiLineHeight() + 2));
  }
  for (uint8_t r = 0; r < rows; ++r) {
    const size_t i = size_t(listPage_) * rows + r;
    if (i >= scanN_) break;
    const netmode::ScanItem& it = scan_[i];
    const uint8_t row = uint8_t(r + banner);
    const bool alt = (row & 1) != 0;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    const Rect rr = rowRect(row);
    ui::drawCard(g, rr, alt);
    if (it.secure) drawLock(g, 10, rr.y + 10, p.muted);
    const bool saved = creds_.find(it.ssid) >= 0;
    ui::useUiFont(g, p.fg, fill);
    ui::drawClipped(g, it.ssid, 28, rr.y + (rr.h - int16_t(ui::uiLineHeight())) / 2, saved ? 136 : 172);
    if (saved) {
      g.setFont(ui::uiFontSmall());
      g.setTextColor(p.muted, fill);
      g.drawString(str::kNetSavedMark, 168, rr.y + 10);
    }
    drawBars(g, 210, rr.y + 10, netmode::signalBars(it.rssi), p.fg, fill);
  }
  footerBar(g);
  Rect b[4];
  footer4(0b0100, b);
  const char* const labels[4] = {str::kNetExit, str::kNetSaved, str::kNextPage, str::kNetScan};
  const bool on[4] = {true, creds_.count() > 0, pages > 1, true};
  drawFooterButtons(g, b, labels, on, 4);
  ui::useUiFont(g);
}

void NetMode::drawSaved() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  ui::drawHeader(g, str::kNetSavedTitle);
  listBackdrop(g, creds_.count());
  if (creds_.count() == 0) {
    ui::useUiFont(g, p.muted, p.bg);
    g.drawString(str::kNetNoSaved, 12, kHeaderH + 12);
  }
  for (uint8_t i = 0; i < creds_.count(); ++i) {
    const bool alt = (i & 1) != 0;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    const Rect rr = rowRect(i);
    ui::drawCard(g, rr, alt);
    ui::useUiFont(g, p.fg, fill);
    ui::drawClipped(g, creds_.at(i).ssid, 12, rr.y + (rr.h - int16_t(ui::uiLineHeight())) / 2, 136);
    ui::drawButtonOn(g, forgetRect(i), str::kNetForget, fill);
  }
  footerBar(g);
  Rect b[1];
  footer(1, b);
  ui::drawButtonOn(g, b[0], str::kBack, p.panel);
  ui::useUiFont(g);
}

void NetMode::drawPassword(bool full) {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  if (full) {
    char t[64];
    snprintf(t, sizeof t, str::kNetPasswordFmt, session_.ssid());
    ui::drawHeader(g, t);
    g.fillRect(0, kHeaderH, kScreenW, kbd::kTop - kHeaderH, p.bg);
    ui::drawKeyboard(g, kb_);
  }
  g.fillRect(0, kHeaderH, kScreenW, kbd::kTop - kHeaderH, p.bg);
  ui::drawTextField(g, kField.x, kField.y, kField.w, kField.h, kb_.text(), !showPass_);
  ui::drawButtonOn(g, kShowBtn, showPass_ ? str::kNetHide : str::kNetShow, p.bg, true, showPass_);
  ui::useUiFont(g);
}

void NetMode::drawSearch(bool full) {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  if (full) {
    char t[64];
    snprintf(t, sizeof t, str::kCatSearchFmt, catIdx_ >= 0 ? cats_->at(uint8_t(catIdx_)).name : "");
    ui::drawHeader(g, t);
    ui::drawKeyboard(g, kb_);
  }
  g.fillRect(0, kHeaderH, kScreenW, kbd::kTop - kHeaderH, p.bg);
  ui::drawTextField(g, kField.x, kField.y, kField.w, kField.h, kb_.text(), false);
  ui::useUiFont(g);
}

void NetMode::drawHub() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  header(str::kNetInfoTitle);
  ui::drawBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)});
  const Rect card{8, 40, 224, 66};
  ui::drawCard(g, card);
  ui::useUiFont(g, p.fg, p.panel);
  g.setFont(ui::uiFontSmall());
  char line[80];
  snprintf(line, sizeof line, "%s", wifi_.ssid());
  ui::drawClipped(g, line, 14, 46, 170);
  drawBars(g, 204, 44, netmode::signalBars(wifi_.rssi()), p.fg, p.panel);
  snprintf(line, sizeof line, "http://%s/", ip_);
  g.drawString(line, 14, 64);
  char clock[8];
  if (!hal::wallclock::hhmm(clock, sizeof clock)) strlcpy(clock, "--:--", sizeof clock);
  snprintf(line, sizeof line, str::kNetClockFmt, clock);
  g.setTextColor(p.muted, p.panel);
  g.drawString(line, 14, 82);
  ui::drawButtonOn(g, kHubCatalogs, str::kMenuCatalogs, p.bg);
  ui::drawButtonOn(g, kHubReceive, str::kMenuReceive, p.bg);
  ui::drawButtonOn(g, kHubChange, str::kNetChange, p.bg);
  footerBar(g);
  Rect b[2];
  footer(2, b);
  const char* const labels[2] = {str::kNetExit, str::kNetSaved};
  const bool on[2] = {true, creds_.count() > 0};
  drawFooterButtons(g, b, labels, on, 2);
  ui::useUiFont(g);
}

void NetMode::drawCatalogs() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  header(str::kCatTitle);
  const uint8_t n = cats_->count();
  const uint8_t pages = n ? uint8_t((n + kRows - 1) / kRows) : 1;
  if (listPage_ >= pages) listPage_ = 0;
  listBackdrop(g, size_t(n) - size_t(listPage_) * kRows);
  if (n == 0) {
    ui::useUiFont(g, p.muted, p.bg);
    wrapLines(g, str::kCatEmpty, 12, kHeaderH + 12, 216, 3, int16_t(ui::uiLineHeight() + 2));
  }
  for (uint8_t r = 0; r < kRows; ++r) {
    const uint8_t i = uint8_t(listPage_ * kRows + r);
    if (i >= n) break;
    const bool alt = (r & 1) != 0;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    const Rect rr = rowRect(r);
    ui::drawCard(g, rr, alt);
    ui::drawFolderIcon(g, 10, rr.y + 6, fill);
    ui::useUiFont(g, p.collection, fill);
    ui::drawClipped(g, cats_->at(i).name, 40, rr.y + (rr.h - int16_t(ui::uiLineHeight())) / 2, 190);
  }
  footerBar(g);
  Rect b[4];
  footer4(0b0110, b);
  const char* const labels[4] = {str::kNetExit, str::kPrevPage, str::kNextPage, str::kCatNav};
  const bool on[4] = {true, listPage_ > 0, listPage_ + 1 < pages, true};
  drawFooterButtons(g, b, labels, on, 4);
  ui::useUiFont(g);
}

void NetMode::drawFeed() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  const uint8_t n = page_->count;
  const uint8_t pages = n ? uint8_t((n + kRows - 1) / kRows) : 1;
  if (feedPage_ >= pages) feedPage_ = uint8_t(pages - 1);
  char pg[16];
  snprintf(pg, sizeof pg, str::kPageFmt, unsigned(feedPage_ + 1), unsigned(pages));
  const char* title = page_->title.empty() ? (catIdx_ >= 0 ? cats_->at(uint8_t(catIdx_)).name : str::kCatTitle)
                                           : page_->str(page_->title);
  ui::drawHeader(g, title, pg);
  listBackdrop(g, size_t(n) - size_t(feedPage_) * kRows);
  if (n == 0) {
    ui::useUiFont(g, p.muted, p.bg);
    char why[96];
    if (page_->noDownload) snprintf(why, sizeof why, str::kCatNoDownloadFmt, unsigned(page_->noDownload));
    wrapLines(g, page_->noDownload ? why : str::kCatEmptyFeed, 12, kHeaderH + 12, 216, 3,
              int16_t(ui::uiLineHeight() + 2));
  }
  const int16_t lh = int16_t(ui::uiLineHeight());
  for (uint8_t r = 0; r < kRows; ++r) {
    const uint16_t i = uint16_t(feedPage_ * kRows + r);
    if (i >= n) break;
    const opds::Entry& e = page_->entries[i];
    const bool alt = (r & 1) != 0;
    const uint16_t fill = alt ? p.rowAlt : p.panel;
    const Rect rr = rowRect(r);
    ui::drawCard(g, rr, alt);
    const bool nav = e.kind() == opds::EntryKind::Navigation;
    if (nav) ui::drawFolderIcon(g, 10, rr.y + 6, fill);
    else ui::drawBookIcon(g, 10, rr.y + 6, fill);
    ui::useUiFont(g, nav ? p.collection : (e.kind() == opds::EntryKind::Book ? p.fg : p.muted), fill);
    const char* t = e.title.empty() ? str::kUntitled : page_->str(e.title);
    const bool two = !e.author.empty() && lh + 15 <= kRowH - 4;
    ui::drawClipped(g, t, 40, two ? rr.y : rr.y + (rr.h - lh) / 2, 190);
    if (two) {
      g.setFont(ui::uiFontSmall());
      g.setTextColor(p.muted, fill);
      ui::drawClipped(g, page_->str(e.author), 40, rr.y + lh - 3, 190);
    }
  }
  footerBar(g);
  Rect b[4];
  footer4(0b0110, b);
  const bool search = (catIdx_ >= 0 && cats_->at(uint8_t(catIdx_)).search[0]) ||
                      page_->searchKind != opds::SearchKind::None;
  const char* const labels[4] = {str::kBack, str::kPrevPage, str::kNextPage, str::kCatSearch};
  const bool on[4] = {true, feedPage_ > 0, feedPage_ + 1 < pages || !page_->nextHref.empty(), search};
  drawFooterButtons(g, b, labels, on, 4);
  ui::useUiFont(g);
}

void NetMode::drawDetails() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  ui::drawHeader(g, str::kCatBook);
  ui::drawBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)});
  const Rect card{6, 40, 228, 232};
  ui::drawCard(g, card);
  if (entry_ < 0 || entry_ >= page_->count) return;
  const opds::Entry& e = page_->entries[entry_];
  const int16_t lh = int16_t(ui::uiLineHeight() + 1);
  ui::useUiFont(g, p.fg, p.panel);
  int16_t y = wrapLines(g, e.title.empty() ? str::kUntitled : page_->str(e.title), 12, 46, 216, 3, lh);
  g.setFont(ui::uiFontSmall());
  g.setTextColor(p.muted, p.panel);
  if (!e.author.empty()) y = wrapLines(g, page_->str(e.author), 12, y + 2, 216, 2, 16);
  char line[48];
  if (e.acq.rank) {
    char sz[16] = "";
    if (e.acq.length) fmtSize(e.acq.length, sz, sizeof sz);
    const char* fmt = e.acq.format == opds::Format::Epub ? "EPUB" : "TXT";
    if (sz[0]) snprintf(line, sizeof line, str::kCatSizeFmt, fmt, sz);
    else strlcpy(line, fmt, sizeof line);
    if (!e.language.empty()) {
      strlcat(line, " · ", sizeof line);
      strlcat(line, page_->str(e.language), sizeof line);
    }
  } else {
    strlcpy(line, str::kCatNoDownload, sizeof line);
  }
  g.setTextColor(ui::accentText(), p.panel);
  y = wrapLines(g, line, 12, y + 4, 216, 2, 16);
  g.drawFastHLine(12, y + 3, 216, p.panelBorder);
  if (!e.summary.empty()) {
    g.setTextColor(p.fg, p.panel);
    const int16_t room = int16_t(card.y + card.h - 6 - (y + 8));
    if (room >= 16) wrapLines(g, page_->str(e.summary), 12, y + 8, 216, uint8_t(room / 16), 16);
  }
  footerBar(g);
  Rect b[2];
  footer(2, b);
  const char* const labels[2] = {str::kBack, str::kCatDownload};
  const bool on[2] = {true, e.acq.rank != 0};
  drawFooterButtons(g, b, labels, on, 2);
  ui::useUiFont(g);
}

void NetMode::drawDone() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  ui::drawHeader(g, str::kCatDoneTitle);
  ui::drawBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)});
  const Rect card{12, 60, 216, 140};
  ui::drawCard(g, card);
  char msg[200];
  snprintf(msg, sizeof msg, str::kCatDoneFmt, donePath_);
  ui::useUiFont(g, p.fg, p.panel);
  wrapLines(g, msg, card.x + 10, card.y + 12, card.w - 20, 5, int16_t(ui::uiLineHeight() + 2));
  footerBar(g);
  Rect b[2];
  footer(2, b);
  const char* const labels[2] = {str::kCatContinue, str::kCatReadNow};
  const bool on[2] = {true, true};
  drawFooterButtons(g, b, labels, on, 2);
  ui::useUiFont(g);
}

void NetMode::drawError() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  ui::drawHeader(g, str::kCatErrTitle);
  ui::drawBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)});
  const Rect card{12, 60, 216, 150};
  ui::drawCard(g, card);
  ui::useUiFont(g, p.fg, p.panel);
  const int16_t y = wrapLines(g, errorText(err_), card.x + 10, card.y + 12, card.w - 20, 5,
                              int16_t(ui::uiLineHeight() + 2));
  if (errHttp_ && errHttp_ != 200) {
    char line[24];
    snprintf(line, sizeof line, "HTTP %u", unsigned(errHttp_));
    g.setFont(ui::uiFontSmall());
    g.setTextColor(p.muted, p.panel);
    g.drawString(line, card.x + 10, y + 4);
  }
  footerBar(g);
  Rect b[2];
  footer(2, b);
  const char* const labels[2] = {str::kBack, str::kCatRetry};
  const bool on[2] = {true, retry_ != Retry::None};
  drawFooterButtons(g, b, labels, on, 2);
  ui::useUiFont(g);
}

void NetMode::drawReceive() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  header(str::kRecvTitle);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, p.bg);
  ui::useUiFont(g, p.muted, p.bg);
  g.setFont(ui::uiFontSmall());
  g.drawString(str::kRecvHintShort, 8, 40);
  char url[40];
  snprintf(url, sizeof url, "http://%s/", ip_);
  ui::useUiFont(g, ui::accentText(), p.bg);
  g.setTextDatum(lgfx::textdatum_t::top_center);
  // Código de acesso no endereço e no QR: sem ele o servidor recusa as rotas /api/*.
  strlcat(url, "?k=", sizeof url);
  strlcat(url, server_ ? server_->key() : "", sizeof url);
  if (g.textWidth(url) > kScreenW - 8) g.setFont(ui::uiFontSmall());  // IP longo: na fonte grande não cabe
  g.drawString(url, kScreenW / 2, 56);
  g.setFont(ui::uiFontSmall());
  g.setTextColor(p.fg, p.bg);
  char mdns[40];
  snprintf(mdns, sizeof mdns, "http://%s.local/?k=%s", recv::kMdnsHost, server_ ? server_->key() : "");
  g.drawString(mdns, kScreenW / 2, 78);
  g.setTextDatum(lgfx::textdatum_t::top_left);
  // QR do endereço por IP (o .local não resolve em todo celular). Módulos escuros sobre fundo branco sempre:
  // leitores de QR esperam o contraste padrão, qualquer que seja o tema.
  qr::QrCode code;
  if (code.encodeText(url, qr::Ecc::L)) {
    const int16_t n = int16_t(code.size() + 4);
    const int16_t px = int16_t(n * kQrScale);
    const int16_t x0 = int16_t((kScreenW - px) / 2), y0 = kQrTop;
    g.fillRect(x0, y0, px, px, TFT_WHITE);
    for (int y = 0; y < code.size(); ++y) {
      for (int x = 0; x < code.size(); ++x) {
        if (code.module(x, y)) {
          g.fillRect(int16_t(x0 + (x + 2) * kQrScale), int16_t(y0 + (y + 2) * kQrScale), kQrScale, kQrScale,
                     TFT_BLACK);
        }
      }
    }
  }
  drawReceiveStatus();
  footerBar(g);
  Rect b[1];
  footer(1, b);
  ui::drawButtonOn(g, b[0], str::kRecvDone, p.panel);
  ui::useUiFont(g);
}

void NetMode::drawReceiveStatus() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = ui::pal();
  const int16_t y0 = kRecvStatusY, h = int16_t(kScreenH - kFooterH - y0);
  g.fillRect(0, y0, kScreenW, h, p.bg);
  if (!server_ || !server_->running()) return;
  ui::useUiFont(g, p.fg, p.bg);
  g.setFont(ui::uiFontSmall());
  char line[96];
  if (server_->receiving()) {
    snprintf(line, sizeof line, str::kRecvReceivingFmt, server_->currentName());
    ui::drawClipped(g, line, 8, y0 + 2, 224);
    const Rect bar{8, int16_t(y0 + 22), 224, 10};
    g.drawRect(bar.x, bar.y, bar.w, bar.h, p.panelBorder);
    const uint32_t len = server_->currentLength();
    if (len) {
      const uint32_t w = uint32_t(uint64_t(bar.w - 2) * server_->currentBytes() / len);
      g.fillRect(bar.x + 1, bar.y + 1, int16_t(w), bar.h - 2, p.accent);
    }
  } else {
    g.setTextColor(p.muted, p.bg);
    g.drawString(str::kRecvWaiting, 8, y0 + 2);
  }
  // 58 px até o rodapé: a contagem divide a 2ª linha com a barra (só uma aparece) e o último envio vai na 3ª.
  if (!server_->receiving()) {
    g.setTextColor(p.fg, p.bg);
    snprintf(line, sizeof line, str::kRecvCountFmt, unsigned(server_->okCount()));
    if (server_->okCount() && server_->lastKBps()) {
      char sp[24];
      snprintf(sp, sizeof sp, "  (%lu KB/s)", (unsigned long)server_->lastKBps());
      strlcat(line, sp, sizeof line);
    }
    g.drawString(line, 8, y0 + 20);
  }
  if (server_->recentCount()) {
    const net::RecvServer::Recent& r = server_->recent(0);
    if (r.ok) {
      ui::drawClipped(g, r.name, 8, y0 + 38, 224);
    } else {
      snprintf(line, sizeof line, str::kRecvFailFmt, r.name, recvErrorText(r.error));
      g.setTextColor(ui::accentText(), p.bg);
      ui::drawClipped(g, line, 8, y0 + 38, 224);
    }
  }
  ui::useUiFont(g);
}

// ---- toques ---------------------------------------------------------------------------------------

void NetMode::onTap(int16_t x, int16_t y) {
  switch (view_) {
    case View::Status: {
      Rect b[1];
      footer(1, b);
      if (!b[0].contains(x, y)) return;
      if (session_.phase() == netmode::Phase::Online) {  // reconectando depois de cair
        leave(Exit::Leave);
        return;
      }
      if (scanRunning_) {
        // A busca assíncrona termina sozinha; o resultado é ignorado (a sessão sai de Scanning).
        scanRunning_ = false;
      }
      session_.cancel();
      lost_ = false;
      if (session_.phase() == netmode::Phase::Leaving) {
        leave(Exit::Leave);
        return;
      }
      listPage_ = 0;
      view_ = View::Networks;
      draw();
      return;
    }
    case View::Networks: tapNetworks(x, y); return;
    case View::Saved: tapSaved(x, y); return;
    case View::Password: tapKeyboard(x, y, true); return;
    case View::Search: tapKeyboard(x, y, false); return;
    case View::Hub: tapHub(x, y); return;
    case View::Catalogs: tapCatalogs(x, y); return;
    case View::Feed: tapFeed(x, y); return;
    case View::Details: tapDetails(x, y); return;
    case View::Done: tapDone(x, y); return;
    case View::Error: tapError(x, y); return;
    case View::Receive: tapReceive(x, y); return;
  }
}

void NetMode::tapNetworks(int16_t x, int16_t y) {
  Rect b[4];
  footer4(0b0100, b);
  if (b[0].contains(x, y)) {
    leave(Exit::Leave);
    return;
  }
  if (b[1].contains(x, y)) {
    if (creds_.count() == 0) return;
    back_ = View::Networks;
    view_ = View::Saved;
    draw();
    return;
  }
  const uint8_t banner = session_.lastFail() != netmode::ConnectFail::None && session_.failedSsid()[0] ? 1 : 0;
  const uint8_t rows = uint8_t(kRows - banner);
  if (b[2].contains(x, y)) {
    const uint8_t pages = scanN_ ? uint8_t((scanN_ + rows - 1) / rows) : 1;
    if (pages > 1) {
      listPage_ = uint8_t((listPage_ + 1) % pages);
      draw();
    }
    return;
  }
  if (b[3].contains(x, y)) {
    if (session_.phase() == netmode::Phase::Online) session_.changeNetwork();
    else session_.rescan();
    scanRunning_ = false;
    view_ = View::Status;
    draw();
    return;
  }
  const int r = rowAt(y);
  if (r < banner) return;
  const size_t i = size_t(listPage_) * rows + size_t(r - banner);
  if (i >= scanN_) return;
  if (session_.phase() != netmode::Phase::Choosing) return;
  session_.choose(scan_[i], creds_);
  if (session_.phase() == netmode::Phase::Connecting) {
    connectNow();
  } else if (session_.phase() == netmode::Phase::Password) {
    kb_.reset("", netmode::kMaxPass - 1);  // WPA: até 63 caracteres
    showPass_ = false;
    view_ = View::Password;
    draw();
  }
}

void NetMode::tapSaved(int16_t x, int16_t y) {
  Rect b[1];
  footer(1, b);
  if (b[0].contains(x, y)) {
    view_ = back_;
    draw();
    return;
  }
  const int r = rowAt(y);
  if (r < 0 || r >= creds_.count() || !forgetRect(uint8_t(r)).contains(x, y)) return;
  if (forgetMs_ && millis() - forgetMs_ < 300) return;  // 2º toque rápido apagaria a rede que subiu na lista
  forgetMs_ = millis();
  char ssid[netmode::kMaxSsid + 1];
  strlcpy(ssid, creds_.at(uint8_t(r)).ssid, sizeof ssid);
  creds_.forget(ssid);
  hal::WifiHal::storeSaved(creds_);
  log_i("wifi: rede esquecida \"%s\"", ssid);
  draw();
}

void NetMode::tapKeyboard(int16_t x, int16_t y, bool password) {
  if (password && kShowBtn.contains(x, y)) {
    showPass_ = !showPass_;
    drawPassword(false);
    return;
  }
  const kbd::ShiftState before = kb_.shift();
  switch (kb_.tap(x, y)) {
    case kbd::Action::None:
    case kbd::Action::Full: return;
    case kbd::Action::Typed:
    case kbd::Action::Deleted:
      if (password) drawPassword(false);
      else drawSearch(false);
      if (kb_.shift() != before) ui::drawKeyboard(ctx_.display.gfx(), kb_);  // o Shift "uma vez" soltou
      return;
    case kbd::Action::Redraw: ui::drawKeyboard(ctx_.display.gfx(), kb_); return;
    case kbd::Action::Cancel:
      kb_.reset("");
      if (password) {
        session_.cancel();
        listPage_ = 0;
        view_ = View::Networks;
      } else {
        view_ = View::Feed;
      }
      draw();
      return;
    case kbd::Action::Ok:
      if (password) {
        session_.password(kb_.text());
        kb_.reset("");
        connectNow();
      } else {
        char terms[kSearchMax + 1];
        strlcpy(terms, kb_.text(), sizeof terms);
        kb_.reset("");
        runSearch(terms);
      }
      return;
  }
}

void NetMode::tapHub(int16_t x, int16_t y) {
  Rect b[2];
  footer(2, b);
  if (b[0].contains(x, y)) {
    leave(Exit::Leave);
  } else if (b[1].contains(x, y)) {
    if (creds_.count() == 0) return;
    back_ = View::Hub;
    view_ = View::Saved;
    draw();
  } else if (kHubCatalogs.contains(x, y)) {
    enterCatalogs();
  } else if (kHubReceive.contains(x, y)) {
    enterReceive();
  } else if (kHubChange.contains(x, y)) {
    if (server_) server_->end();
    session_.changeNetwork();
    scanRunning_ = false;
    view_ = View::Status;
    draw();
  }
}

void NetMode::tapCatalogs(int16_t x, int16_t y) {
  Rect b[4];
  footer4(0b0110, b);
  const uint8_t n = cats_->count();
  const uint8_t pages = n ? uint8_t((n + kRows - 1) / kRows) : 1;
  if (b[0].contains(x, y)) {
    leave(Exit::Leave);
    return;
  }
  if (b[1].contains(x, y)) {
    if (listPage_ > 0) {
      --listPage_;
      draw();
    }
    return;
  }
  if (b[2].contains(x, y)) {
    if (listPage_ + 1 < pages) {
      ++listPage_;
      draw();
    }
    return;
  }
  if (b[3].contains(x, y)) {
    view_ = View::Hub;
    draw();
    return;
  }
  const int r = rowAt(y);
  if (r < 0) return;
  const uint8_t i = uint8_t(listPage_ * kRows + r);
  if (i >= n) return;
  catIdx_ = int8_t(i);
  stack_->clear();
  page_->clear();
  feedPage_ = 0;
  openFeed(cats_->at(i).url, FeedMode::Push);
}

void NetMode::tapFeed(int16_t x, int16_t y) {
  Rect b[4];
  footer4(0b0110, b);
  const uint8_t n = page_->count;
  const uint8_t pages = n ? uint8_t((n + kRows - 1) / kRows) : 1;
  if (b[0].contains(x, y)) {
    goBack();
    return;
  }
  if (b[1].contains(x, y)) {
    if (feedPage_ > 0) {
      --feedPage_;
      stack_->setTopPage(feedPage_);
      draw();
    }
    return;
  }
  if (b[2].contains(x, y)) {
    if (feedPage_ + 1 < pages) {
      ++feedPage_;
      stack_->setTopPage(feedPage_);
      draw();
    } else if (!page_->nextHref.empty()) {
      char* next = scratch_;
      if (net::resolveLink(stack_->top(), page_->str(page_->nextHref), next, net::kMaxUrl) == Status::Ok) {
        openFeed(next, FeedMode::Push);
      }
    }
    return;
  }
  if (b[3].contains(x, y)) {
    startSearch();
    return;
  }
  const int r = rowAt(y);
  if (r < 0) return;
  const uint16_t i = uint16_t(feedPage_ * kRows + r);
  if (i >= n) return;
  const opds::Entry& e = page_->entries[i];
  switch (e.kind()) {
    case opds::EntryKind::Book:
      entry_ = int8_t(i);
      view_ = View::Details;
      draw();
      return;
    case opds::EntryKind::Navigation: {
      char* next = scratch_;
      if (net::resolveLink(stack_->top(), page_->str(e.navHref), next, net::kMaxUrl) == Status::Ok) {
        openFeed(next, FeedMode::Push);
      }
      return;
    }
    case opds::EntryKind::Other: return;
  }
}

void NetMode::tapDetails(int16_t x, int16_t y) {
  Rect b[2];
  footer(2, b);
  if (b[0].contains(x, y)) {
    view_ = View::Feed;
    draw();
  } else if (b[1].contains(x, y) && entry_ >= 0 && page_->entries[entry_].acq.rank) {
    startDownload();
  }
}

void NetMode::tapDone(int16_t x, int16_t y) {
  Rect b[2];
  footer(2, b);
  if (b[0].contains(x, y)) {
    view_ = View::Details;
    draw();
  } else if (b[1].contains(x, y)) {
    leave(Exit::ReadBook);
  }
}

void NetMode::tapError(int16_t x, int16_t y) {
  Rect b[2];
  footer(2, b);
  if (b[0].contains(x, y)) {
    // A página do feed foi substituída se a resposta com erro já tinha começado (200): recarrega a do topo.
    if (back_ == View::Feed && (pageDirty_ || page_->count == 0)) {
      if (stack_->empty()) {
        view_ = View::Catalogs;
        draw();
      } else {
        reloadTop();
      }
      return;
    }
    view_ = back_;
    draw();
    return;
  }
  if (!b[1].contains(x, y)) return;
  switch (retry_) {
    case Retry::None: return;
    case Retry::Feed:
      strlcpy(scratch_, target_, net::kMaxUrl);
      openFeed(scratch_, back_ == View::Catalogs && !stack_->empty() ? FeedMode::Reload : FeedMode::Push);
      return;
    case Retry::Download: startDownload(); return;
    case Retry::Search: startSearch(); return;
  }
}

void NetMode::tapReceive(int16_t x, int16_t y) {
  Rect b[1];
  footer(1, b);
  if (b[0].contains(x, y)) leave(Exit::Leave);
}

// ---- catálogos ------------------------------------------------------------------------------------

void NetMode::enterCatalogs() {
  const Status w = catalog::writeDefaultCatalogs(ctx_.sd);  // deixa o arquivo editável no cartão
  if (w == Status::IoError) log_w("catalogos: nao gravou o arquivo padrao");
  const Status st = catalog::loadCatalogs(ctx_.sd, *cats_);
  log_i("catalogos: %u (status=%u padrao=%d ignoradas=%u)", unsigned(cats_->count()), unsigned(st),
        int(cats_->usingDefaults()), unsigned(cats_->skipped()));
  listPage_ = 0;
  view_ = View::Catalogs;
  draw();
}

bool NetMode::cancelCheck(void* self) {
  auto* m = static_cast<NetMode*>(self);
  return m->cancel_ || m->cancelTouched();
}

bool NetMode::cancelTouched() {
  if (watching_) {
    if (cancelHit_) cancel_ = true;
    return cancel_;
  }
  if (!ctx_.touch.pressed()) return false;
  int16_t x = 0, y = 0;
  if (!ctx_.touch.read(x, y)) return false;
  Rect b[1];
  footer(1, b);
  if (b[0].contains(x, y)) cancel_ = true;
  return cancel_;
}

void NetMode::startCancelWatch() {
  cancel_ = false;
  cancelHit_ = false;
  if (!watch_) return;
  watching_ = true;
  if (esp_timer_start_periodic(watch_, 10 * 1000) != ESP_OK) watching_ = false;  // fica a leitura no laço
}

void NetMode::stopCancelWatch() {
  if (!watching_) return;
  watching_ = false;  // antes do stop: um disparo já na fila vê isto e não lê o toque
  esp_timer_stop(watch_);
  while (inWatch_) delay(1);  // uma leitura em curso termina antes de o laço voltar a ler o toque
  if (cancelHit_) cancel_ = true;
}

// Tarefa do esp_timer. Só lê as coordenadas com o dedo na tela (PENIRQ baixo): ~1 ms de SPI por software.
void NetMode::watchTouch(void* self) {
  auto* m = static_cast<NetMode*>(self);
  m->inWatch_ = true;
  if (m->watching_ && !m->cancelHit_ && m->ctx_.touch.pressed()) {
    int16_t x = 0, y = 0;
    Rect b[1];
    footer(1, b);
    if (m->ctx_.touch.read(x, y) && b[0].contains(x, y)) m->cancelHit_ = true;
  }
  m->inWatch_ = false;
}

void NetMode::waitRelease() {
  stopCancelWatch();
  const uint32_t t0 = millis();
  while (ctx_.touch.pressed() && millis() - t0 < 3000) delay(10);
  swallow_ = true;
}

net::FetchResult NetMode::fetchFeed(char* url, bool cancellable) {
  static bool s_marked = false;
  if (!s_marked) {
    s_marked = true;
    ctx_.heap.mark("H8");  // antes do 1º TLS
  }
  opds::FeedSink sink(*parser_, opds2_);
  net::FetchOptions o;
  o.version = version_;
  o.accept = kAcceptFeed;
  o.cancel = cancellable ? &NetMode::cancelCheck : nullptr;
  o.ctx = this;
  o.maxBody = kMaxFeedBody;
  net::FetchResult r = net::fetch(*transport_, url, net::kMaxUrl, *http_, sink, buf_, kBuf, o);
  if (r.httpStatus == 200) pageDirty_ = true;  // o FeedSink já limpou o page_ (fica até o openFeed dar certo)
  const net::TlsHeap& h = transport_->heap();
  log_i("feed: status=%u http=%u bytes=%lu tls_min=%lu big_antes=%lu", unsigned(r.status), unsigned(r.httpStatus),
        (unsigned long)r.bodyBytes, (unsigned long)h.minDuring, (unsigned long)h.bigBefore);
  if (r.status == Status::Ok) {
    const Status fs = sink.finish();
    if (fs != Status::Ok && !(fs == Status::Truncated && page_->count > 0)) {
      r.status = fs == Status::Empty ? Status::Corrupt : fs;
      if (r.net == net::NetError::None) r.net = sink.error() != net::NetError::None ? sink.error() : net::NetError::Protocol;
    }
  } else if (r.net == net::NetError::None && sink.error() != net::NetError::None) {
    r.net = sink.error();
  }
  activity_ = true;
  return r;
}

bool NetMode::openFeed(const char* url, FeedMode mode) {
  if (url != target_) strlcpy(target_, url, net::kMaxUrl);  // url pode estar no scratch_ ou na pilha de URLs
  strlcpy(url_, target_, net::kMaxUrl);
  // Vista para onde voltar se cancelar/falhar (a busca e o erro voltam ao que havia antes deles).
  View from = view_ == View::Search ? View::Feed : (view_ == View::Error ? back_ : view_);
  if (from == View::Feed && page_->count == 0) from = View::Catalogs;
  drawBusy(catIdx_ >= 0 ? cats_->at(uint8_t(catIdx_)).name : str::kCatTitle, str::kCatLoading, true);
  startCancelWatch();
  const net::FetchResult r = fetchFeed(url_, true);
  waitRelease();  // toque que ficou na tela durante o fetch não vira toque na vista seguinte
  if (cancel_ || r.cancelled) {
    cancel_ = false;
    if (pageDirty_ && mode == FeedMode::Push && !stack_->empty()) {
      reloadTop();  // a página já tinha começado a ser trocada
      return false;
    }
    if (pageDirty_ || stack_->empty() || mode == FeedMode::Reload) {
      if (mode == FeedMode::Reload) stack_->clear();
      view_ = stack_->empty() ? View::Catalogs : from;
    } else {
      view_ = from;
    }
    draw();
    return false;
  }
  const netmode::ErrorKind k = r.status == Status::Ok ? netmode::ErrorKind::None
                                                      : netmode::classify(r, net::NetError::None, wifi_.connected());
  if (k != netmode::ErrorKind::None) {
    View back = from == View::Feed || from == View::Details ? View::Feed : View::Catalogs;
    if (mode == FeedMode::Reload) back = View::Catalogs;
    showError(k == netmode::ErrorKind::None ? netmode::ErrorKind::BadContent : k, r.httpStatus, back, Retry::Feed);
    return false;
  }
  pageDirty_ = false;
  if (mode == FeedMode::Push) {
    if (!stack_->empty()) stack_->setTopPage(feedPage_);
    stack_->push(url_, 0);
    feedPage_ = 0;
  } else {
    feedPage_ = stack_->topPage();
  }
  entry_ = -1;
  view_ = View::Feed;
  draw();
  return true;
}

void NetMode::reloadTop() {
  strlcpy(scratch_, stack_->top(), net::kMaxUrl);
  openFeed(scratch_, FeedMode::Reload);
}

void NetMode::goBack() {
  stack_->pop();
  if (stack_->empty()) {
    page_->clear();
    view_ = View::Catalogs;
    draw();
    return;
  }
  reloadTop();
}

void NetMode::startSearch() {
  const bool own = catIdx_ >= 0 && cats_->at(uint8_t(catIdx_)).search[0];
  if (!own && page_->searchKind == opds::SearchKind::None) return;
  kb_.reset("", kSearchMax);
  view_ = View::Search;
  draw();
}

void NetMode::runSearch(const char* terms) {
  // scratch_: [0] modelo, [1] base, [2] expandido, [3] URL final (o openFeed copia antes de usar o scratch_).
  char* tmpl = scratch_;
  char* base = scratch_ + net::kMaxUrl;
  char* expanded = scratch_ + 2 * net::kMaxUrl;
  char* full = scratch_ + 3 * net::kMaxUrl;
  tmpl[0] = '\0';
  strlcpy(base, stack_->top(), net::kMaxUrl);
  if (catIdx_ >= 0 && cats_->at(uint8_t(catIdx_)).search[0]) {
    // Modelo do catalogs.txt (o OSD do Gutenberg responde 404): absoluto, vale direto.
    strlcpy(tmpl, cats_->at(uint8_t(catIdx_)).search, net::kMaxUrl);
  } else if (page_->searchKind == opds::SearchKind::Template) {
    strlcpy(tmpl, page_->str(page_->searchHref), net::kMaxUrl);
  } else if (page_->searchKind == opds::SearchKind::Description) {
    if (net::resolveLink(stack_->top(), page_->str(page_->searchHref), url_, net::kMaxUrl) != Status::Ok) {
      showError(netmode::ErrorKind::BadUrl, 0, View::Feed, Retry::None);
      return;
    }
  }
  // Documento OpenSearch: o modelo vem dele (guardado da busca anterior, se for o mesmo documento).
  const bool fromOsd = !tmpl[0] && page_->searchKind == opds::SearchKind::Description;
  if (fromOsd && osdTmpl_[0] && strcmp(url_, osdUrl_) == 0) {
    strlcpy(tmpl, osdTmpl_, net::kMaxUrl);
    strlcpy(base, osdUrl_, net::kMaxUrl);
  } else if (fromOsd) {
    strlcpy(osdUrl_, url_, net::kMaxUrl);
    osdTmpl_[0] = '\0';
    auto* osd = new (std::nothrow) opds::OpenSearchParser();
    if (!osd) {
      showError(netmode::ErrorKind::TooLarge, 0, View::Feed, Retry::None);
      return;
    }
    drawBusy(str::kCatSearch, str::kCatLoading, true);
    startCancelWatch();
    OsdSink sink(*osd);
    net::FetchOptions o;
    o.version = version_;
    o.accept = kAcceptOsd;
    o.cancel = &NetMode::cancelCheck;
    o.ctx = this;
    o.maxBody = kMaxFeedBody;
    const net::FetchResult r = net::fetch(*transport_, url_, net::kMaxUrl, *http_, sink, buf_, kBuf, o);
    waitRelease();
    Status fs = r.status == Status::Ok ? osd->finish() : r.status;
    if (fs == Status::Ok) {
      strlcpy(tmpl, osd->urlTemplate(), net::kMaxUrl);
      strlcpy(base, url_, net::kMaxUrl);  // o modelo pode ser relativo ao OSD
      // shortcut: só guarda sem redirecionamento (a base seria a URL final, não a pedida); com redirect o OSD
      // é baixado a cada busca. Guardar também a URL final se algum catálogo redirecionar o OSD.
      if (!r.redirects) strlcpy(osdTmpl_, tmpl, net::kMaxUrl);
    }
    delete osd;
    if (cancel_ || r.cancelled) {
      cancel_ = false;
      view_ = View::Feed;
      draw();
      return;
    }
    if (fs != Status::Ok) {
      netmode::ErrorKind k = netmode::classify(r, sink.error, wifi_.connected());
      if (k == netmode::ErrorKind::None) k = netmode::ErrorKind::BadContent;
      showError(k, r.httpStatus, View::Feed, Retry::Search);
      return;
    }
  }
  const Status es = opds::expandSearchTemplate(tmpl, terms, expanded, net::kMaxUrl);
  if (es == Status::Empty) {
    view_ = View::Feed;
    draw();
    return;
  }
  if (es != Status::Ok || net::resolveLink(base, expanded, full, net::kMaxUrl) != Status::Ok) {
    showError(netmode::ErrorKind::BadUrl, 0, View::Feed, Retry::None);
    return;
  }
  openFeed(full, FeedMode::Push);
}

bool NetMode::downloadProgress(uint32_t done, uint32_t total, void* self) {
  auto* m = static_cast<NetMode*>(self);
  m->dlDone_ = done;
  if (total) m->dlTotal_ = total;
  m->activity_ = true;
  const uint32_t now = millis();
  if (now - m->lastProgressMs_ >= 200 || (total && done >= total)) {
    m->lastProgressMs_ = now;
    m->drawProgress(done, m->dlTotal_);
  }
  return !cancelCheck(self);
}

void NetMode::startDownload() {
  if (entry_ < 0 || entry_ >= page_->count) return;
  const opds::Entry& e = page_->entries[entry_];
  if (!e.acq.rank) return;
  if (net::resolveLink(stack_->top(), page_->str(e.acq.href), url_, net::kMaxUrl) != Status::Ok) {
    showError(netmode::ErrorKind::BadUrl, 0, View::Details, Retry::None);
    return;
  }
  const bool epub = e.acq.format == opds::Format::Epub;
  const char* title = e.title.empty() ? "" : page_->str(e.title);
  if (catalog::makeDownloadPath(ctx_.sd, catalog::kDefaultCollection, title, epub ? ".epub" : ".txt", donePath_,
                                sizeof donePath_) != Status::Ok) {
    showError(netmode::ErrorKind::CardFull, 0, View::Details, Retry::Download);
    return;
  }
  const uint64_t total = ctx_.sd.totalBytes(), used = ctx_.sd.usedBytes();
  const uint64_t freeB = total > used ? total - used : 1;
  net::DownloadOptions o;
  o.freeBytes = freeB > 0xFFFFFFFFull ? 0xFFFFFFFFu : uint32_t(freeB);
  o.requireZip = epub;
  o.onProgress = &NetMode::downloadProgress;
  o.ctx = this;
  dlDone_ = 0;
  dlTotal_ = e.acq.length;
  lastProgressMs_ = 0;
  drawBusy(str::kCatDownloading, title[0] ? title : str::kUntitled, true, 2);  // a 3ª linha cairia na barra
  drawProgress(0, dlTotal_);
  startCancelWatch();
  net::DownloadSink sink(ctx_.sd, donePath_, o);
  net::FetchOptions fo;
  fo.version = version_;
  fo.accept = kAcceptBook;
  fo.cancel = &NetMode::cancelCheck;
  fo.ctx = this;
  const uint32_t t0 = millis();
  net::FetchResult r = net::fetch(*transport_, url_, net::kMaxUrl, *http_, sink, buf_, kBuf, fo);
  waitRelease();
  netmode::ErrorKind k = netmode::ErrorKind::None;
  if (r.status == Status::Ok && !cancel_) {
    const Status cs = sink.commit();
    if (cs != Status::Ok) {  // o motivo real (EPUB que não é ZIP, cortado, cartão) vem do erro do sink
      r.status = cs;
      k = netmode::classify(r, sink.error(), wifi_.connected());
      if (k == netmode::ErrorKind::None) k = netmode::ErrorKind::Incomplete;
    }
  } else {
    sink.abort();
    k = netmode::classify(r, sink.error(), wifi_.connected());
    if (k == netmode::ErrorKind::None) k = netmode::ErrorKind::Incomplete;
  }
  const uint32_t ms = millis() - t0;
  log_i("download: status=%u http=%u bytes=%lu ms=%lu heap_min=%lu erro=%s destino=\"%s\"", unsigned(r.status),
        unsigned(r.httpStatus), (unsigned long)sink.written(), (unsigned long)ms,
        (unsigned long)transport_->heap().minDuring, netmode::errorCode(k), donePath_);
  activity_ = true;
  if (cancel_ || r.cancelled) {
    cancel_ = false;
    view_ = View::Details;
    draw();
    return;
  }
  if (k != netmode::ErrorKind::None) {
    showError(k, r.httpStatus, View::Details, Retry::Download);
    return;
  }
  view_ = View::Done;
  draw();
}

void NetMode::showError(netmode::ErrorKind k, uint16_t http, View back, Retry retry) {
  err_ = k;
  errHttp_ = http;
  back_ = back;
  retry_ = retry;
  view_ = View::Error;
  log_w("rede: erro=%s http=%u", netmode::errorCode(k), unsigned(http));
  draw();
}

const char* NetMode::errorText(netmode::ErrorKind k) const {
  using netmode::ErrorKind;
  switch (k) {
    case ErrorKind::None: return str::kRecvServerFail;  // único erro sem ErrorKind (servidor de envio)
    case ErrorKind::NoWifi: return str::kErrNetNoWifi;
    case ErrorKind::Dns: return str::kErrNetDns;
    case ErrorKind::Connect: return str::kErrNetConnect;
    case ErrorKind::Tls: return str::kErrNetTls;
    case ErrorKind::Timeout: return str::kErrNetTimeout;
    case ErrorKind::NotFound: return str::kErrNetNotFound;
    case ErrorKind::Denied: return str::kErrNetDenied;
    case ErrorKind::ClientError: return str::kErrNetClient;
    case ErrorKind::ServerError: return str::kErrNetServer;
    case ErrorKind::BadUrl: return str::kErrNetBadUrl;
    case ErrorKind::Redirect: return str::kErrNetRedirect;
    case ErrorKind::BadContent: return str::kErrNetContent;
    case ErrorKind::TooLarge: return str::kErrNetTooLarge;
    case ErrorKind::CardFull: return str::kErrNetCardFull;
    case ErrorKind::Incomplete: return str::kErrNetIncomplete;
    case ErrorKind::Cancelled: return str::kErrNetCancelled;
  }
  return str::kErrNetConnect;
}

// ---- receber --------------------------------------------------------------------------------------

void NetMode::enterReceive() {
  if (!server_) server_ = new (std::nothrow) net::RecvServer(ctx_.sd);
  wifi_.ipString(ip_, sizeof ip_);
  char key[recv::kKeyLen + 1];  // código novo a cada abertura da tela (no endereço e no QR)
  snprintf(key, sizeof key, "%04u", unsigned(esp_random() % 10000u));
  if (!server_ || !server_->begin(ip_, version_, key)) {
    showError(netmode::ErrorKind::None, 0, View::Hub, Retry::None);
    return;
  }
  wifi_.startMdns();
  ctx_.heap.mark("H9");  // servidor de envio no ar
  lastServerDrawMs_ = 0;
  view_ = View::Receive;
  draw();
}

// ---- console --------------------------------------------------------------------------------------

const char* NetMode::viewName() const {
  switch (view_) {
    case View::Status: return "rede_status";
    case View::Networks: return "rede_redes";
    case View::Saved: return "rede_salvas";
    case View::Password: return "rede_senha";
    case View::Hub: return "rede_painel";
    case View::Catalogs: return "rede_catalogos";
    case View::Feed: return "rede_feed";
    case View::Details: return "rede_detalhes";
    case View::Done: return "rede_baixado";
    case View::Error: return "rede_erro";
    case View::Search: return "rede_busca";
    case View::Receive: return "rede_receber";
  }
  return "rede";
}

void NetMode::cmdScan() {
  consoleScan_ = true;
  if (session_.phase() == netmode::Phase::Scanning) {
    Serial.println("WIFI busca ok (em andamento)");
    return;
  }
  if (!scanRunning_) scanRunning_ = wifi_.startScan();
  Serial.printf("WIFI busca %s\n", scanRunning_ ? "ok" : "erro=nao_iniciou");
  if (!scanRunning_) consoleScan_ = false;
}

void NetMode::cmdStatus() {
  char clock[8];
  if (!hal::wallclock::hhmm(clock, sizeof clock)) strlcpy(clock, "-", sizeof clock);
  Serial.printf("WIFI estado=%s ip=%s rssi=%d hora=%s salvas=%u tela=%s", phaseName(session_.phase()),
                ip_[0] ? ip_ : "-", int(wifi_.rssi()), clock, unsigned(creds_.count()), viewName());
  printQuoted("ssid", wifi_.connected() ? wifi_.ssid() : "");
  if (server_ && server_->running()) {
    Serial.printf(" servidor=http://%s/?k=%s recebidos=%u falhas=%u", ip_, server_->key(),
                  unsigned(server_->okCount()), unsigned(server_->failCount()));
  }
  Serial.println();
}

void NetMode::cmdJoin(const char* ssid, const char* pass) {
  scanRunning_ = false;
  consoleJoin_ = true;
  session_.join(ssid, pass);
  Serial.printf("WIFI conectando senha=%s", pass && *pass ? "sim" : "nao");  // nunca o valor
  printQuoted("ssid", ssid);
  Serial.println();
  connectNow();
}

void NetMode::cmdForget(const char* ssid) {
  const bool ok = creds_.forget(ssid);
  if (ok) hal::WifiHal::storeSaved(creds_);
  Serial.printf("WIFI %s salvas=%u", ok ? "esquecida" : "erro=nao_salva", unsigned(creds_.count()));
  printQuoted("ssid", ssid);
  Serial.println();
  if (view_ == View::Saved || view_ == View::Networks) draw();
}

void NetMode::cmdGet(const char* url) {
  if (session_.phase() != netmode::Phase::Online) {
    Serial.println("NET erro=sem_wifi (wifi join <ssid> <senha> ou entre em Catalogos)");
    return;
  }
  strlcpy(url_, url, net::kMaxUrl);
  CountSink sink;
  net::FetchOptions o;
  o.version = version_;
  o.accept = "*/*";
  const uint32_t t0 = millis();
  const net::FetchResult r = net::fetch(*transport_, url_, net::kMaxUrl, *http_, sink, buf_, kBuf, o);
  const uint32_t ms = millis() - t0;
  const net::TlsHeap& h = transport_->heap();
  const netmode::ErrorKind k = netmode::classify(r, net::NetError::None, wifi_.connected());
  // pilha_min: o menor espaço livre que a pilha do laço já teve (bytes); o handshake TLS roda nela.
  Serial.printf("NET status=%u http=%u bytes=%lu ms=%lu redirs=%u erro=%s heap_antes=%lu big_antes=%lu "
                "heap_min_tls=%lu heap_min_global=%lu tls_erro=%ld pilha_min=%u",
                unsigned(r.status), unsigned(r.httpStatus), (unsigned long)sink.bytes, (unsigned long)ms,
                unsigned(r.redirects), netmode::errorCode(k), (unsigned long)h.freeBefore, (unsigned long)h.bigBefore,
                (unsigned long)h.minDuring, (unsigned long)h.minGlobal, long(h.tlsError),
                unsigned(uxTaskGetStackHighWaterMark(nullptr)));
  printQuoted("url_final", url_);
  Serial.println();
  activity_ = true;
}

void NetMode::cmdOpds(const char* url, uint16_t n) {
  if (session_.phase() != netmode::Phase::Online) {
    Serial.println("OPDS erro=sem_wifi (wifi join <ssid> <senha> ou entre em Catalogos)");
    return;
  }
  strlcpy(url_, url, net::kMaxUrl);
  const uint32_t t0 = millis();
  const net::FetchResult r = fetchFeed(url_, false);
  const uint32_t ms = millis() - t0;
  const netmode::ErrorKind k = r.status == Status::Ok ? netmode::ErrorKind::None
                                                      : netmode::classify(r, net::NetError::None, wifi_.connected());
  const net::TlsHeap& h = transport_->heap();
  Serial.printf("OPDS status=%u http=%u bytes=%lu ms=%lu erro=%s entradas=%u descartadas=%u arena=%u proxima=%d "
                "busca=%u heap_min_tls=%lu",
                unsigned(r.status), unsigned(r.httpStatus), (unsigned long)r.bodyBytes, (unsigned long)ms,
                netmode::errorCode(k), unsigned(page_->count), unsigned(page_->dropped),
                unsigned(page_->arenaUsed()), int(!page_->nextHref.empty()), unsigned(page_->searchKind),
                (unsigned long)h.minDuring);
  printQuoted("titulo", page_->str(page_->title));
  Serial.println();
  for (uint16_t i = 0; i < page_->count && i < n; ++i) {
    const opds::Entry& e = page_->entries[i];
    const char* kind = e.kind() == opds::EntryKind::Book ? "livro"
                       : e.kind() == opds::EntryKind::Navigation ? "navegacao" : "outro";
    Serial.printf("OPDS i=%u tipo=%s formato=%s tamanho=%lu", unsigned(i), kind,
                  e.acq.format == opds::Format::Epub ? "epub" : e.acq.format == opds::Format::Txt ? "txt" : "-",
                  (unsigned long)e.acq.length);
    printQuoted("titulo", page_->str(e.title));
    printQuoted("autor", page_->str(e.author));
    Serial.println();
  }
  // A página do console substituiu a da tela: o feed na tela volta ao topo da pilha quando for redesenhado.
  if (view_ == View::Feed || view_ == View::Details) {
    if (stack_->empty()) {
      view_ = View::Catalogs;
      draw();
    } else {
      reloadTop();
    }
  }
  activity_ = true;
}

void NetMode::cmdReceive() {
  if (session_.phase() == netmode::Phase::Online) {
    enterReceive();
    Serial.printf("RECV %s url=http://%s/?k=%s\n", server_ && server_->running() ? "ok" : "erro=servidor", ip_,
                  server_ ? server_->key() : "");
  } else {
    // Ainda conectando: o alvo vira "Receber" e o servidor sobe quando a rede vier.
    session_.setTarget(netmode::Target::Receive);
    Serial.println("RECV ok (aguardando o Wi-Fi)");
  }
}

}  // namespace cyd::app
