// Telas da Rede (fase 3, issue #7, ADR-0009): Wi-Fi configurado na tela, catálogos OPDS com download e o
// servidor "Receber livros por Wi-Fi". Só existe no firmware Rede (env cyd2usb_net): o NetApp cria o NetMode no
// boot (sem leitor na imagem; ícones do tema, 2ª faixa e SD com menos arquivos já liberados) e a saída troca
// de firmware com esp_restart. Por isso nada daqui é liberado com cuidado para "voltar": tudo é alocado no heap
// ao abrir e o reinício devolve o heap inteiro.
//
// Uma tela só, com vistas internas (View). Operações longas (feed,
// download) bloqueiam o laço, com progresso na tela e "Cancelar" vigiado por um timer durante a transferência.
#pragma once
#include <esp_timer.h>
#include <stdint.h>

#include <atomic>

#include "catalog/Catalogs.h"
#include "hal/WifiHal.h"
#include "keyboard/Keyboard.h"
#include "net/Fetch.h"
#include "net/NetTransport.h"
#include "net/RecvServer.h"
#include "netmode/Credentials.h"
#include "netmode/Errors.h"
#include "netmode/Session.h"
#include "netmode/UrlStack.h"
#include "opds/Feed.h"
#include "opds/FeedParser.h"
#include "ui/UiContext.h"

namespace cyd::app {

class NetMode {
 public:
  enum class Exit : uint8_t { None, Leave, ReadBook };
  enum class View : uint8_t {
    Status, Networks, Saved, Password, Hub, Catalogs, Feed, Details, Done, Error, Search, Receive
  };

  NetMode(ui::UiContext& ctx, const char* version);
  ~NetMode();

  // Aloca as estruturas, liga o Wi-Fi e começa a busca. nullptr = ok; senão o motivo (str::kNetNoMemory ou
  // str::kNetWifiFail), sem desenhar: o NetApp mostra a mensagem e apaga o NetMode.
  const char* begin(netmode::Target t);
  void tick(uint32_t nowMs);
  void onTap(int16_t x, int16_t y);
  void draw();  // vista atual inteira (também na captura "shot")
  void shutdown();  // desliga o servidor e o rádio (antes do sono/reinício)

  bool busy() const;  // há transferência/servidor ativo: laço rápido
  bool takeActivity() {
    const bool a = activity_;
    activity_ = false;
    return a;
  }
  bool takeSwallow() {
    const bool s = swallow_;
    swallow_ = false;
    return s;
  }
  Exit exitRequest() const { return exit_; }
  const char* bookToOpen() const { return donePath_; }
  const char* viewName() const;

  // Console (src/app/AppConsole.cpp). Nada aqui imprime senha.
  void cmdScan();
  void cmdStatus();
  void cmdJoin(const char* ssid, const char* pass);
  void cmdForget(const char* ssid);
  void cmdGet(const char* url);
  void cmdOpds(const char* url, uint16_t n);
  void cmdReceive();

 private:
  enum class Retry : uint8_t { None, Feed, Download, Search };
  enum class FeedMode : uint8_t { Push, Reload };

  // Wi-Fi e sessão.
  void startScanIfNeeded();
  void pollScan();
  void afterScan();  // depois do scanDone: conectar, buscar de novo ou mostrar a lista
  void pollLink();
  void connectNow();
  void onOnline();
  void printScan(const netmode::ScanItem* items, uint8_t n);
  void saveCreds();

  // Catálogos.
  void enterCatalogs();
  bool openFeed(const char* url, FeedMode mode);
  void reloadTop();
  void goBack();
  void startSearch();
  void runSearch(const char* terms);
  void startDownload();
  net::FetchResult fetchFeed(char* url, bool cancellable);
  void showError(netmode::ErrorKind k, uint16_t http, View back, Retry retry);
  const char* errorText(netmode::ErrorKind k) const;

  // Receber.
  void enterReceive();
  void drawReceiveStatus();

  // Desenho.
  void drawStatus();
  void drawNetworks();
  void drawSaved();
  void drawPassword(bool full);
  void drawHub();
  void drawCatalogs();
  void drawFeed();
  void drawDetails();
  void drawDone();
  void drawError();
  void drawSearch(bool full);
  void drawReceive();
  void drawBusy(const char* title, const char* label, bool cancel, uint8_t maxLines = 3);
  void drawProgress(uint32_t done, uint32_t total);
  void header(const char* title);

  // Toques.
  void tapNetworks(int16_t x, int16_t y);
  void tapSaved(int16_t x, int16_t y);
  void tapKeyboard(int16_t x, int16_t y, bool password);
  void tapHub(int16_t x, int16_t y);
  void tapCatalogs(int16_t x, int16_t y);
  void tapFeed(int16_t x, int16_t y);
  void tapDetails(int16_t x, int16_t y);
  void tapDone(int16_t x, int16_t y);
  void tapError(int16_t x, int16_t y);
  void tapReceive(int16_t x, int16_t y);

  static bool cancelCheck(void* self);
  static bool downloadProgress(uint32_t done, uint32_t total, void* self);
  bool cancelTouched();
  // Vigia do Cancelar (timer de 10 ms, outra tarefa): DNS, TCP e TLS bloqueiam até 8 s cada sem olhar o toque, e
  // um toque curto nesse meio se perdia. Ligada depois de desenhar a tela ocupada; waitRelease() desliga.
  void startCancelWatch();
  void stopCancelWatch();
  static void watchTouch(void* self);
  void waitRelease();
  void leave(Exit e);

  ui::UiContext& ctx_;
  const char* version_;
  hal::WifiHal wifi_;
  netmode::Credentials creds_;
  netmode::Session session_;
  netmode::ScanItem scan_[netmode::kMaxScan];
  uint8_t scanN_ = 0;
  bool scanRunning_ = false;
  bool consoleScan_ = false;  // o console pediu a lista (imprime quando terminar)
  bool consoleJoin_ = false;  // o console pediu a conexão (imprime o resultado)
  View view_ = View::Status;
  View back_ = View::Catalogs;  // para onde o "Voltar" do erro leva
  Retry retry_ = Retry::None;
  netmode::ErrorKind err_ = netmode::ErrorKind::None;
  uint16_t errHttp_ = 0;
  Exit exit_ = Exit::None;
  bool activity_ = false;
  bool swallow_ = false;
  bool cancel_ = false;  // o usuário tocou em Cancelar durante a transferência
  esp_timer_handle_t watch_ = nullptr;
  // Com a vigia ligada só ela lê o toque (o SPI do toque é por software, sem trava): o laço lê só cancelHit_.
  std::atomic<bool> watching_{false}, inWatch_{false}, cancelHit_{false};
  uint8_t listPage_ = 0;
  bool showPass_ = false;
  kbd::Keyboard kb_;
  char ip_[16] = {0};
  uint32_t lastClockMs_ = 0;
  uint32_t lastProgressMs_ = 0;
  uint32_t lastServerDrawMs_ = 0;

  // Alocados em begin() (blocos separados: cabem num heap fragmentado).
  catalog::CatalogList* cats_ = nullptr;
  opds::Page* page_ = nullptr;
  opds::FeedParser* parser_ = nullptr;
  opds::Opds2Parser* opds2_ = nullptr;  // OPDS 2 (JSON): mesma Page, escolhido pelo FeedSink
  net::HttpResponseParser* http_ = nullptr;
  netmode::UrlStack* stack_ = nullptr;
  net::NetTransport* transport_ = nullptr;
  net::RecvServer* server_ = nullptr;
  uint8_t* buf_ = nullptr;  // pedido e leituras (kBuf)
  bool pageDirty_ = false;  // um fetch começou a trocar o page_ (200) e não terminou: recarregar o topo
  bool lost_ = false;       // o Wi-Fi caiu e a sessão busca a rede de novo (kNetLost na tela)
  uint32_t forgetMs_ = 0;   // última rede esquecida: toques logo depois são ignorados (a lista sobe)
  // Modelo de busca do último documento OpenSearch lido (por URL): a 2ª busca não baixa o OSD de novo.
  char osdUrl_[net::kMaxUrl] = {0};
  char osdTmpl_[net::kMaxUrl] = {0};
  char* url_ = nullptr;     // URL de trabalho (net::kMaxUrl): a do fetch em andamento (fica com a final)
  char* target_ = nullptr;  // URL pedida (net::kMaxUrl): "Tentar de novo"
  // 4 x net::kMaxUrl para montar URLs (próxima página, busca): fora da pilha do laço (8 KB, e o handshake
  // TLS roda nela).
  char* scratch_ = nullptr;
  int8_t catIdx_ = -1;      // catálogo aberto (modelo de busca)
  uint8_t feedPage_ = 0;    // página local da lista do feed
  int8_t entry_ = -1;       // entrada nos detalhes
  char donePath_[160] = {0};
  uint32_t dlDone_ = 0, dlTotal_ = 0;
};

}  // namespace cyd::app
