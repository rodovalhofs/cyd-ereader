// Serial do App: UM leitor de linhas para o OTA (SerialOta) e o console de diagnóstico (issue #3):
//   bench  <caminho> <n> [deslocamento]  abre o livro e vira n páginas para a frente
//   benchb <caminho> <n> [deslocamento]  idem e depois n para trás
//   heap | irq | sleep | help
//   tap <x> <y>                          toque injetado, pelo mesmo caminho do toque real
//   shot                                 captura da tela (linhas SHOT; tools/ota/shot.py monta o PNG)
//   put <caminho> <bytes> <md5>          grava um arquivo no cartão (blocos com ACK, como o OTA)
//   ldr                                  leitura do sensor de luz e brilho automático
//   fonte <flash|ram>                    memória da fonte de leitura (A/B da bancada)
//   wifi scan|status|join|forget, net get <url>, opds <url> [n], recv on|off   modo rede (fase 3)
//   bm add | bm list | bm go <n> | bm del <n>   marcadores do livro aberto (fase 5)
//   lib sort <recent|title|author> | lib list    ordem da biblioteca / itens da pasta atual (fase 5)
//   hora [<epoch>]                       mostra / acerta o relógio (testar o HH:MM do menu antes do NTP)
// Saída em linhas "CHAVE k=v ..." fáceis de copiar (docs/teste-hardware.md). A bancada roda no laço, bloqueando
// até terminar (toques nesse intervalo são ignorados), não grava nada do estado de leitura (progresso,
// last.txt) e, no fim, volta à tela e ao livro que estavam antes.
#include <Arduino.h>
#include <MD5Builder.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <memory>
#include <new>

#include "app/App.h"
#include "hal/WifiHal.h"
#include "diag/LatencyHistogram.h"
#include "diag/ShotCodec.h"
#include "hal/WallClock.h"
#include "library/FolderListing.h"
#include "perf_flags.h"
#include "store/Bookmarks.h"
#include "ui/ReadingFonts.h"
#include "ui/ThemeRuntime.h"

namespace cyd::app {
namespace {

static_assert(diag::Command::kPathMax == ui::ReaderScreen::kPathMax, "caminho do console != caminho do leitor");

// µs -> "123.4" (ms com uma casa).
const char* ms(uint32_t us, char* buf, size_t cap) {
  const uint32_t tenths = (us + 50) / 100;
  snprintf(buf, cap, "%lu.%lu", (unsigned long)(tenths / 10), (unsigned long)(tenths % 10));
  return buf;
}

bool printable(const char* s) {
  for (; *s; ++s)
    if (uint8_t(*s) < 0x20 && *s != '\t') return false;
  return true;
}

// Percentis sobre TODAS as n viradas (histogramas; o TimingStats só guarda as últimas 64 e fica para a tela
// de diagnóstico). Virada inteira em baldes de 1 ms (0..511 ms), fases em baldes de 0,5 ms (0..64 ms);
// acima disso o percentil é o máximo exato. ~2,1 KB estáticos.
struct PhaseHist {
  diag::LatencyHistogram<512> turn{1000};
  diag::LatencyHistogram<128> layout{500}, text{500}, draw{500}, send{500};
  void reset() {
    turn.reset();
    layout.reset();
    text.reset();
    draw.reset();
    send.reset();
  }
  void add(const ui::TurnTimes& t) {
    turn.add(t.totalUs());
    layout.add(t.layoutUs);
    text.add(t.textUs);
    draw.add(t.drawUs);
    send.add(t.sendUs);
  }
};
PhaseHist s_hist;

void printSummary(const char* tag, const PhaseHist& s, uint32_t openUs, uint32_t done, const ui::ReadingFont& font,
                  bool fastGlyphs) {
  char a[12], b[12], c[12], d[12], e[12], f[12], g[12], h[12], i[12], j[12], k[12], l[12];
  const hal::HeapSnapshot hs = hal::HeapProbe::now();
  Serial.printf(
      "%s open_ms=%s layout_ms=%s draw_ms=%s send_ms=%s turn_p50=%s turn_p95=%s turn_max=%s heap_free=%lu "
      "heap_big=%lu layout_p95=%s text_p95=%s draw_p95=%s send_p95=%s text_ms=%s n=%lu mode=%s font=%s "
      "font_ram=%lu glifos=%s\n",
      tag, ms(openUs, a, sizeof a), ms(s.layout.percentileUs(50), b, sizeof b),
      ms(s.draw.percentileUs(50), c, sizeof c), ms(s.send.percentileUs(50), d, sizeof d),
      ms(s.turn.percentileUs(50), e, sizeof e), ms(s.turn.percentileUs(95), f, sizeof f),
      ms(s.turn.maxUs(), g, sizeof g), (unsigned long)hs.freeB, (unsigned long)hs.largestB,
      ms(s.layout.percentileUs(95), h, sizeof h), ms(s.text.percentileUs(95), i, sizeof i),
      ms(s.draw.percentileUs(95), j, sizeof j), ms(s.send.percentileUs(95), k, sizeof k),
      ms(s.text.percentileUs(50), l, sizeof l), (unsigned long)done, kPerfLegacy ? "legado" : "cache",
      font.loaded() ? font.sourceName() : "nenhuma", (unsigned long)font.ramBytes(),
      fastGlyphs && font.mappedData() && !kPerfLegacy ? "rapido" : "lgfx");
}

char s_prevPath[ui::ReaderScreen::kPathMax];  // livro aberto antes da bancada (fora da pilha do laço)

}  // namespace

void App::beforeRestart(void* self) {
  App* app = static_cast<App*>(self);
  app->reader_.close();  // grava o progresso pendente e apaga a guarda de boot antes do reinício
}

void App::noteSerialActivity(SerialScope scope) {
  lastSerialMs_ = millis();
  hadSerial_ = true;
  if (scope == SerialScope::OtaOnly) return;  // display falhou: nada de backlight/política de energia
  // Atividade pela serial mantém a placa acordada (sem isto o sono profundo cortaria a sessão de bancada/OTA).
  const power::PowerState before = powerState_;
  powerState_ = policy_.onActivity(lastSerialMs_);
  policy_.consumeWakeTouch();  // não foi toque: não pode engolir o próximo tap
  if (before != powerState_) applyPower(powerState_);
}

// O ÚNICO laço que lê a serial (tick, espera da calibração, falha do display).
void App::serialTick(SerialScope scope) {
  while (Serial.available() > 0) {
    if (!serialIn_.push(char(Serial.read()))) continue;
    const char* line = serialIn_.line();
    if (!*line) continue;
    noteSerialActivity(scope);
    if (ota_.handleLine(line, serialIn_.endedWithCr())) {  // PING / OTA / REBOOT
      noteSerialActivity(scope);  // uma OTA que falhou pode ter levado minutos: o sono não vem logo depois
      continue;
    }
    if (scope == SerialScope::OtaOnly) {
      if (printable(line)) Serial.println("ERRO display falhou: so PING | OTA <bytes> <md5> | REBOOT");
      continue;
    }
    // "wifi join" leva senha: a linha nunca é ecoada (nem em erro) e é apagada da memória depois de usada.
    const bool secret = diag::isSecretLine(line);
    diag::Command c;
    if (!diag::parseCommand(line, c)) {
      if (secret) Serial.println("ERRO comando wifi (digite help)");
      else if (printable(line)) Serial.printf("ERRO comando '%s' (digite help)\n", line);
      if (secret) serialIn_.wipe();
      continue;
    }
    if (secret) serialIn_.wipe();
    const bool limited = c.kind == diag::CmdKind::Bench || c.kind == diag::CmdKind::BenchBack ||
                         c.kind == diag::CmdKind::Sleep || c.kind == diag::CmdKind::Tap ||
                         c.kind == diag::CmdKind::Put || c.kind == diag::CmdKind::Font ||
                         c.kind == diag::CmdKind::Glyphs || c.kind == diag::CmdKind::Bookmark ||
                         c.kind == diag::CmdKind::Library;
    const bool network = c.kind == diag::CmdKind::Wifi || c.kind == diag::CmdKind::NetGet ||
                         c.kind == diag::CmdKind::Opds || c.kind == diag::CmdKind::Recv;
    if (scope == SerialScope::NoReader && (limited || network)) {
      Serial.println("ERRO ocupado (calibracao do toque): so PING | OTA | REBOOT | help | heap | irq | shot | ldr");
      diag::wipeCommand(c);
      continue;
    }
    // Modo rede: a leitura está desmontada (sem fonte, SD com 3 arquivos) até o reinício da saída.
    const bool readerOnly = c.kind == diag::CmdKind::Bench || c.kind == diag::CmdKind::BenchBack ||
                            c.kind == diag::CmdKind::Font || c.kind == diag::CmdKind::Glyphs ||
                            c.kind == diag::CmdKind::Put || c.kind == diag::CmdKind::Bookmark ||
                            c.kind == diag::CmdKind::Library;
    if (screen_ == Screen::Net && readerOnly) {
      Serial.println("ERRO ocupado (modo rede): saia pela tela ou com recv off");
      continue;
    }
    if (network) {
      runNetCommand(c);
      diag::wipeCommand(c);
      continue;
    }
    runCommand(c);
  }
}

void App::runCommand(const diag::Command& c) {
  switch (c.kind) {
    case diag::CmdKind::None:
    case diag::CmdKind::Unknown:
      return;
    case diag::CmdKind::Help:
      Serial.println(
          "comandos: bench <caminho> <n> [deslocamento] | benchb <caminho> <n> [deslocamento] | heap | irq | sleep "
          "| tap <x> <y> | shot | put <caminho> <bytes> <md5> | ldr | fonte <flash|ram> | glifos <rapido|lgfx> "
          "| bm add|list|go <n>|del <n> | lib sort <recent|title|author> | lib list | hora [<epoch>] "
          "| wifi scan|status|join|forget | net get <url> | opds <url> [n] | recv on|off | help");
      Serial.println("  bench: abre o livro (deslocamento 0 = inicio) e vira n paginas (n <= 65535); benchb volta n");
      Serial.println("  a bancada nao grava progresso nem last.txt e volta a tela anterior no fim");
      Serial.println("  irq: nivel do GPIO36 (PENIRQ do toque); sleep: o mesmo que \"Dormir\" no menu");
      Serial.println("  tap <x> <y>: toque injetado em coordenadas de tela (0-239, 0-319); responde TAP ok e TAP fim");
      Serial.println("  shot: captura a tela (SHOT BEGIN/linhas/END crc32; tools/ota/shot.py monta o PNG)");
      Serial.println("  put <caminho> <bytes> <md5>: grava arquivo no cartao (PUT READY/ACK/OK; serial_ota.py put)");
      Serial.println("  ldr: sensor de luz (GPIO34) e brilho automatico; fonte <flash|ram>: memoria da fonte (A/B)");
      Serial.println("  glifos <rapido|lgfx>: desenho dos glifos da pagina (A/B; volta a rapido no boot)");
      Serial.println("  wifi scan: redes visiveis (entra no modo rede); wifi status: estado, IP, sinal, hora");
      Serial.println("  wifi join <ssid> [senha]: so para testes; conecta e salva (SSID com espaco entre aspas;");
      Serial.println("    a senha e o resto da linha). A linha nunca e ecoada nem registrada");
      Serial.println("  wifi forget <ssid>: esquece a rede salva (NVS)");
      Serial.println("  net get <url>: baixa sem gravar; status, bytes, tempo e heap minimo durante o TLS");
      Serial.println("  opds <url> [n]: le o feed e lista as n primeiras entradas (padrao 10, ate 32)");
      Serial.println("  recv on: servidor de envio pelo Wi-Fi (http://<ip>/); recv off: sai do modo rede (reinicia)");
      Serial.println("  bm: marcadores do livro aberto (tela de leitura); n = numero na lista de bm list (1..)");
      Serial.println("  lib sort: ordem da biblioteca (gravada em biblioteca.ordem); lib list: itens da pasta atual");
      Serial.println("  hora [<epoch>]: mostra/acerta o relogio (epoch UTC, exibido em horario de Brasilia); o menu de leitura so mostra HH:MM com hora valida");
      Serial.println("  OTA: PING | OTA <bytes> <md5> | REBOOT (tools/ota/serial_ota.py)");
      return;
    case diag::CmdKind::Tap:
      injectTap(c.x, c.y);
      return;
    case diag::CmdKind::Shot:
      runShot();
      return;
    case diag::CmdKind::Put:
      runPut(c);
      return;
    case diag::CmdKind::Ldr:
      printLdr();
      return;
    case diag::CmdKind::Font:
      setFontMemory(c.fontMem == diag::FontMem::Ram);
      return;
    case diag::CmdKind::Glyphs:
      reader_.setFastGlyphs(c.fastGlyphs);
      if (reader_.isOpen() && screen_ == Screen::Reader && reader_.redraw() != Status::Ok) {
        navigate(ui::Nav::CardError, millis());
      }
      Serial.printf("GLIFOS ok modo=%s\n", c.fastGlyphs ? "rapido" : "lgfx");
      return;
    case diag::CmdKind::Bookmark:
      runBookmark(c);
      return;
    case diag::CmdKind::Library:
      runLibrary(c);
      return;
    case diag::CmdKind::Clock: {
      // Teste do relógio do menu antes do NTP (fase 3): acerta a hora do sistema (epoch UTC; mostrada em
      // horário de Brasília); some no boot.
      if (c.setClock) {
        struct timeval tv{};
        tv.tv_sec = time_t(c.epoch);
        settimeofday(&tv, nullptr);
      }
      char hhmm[6];
      const bool valid = hal::wallclock::hhmm(hhmm, sizeof hhmm);
      Serial.printf("HORA ok valida=%d agora=%s epoch=%lu\n", int(valid), valid ? hhmm : "-",
                    (unsigned long)time(nullptr));
      return;
    }
    case diag::CmdKind::Heap:
      printHeap();
      return;
    case diag::CmdKind::Irq:
      printIrq();
      return;
    case diag::CmdKind::Sleep:
      Serial.println("SLEEP ok (acorda pelo toque ou pelo BOOT)");
      goToSleep();
    case diag::CmdKind::Bench:
    case diag::CmdKind::BenchBack:
      runBench(c);
      return;
    case diag::CmdKind::Wifi:
    case diag::CmdKind::NetGet:
    case diag::CmdKind::Opds:
    case diag::CmdKind::Recv:
      return;  // serialTick -> runNetCommand (o Command precisa ser apagado depois)
  }
}

// ---- modo rede (fase 3) ----------------------------------------------------------------------------
// Comandos que precisam do Wi-Fi entram no modo rede (fecha o livro, libera a memória da leitura). Saída
// sempre pela tela ou por "recv off": reinicia e volta à biblioteca/livro de antes.
void App::runNetCommand(diag::Command& c) {
  const bool canEnter = screen_ != Screen::None && screen_ != Screen::NoCard && screen_ != Screen::AutoTurn;
  switch (c.kind) {
    case diag::CmdKind::Wifi:
      switch (c.wifiOp) {
        case diag::WifiOp::Status:
          if (net_) {
            net_->cmdStatus();
          } else {
            netmode::Credentials saved;
            hal::WifiHal::loadSaved(saved);
            Serial.printf("WIFI estado=desligado salvas=%u tela=%s\n", unsigned(saved.count()), screenName());
          }
          return;
        case diag::WifiOp::Forget:
          if (net_) {
            net_->cmdForget(c.ssid);
          } else {
            netmode::Credentials saved;
            hal::WifiHal::loadSaved(saved);
            const bool ok = saved.forget(c.ssid) && hal::WifiHal::storeSaved(saved);
            Serial.printf("WIFI %s salvas=%u\n", ok ? "esquecida" : "erro=nao_salva", unsigned(saved.count()));
          }
          return;
        case diag::WifiOp::Scan:
        case diag::WifiOp::Join:
          if (!net_) {
            if (!canEnter) {
              Serial.println("WIFI erro=sem_cartao_ou_ocupado");
              return;
            }
            Serial.println("WIFI modo_rede=entrando");
            enterNetMode(netmode::Target::Networks);
            if (!net_) return;
          }
          if (c.wifiOp == diag::WifiOp::Scan) net_->cmdScan();
          else net_->cmdJoin(c.ssid, c.secret);
          return;
      }
      return;
    case diag::CmdKind::NetGet:
      if (net_) net_->cmdGet(c.url);
      else Serial.println("NET erro=sem_wifi (wifi join <ssid> <senha> ou entre em Catalogos)");
      return;
    case diag::CmdKind::Opds:
      if (net_) net_->cmdOpds(c.url, c.count);
      else Serial.println("OPDS erro=sem_wifi (wifi join <ssid> <senha> ou entre em Catalogos)");
      return;
    case diag::CmdKind::Recv:
      if (!c.on) {
        if (!net_) {
          Serial.println("RECV ok (modo rede ja desligado)");
          return;
        }
        Serial.println("RECV desligando: saindo do modo rede");
        leaveNetMode(false);
      }
      if (net_) {
        net_->cmdReceive();
        return;
      }
      if (!canEnter) {
        Serial.println("RECV erro=sem_cartao_ou_ocupado");
        return;
      }
      Serial.println("RECV modo_rede=entrando (o servidor sobe quando o Wi-Fi conectar)");
      enterNetMode(netmode::Target::Receive);
      return;
    default:
      return;
  }
}

void App::printHeap() {
  for (uint8_t i = 0; i < heap_.count(); ++i) {
    const hal::HeapSnapshot& s = heap_.at(i);
    Serial.printf("HEAP %s free=%lu min=%lu big=%lu t=%lu\n", heap_.idAt(i), (unsigned long)s.freeB,
                  (unsigned long)s.minFreeB, (unsigned long)s.largestB, (unsigned long)s.atMs);
  }
  const hal::HeapSnapshot s = hal::HeapProbe::now();
  Serial.printf("HEAP agora free=%lu min=%lu big=%lu t=%lu font=%s font_px=%u font_ram=%lu tema=%s tema_ram=%lu "
                "mode=%s\n",
                (unsigned long)s.freeB, (unsigned long)s.minFreeB, (unsigned long)s.largestB, (unsigned long)s.atMs,
                readingFont_.loaded() ? readingFont_.sourceName() : "nenhuma", unsigned(settings_.fontPx),
                (unsigned long)readingFont_.ramBytes(), ui::activeTheme().id,
                (unsigned long)ui::themeResourceBytes(), kPerfLegacy ? "legado" : "cache");
}

void App::printIrq() {
  // PENIRQ do XPT2046: 1 = solto, 0 = tocando. Fica em 0 sem toque = chip num estado ruim (sono, SPI).
  Serial.printf("IRQ gpio36=%d pressionado=%d calibrado=%d\n", digitalRead(board::kTouchIrq), int(touch_.pressed()),
                int(touch_.calibrated()));
}

void App::runBench(const diag::Command& c) {
  if (screen_ == Screen::None || screen_ == Screen::NoCard) {
    Serial.println("BENCH erro=sem_cartao");
    return;
  }
  if (screen_ == Screen::AutoTurn) {
    Serial.println("BENCH erro=ocupado motivo=virada_automatica");
    return;
  }
  // Toque em andamento é descartado: a bancada não pode virar um "tap" atrasado.
  tapGate_.cancel();
  swallow_ = false;

  // Estado anterior, restaurado no fim. Fechar o livro do usuário grava o progresso REAL pendente dele
  // (é o que aconteceria ao sair do livro); a sessão da bancada não grava nada.
  const Screen prevScreen = screen_;
  const bool prevOpen = reader_.isOpen();
  const reader::Position prevPos = reader_.position();
  if (prevOpen) {
    strncpy(s_prevPath, reader_.path(), sizeof s_prevPath - 1);
    s_prevPath[sizeof s_prevPath - 1] = '\0';
  }
  reader_.close();
  const char* restorePath = prevOpen ? s_prevPath : nullptr;

  Serial.printf("BENCH inicio caminho=\"%s\" n=%lu deslocamento=%lu\n", c.path, (unsigned long)c.pages,
                (unsigned long)c.offset);
  const uint32_t t0 = micros();
  // EPUB: o "deslocamento" da bancada é o capítulo (início dele); TXT: byte no arquivo.
  const bool epubBench = library::formatFromName(c.path) == library::BookFormat::Epub;
  const reader::Position benchPos = epubBench ? reader::Position{uint16_t(c.offset), 0} : reader::Position{0, c.offset};
  const Status ost = openBook(c.path, true, benchPos, millis(), false, ui::ReaderScreen::OpenMode::Bench);
  const uint32_t wallUs = micros() - t0;
  if (ost != Status::Ok || !reader_.isOpen()) {
    Serial.printf("BENCH erro=abrir status=%u motivo=\"%s\"\n", unsigned(ost),
                  reader_.lastError() ? reader_.lastError() : "?");
    restoreAfterBench(prevScreen, restorePath, prevPos);
    return;
  }
  const ui::OpenTimes& o = reader_.lastOpenTimes();
  char a[12], b[12], d[12], e[12], f[12], g[12], h[12], i[12], j[12], k[12], l[12], m[12], q[12];
  Serial.printf(
      "BENCHOPEN wall_ms=%s total_ms=%s id_ms=%s prog_ms=%s detect_ms=%s guard_ms=%s layout_ms=%s text_ms=%s "
      "draw_ms=%s send_ms=%s last_ms=%s index_ms=%s conv_ms=%s\n",
      ms(wallUs, a, sizeof a), ms(o.totalUs, b, sizeof b), ms(o.idUs, d, sizeof d), ms(o.progUs, e, sizeof e),
      ms(o.detectUs, f, sizeof f), ms(o.guardUs, g, sizeof g), ms(o.first.layoutUs, h, sizeof h),
      ms(o.first.textUs, i, sizeof i), ms(o.first.drawUs, j, sizeof j), ms(o.first.sendUs, k, sizeof k),
      ms(o.lastUs, l, sizeof l), ms(o.indexUs, m, sizeof m), ms(o.convUs, q, sizeof q));

  const bool back = c.kind == diag::CmdKind::BenchBack;
  for (int pass = 0; pass < (back ? 2 : 1); ++pass) {
    const bool forward = pass == 0;
    s_hist.reset();
    uint32_t done = 0;
    uint32_t capN = 0, capMaxUs = 0, convN = 0;  // EPUB: viradas que atravessaram capítulos
    for (uint32_t n = 0; n < c.pages; ++n) {
      ui::TurnTimes t;
      const Status st = reader_.benchTurn(forward, t);
      if (st == Status::End) {
        Serial.printf("BENCH aviso=%s apos=%lu\n", forward ? "fim_do_livro" : "inicio_do_livro", (unsigned long)done);
        break;
      }
      if (st != Status::Ok) {
        Serial.printf("BENCH erro=virada status=%u apos=%lu\n", unsigned(st), (unsigned long)done);
        navigate(ui::Nav::CardError, millis());  // falha de cartão: a tela de erro (com remontagem) vale mais
        return;
      }
      s_hist.add(t);
      ++done;
      if (t.chapter) {
        ++capN;
        if (t.totalUs() > capMaxUs) capMaxUs = t.totalUs();
        if (t.convUs) ++convN;
      }
      delay(1);  // fora da medição: cede a CPU e deixa a serial escoar
    }
    printSummary(forward ? "BENCH" : "BENCHB", s_hist, o.totalUs, done, readingFont_, reader_.fastGlyphs());
    if (reader_.isEpub()) {
      char cm[12];
      Serial.printf("%s cap_n=%lu cap_max_ms=%s cap_conv=%lu capitulo=%u\n", forward ? "BENCHCAP" : "BENCHBCAP",
                    (unsigned long)capN, ms(capMaxUs, cm, sizeof cm), (unsigned long)convN,
                    unsigned(reader_.position().chapter));
    }
  }
  reader_.close();  // sessão da bancada: nada a gravar
  restoreAfterBench(prevScreen, restorePath, prevPos);
}

// Volta à tela (e ao livro, na mesma posição) de antes da bancada, sem gravar progresso nem last.txt.
void App::restoreAfterBench(Screen prevScreen, const char* prevPath, reader::Position prevPos) {
  bool reopened = false;
  if (prevPath) {
    reopened = openBook(prevPath, true, prevPos, millis(), false, ui::ReaderScreen::OpenMode::Restore) == Status::Ok;
    if (!reopened) Serial.printf("BENCH aviso=nao_reabriu caminho=\"%s\"\n", prevPath);
  }
  switch (prevScreen) {
    case Screen::Reader:
      if (!reopened) goLibrary();
      break;
    case Screen::Library:
      library_.draw();
      screen_ = Screen::Library;
      break;
    case Screen::Diagnostic:
      diag_.enter(reader_.isOpen());
      screen_ = Screen::Diagnostic;
      break;
    case Screen::Message:
      message_.draw();
      screen_ = Screen::Message;
      break;
    case Screen::Settings:
      settingsScreen_.draw();
      screen_ = Screen::Settings;
      break;
    default:
      goLibrary();
      break;
  }
  Serial.printf("BENCH fim restaurado=%s livro=%d\n", reopened || !prevPath ? "sim" : "parcial",
                int(reader_.isOpen()));
}

const char* App::screenName() const {
  switch (screen_) {
    case Screen::None: return "nenhuma";
    case Screen::NoCard: return "sem_cartao";
    case Screen::Library: return "biblioteca";
    case Screen::Reader: return "leitura";
    case Screen::Diagnostic: return "diagnostico";
    case Screen::Message: return "mensagem";
    case Screen::AutoTurn: return "virada_automatica";
    case Screen::Settings: return "configuracoes";
    case Screen::Net: return net_ ? net_->viewName() : "rede";
  }
  return "?";
}

// ---- tap: toque injetado ---------------------------------------------------------------------------
// O dedo "fica" no ponto por kInjectDownMs e depois "solta": o pollTouch vê pressed + ponto válido, o
// TapGate emite Press (política de energia, toque que só acorda a tela) e, após a confirmação da soltura,
// Tap (handleTap da tela atual) — exatamente o caminho do toque real, só sem o SPI do XPT2046.
void App::injectTap(int16_t x, int16_t y) {
  constexpr uint32_t kInjectDownMs = 40;
  if (screen_ == Screen::None) {
    Serial.println("TAP erro=sem_tela");
    return;
  }
  if (inj_.down || inj_.pending) {
    Serial.println("TAP erro=ocupado (toque anterior em andamento)");
    return;
  }
  if (tapGate_.down()) tapGate_.cancel();  // um toque real pela metade não se mistura com o injetado
  inj_.x = x;
  inj_.y = y;
  inj_.down = true;
  inj_.pending = true;
  inj_.downUntilMs = millis() + kInjectDownMs;
  Serial.printf("TAP ok x=%d y=%d tela=%s\n", x, y, screenName());
}

// ---- shot: captura da tela -------------------------------------------------------------------------
// Redesenha a tela atual em 8 faixas de 240x40 no buffer da faixa 0 (CydDisplay::beginCapture) e transmite
// cada linha comprimida (diag::ShotCodec). O painel não é tocado; o MISO da ST7789 não é usado.
void App::drawForCapture(uint8_t band) {
  auto& g = display_.gfx();
  switch (screen_) {
    case Screen::Reader:
    case Screen::AutoTurn: reader_.drawCaptureBand(band); break;
    case Screen::Library: library_.draw(); break;
    case Screen::Diagnostic: diag_.draw(); break;
    case Screen::Message: message_.draw(); break;
    case Screen::NoCard: noCard_.draw(); break;
    case Screen::Settings: settingsScreen_.draw(); break;
    case Screen::Net:
      if (net_) net_->draw();
      break;
    case Screen::None: g.fillScreen(TFT_BLACK); break;
  }
}

void App::runShot() {
  if (display_.bandCount() == 0) {
    Serial.println("SHOT erro=display");
    return;
  }
  constexpr uint16_t kW = hal::CydDisplay::kW, kH = hal::CydDisplay::kH, kBand = hal::CydDisplay::kBandH;
  static uint8_t s_rle[diag::rleWorstCase(kW)];
  static char s_b64[diag::base64Len(sizeof s_rle) + 1];
  const uint32_t t0 = millis();
  Serial.printf("SHOT BEGIN w=%u h=%u fmt=rgb565be-rle tela=%s\n", unsigned(kW), unsigned(kH), screenName());
  uint32_t crc = 0;
  for (uint8_t k = 0; k < kH / kBand; ++k) {
    display_.beginCapture(k);
    drawForCapture(k);
    display_.endCapture();
    const uint8_t* band = display_.captureBand();
    for (uint16_t r = 0; r < kBand; ++r) {
      const uint8_t* px = band + size_t(r) * kW * 2;
      crc = diag::crc32Update(crc, px, size_t(kW) * 2);
      const size_t n = diag::rleEncodeRow(px, kW, s_rle, sizeof s_rle);
      diag::base64Encode(s_rle, n, s_b64, sizeof s_b64);
      Serial.printf("SHOT %u %s\n", unsigned(k * kBand + r), s_b64);
    }
  }
  Serial.printf("SHOT END crc32=%08lx linhas=%u ms=%lu\n", (unsigned long)crc, unsigned(kH),
                (unsigned long)(millis() - t0));
  noteSerialActivity(SerialScope::Full);  // a transmissão leva ~10 s: a tela não escurece no meio do teste
}

// ---- put: gravar um arquivo no cartão --------------------------------------------------------------
// Protocolo (mesmo esquema do OTA, src/app/SerialOta.h):
//   PC -> "put <caminho> <bytes> <md5>"   placa -> "PUT READY" | "PUT FAIL <motivo>"
//   PC -> blocos de até 2.048 B; após cada bloco "PUT ACK <total>"
//   fim -> "PUT OK <bytes>" | "PUT FAIL <motivo>"
// Grava em <caminho>.part e só troca pelo destino se o MD5 bater (o destino antigo continua até lá).
void App::runPut(const diag::Command& c) {
  constexpr size_t kChunk = SerialOta::kChunk;
  constexpr uint32_t kTimeoutMs = 10000;
  if (!sd_.mounted()) {
    Serial.println("PUT FAIL sem_cartao");
    return;
  }
  if (reader_.isOpen() && strcmp(reader_.path(), c.path) == 0) {
    Serial.println("PUT FAIL livro_aberto");
    return;
  }
  char part[diag::Command::kPathMax + 8];
  snprintf(part, sizeof part, "%s.part", c.path);
  char dir[diag::Command::kPathMax];
  strlcpy(dir, c.path, sizeof dir);
  char* slash = strrchr(dir, '/');
  if (slash && slash != dir) {
    *slash = '\0';
    if (!sd_.mkdirs(dir)) {
      Serial.println("PUT FAIL mkdir");
      return;
    }
  }
  std::unique_ptr<store::File> f = sd_.open(part, store::OpenMode::WriteTruncate);
  uint8_t* buf = static_cast<uint8_t*>(malloc(kChunk));
  if (!f || !buf) {
    free(buf);
    Serial.printf("PUT FAIL %s\n", f ? "sem_memoria" : "abrir");
    return;
  }
  // Cabeçalho terminado em CR: o LF do CRLF ainda vem e não é o 1º byte do arquivo (como no OTA).
  if (serialIn_.endedWithCr()) {
    const uint32_t t0 = millis();
    while (Serial.available() <= 0 && millis() - t0 < 50) delay(1);
    if (Serial.available() > 0 && Serial.peek() == '\n') Serial.read();
  }
  MD5Builder md5;
  md5.begin();
  Serial.println("PUT READY");
  uint32_t total = 0;
  const char* fail = nullptr;
  while (total < c.bytes && !fail) {
    const size_t want = (c.bytes - total) < kChunk ? (c.bytes - total) : kChunk;
    size_t got = 0;
    uint32_t last = millis();
    while (got < want) {
      const int n = Serial.read(buf + got, want - got);
      if (n > 0) {
        got += size_t(n);
        last = millis();
      } else if (millis() - last > kTimeoutMs) {
        fail = "timeout";
        break;
      } else {
        delay(1);
      }
    }
    if (fail) break;
    if (f->write(buf, got) != int32_t(got)) {
      fail = "escrita";
      break;
    }
    md5.add(buf, got);
    total += uint32_t(got);
    Serial.printf("PUT ACK %lu\n", (unsigned long)total);
  }
  free(buf);
  if (!fail && !f->flush()) fail = "flush";
  f.reset();  // fecha antes de renomear
  if (!fail) {
    md5.calculate();
    if (strcmp(md5.toString().c_str(), c.md5) != 0) fail = "md5";
  }
  if (!fail) {
    if (sd_.exists(c.path) && !sd_.remove(c.path)) fail = "remover_antigo";
    else if (!sd_.rename(part, c.path)) fail = "renomear";
  }
  if (fail) {
    sd_.remove(part);
    Serial.printf("PUT FAIL %s em %lu\n", fail, (unsigned long)total);
  } else {
    Serial.printf("PUT OK %lu\n", (unsigned long)total);
    // Livro novo (ou trocado) no cartão: refaz a listagem e os cartões da página (título, autor, capa) já,
    // em qualquer tela (a volta das Configurações só redesenha); redesenha se a biblioteca está na tela.
    library_.reload(true);
    if (screen_ == Screen::Library) library_.draw();
  }
  noteSerialActivity(SerialScope::Full);
}

// ---- bm: marcadores pelo console (fase 5) ----------------------------------------------------------------------
// Mesmo caminho do menu de leitura (ReaderScreen); só com um livro na tela de leitura. Saída:
//   BM ok acao=add|ja_marcado n=<total> | BM <i> cap=<c> off=<o> pct=<p> rotulo="..." trecho="..." | BM fim n=<total>
//   BM erro=<motivo>
void App::runBookmark(const diag::Command& c) {
  if (screen_ != Screen::Reader || !reader_.isOpen()) {
    Serial.printf("BM erro=sem_livro tela=%s\n", screenName());
    return;
  }
  std::unique_ptr<store::BookmarkList> l(new (std::nothrow) store::BookmarkList);
  if (!l) {
    Serial.println("BM erro=sem_memoria");
    return;
  }
  Status st = Status::Ok;
  switch (c.bmOp) {
    case diag::BmOp::Add: {
      bool already = false;
      st = reader_.addBookmark(already);
      if (st == Status::Ok) {
        reader_.loadBookmarkList(*l);
        Serial.printf("BM ok acao=%s n=%u\n", already ? "ja_marcado" : "add", unsigned(l->count));
        return;
      }
      break;
    }
    case diag::BmOp::List: {
      st = reader_.loadBookmarkList(*l);
      if (st != Status::Ok && st != Status::NotFound && st != Status::Corrupt) break;
      for (uint8_t i = 0; i < l->count; ++i) {
        const store::Bookmark& b = l->items[i];
        Serial.printf("BM %u cap=%u off=%lu versao=%lu pct=%u rotulo=\"%s\" trecho=\"%s\"\n", unsigned(i + 1),
                      unsigned(b.chapter), (unsigned long)b.offset, (unsigned long)b.flowVersion,
                      unsigned(b.permille / 10), b.label, b.snippet);
      }
      Serial.printf("BM fim n=%u\n", unsigned(l->count));
      return;
    }
    case diag::BmOp::Go:
      st = reader_.goToBookmark(uint8_t(c.index - 1));
      if (st == Status::Ok) {
        const reader::Position p = reader_.position();
        Serial.printf("BM ok acao=go n=%lu cap=%u off=%lu\n", (unsigned long)c.index, unsigned(p.chapter),
                      (unsigned long)p.offset);
        return;
      }
      break;
    case diag::BmOp::Del:
      st = reader_.deleteBookmark(uint8_t(c.index - 1));
      if (st == Status::Ok) {
        reader_.loadBookmarkList(*l);
        Serial.printf("BM ok acao=del n=%u\n", unsigned(l->count));
        return;
      }
      break;
  }
  const char* why = st == Status::NotFound ? "nao_existe" : st == Status::NoMemory ? "cheio_ou_sem_memoria" : "cartao";
  Serial.printf("BM erro=%s status=%u\n", why, unsigned(st));
  if (st == Status::IoError && c.bmOp == diag::BmOp::Go) navigate(ui::Nav::CardError, millis());
}

// ---- lib: ordem da biblioteca pelo console (fase 5) -------------------------------------------------------------
//   LIB ok ordem=<titulo|recentes|autor> itens=<n> | LIB <i> <colecao|livro> "<nome>" | LIB fim pasta="..." n=<n>
void App::runLibrary(const diag::Command& c) {
  if (!sd_.mounted()) {
    Serial.println("LIB erro=sem_cartao");
    return;
  }
  if (c.libOp == diag::LibOp::Sort) {
    store::LibrarySort order = store::LibrarySort::Title;
    if (c.libSort == diag::LibSortKey::Recent) order = store::LibrarySort::Recent;
    else if (c.libSort == diag::LibSortKey::Author) order = store::LibrarySort::Author;
    if (settings_.librarySort != order) {
      settings_.librarySort = order;
      ctx_.settingsDirty = true;
      saveSettingsNow();
    }
    if (library_.reload(false) == Status::IoError) {
      Serial.println("LIB erro=cartao");
      return;
    }
    if (screen_ == Screen::Library) {
      library_.closeMenu();
      library_.draw();
    }
    Serial.printf("LIB ok ordem=%s itens=%u\n", store::librarySortName(order), unsigned(library_.count()));
    return;
  }
  for (size_t i = 0; i < library_.count(); ++i) {
    const library::Entry& e = library_.at(i);
    Serial.printf("LIB %u %s \"%s\"\n", unsigned(i + 1),
                  e.kind == library::EntryKind::Collection ? "colecao" : "livro", e.name);
  }
  Serial.printf("LIB fim pasta=\"%s\" ordem=%s n=%u\n", library_.folder(),
                store::librarySortName(settings_.librarySort), unsigned(library_.count()));
}

void App::printLdr() {
  const uint16_t raw = power_.readLdrRaw();
  Serial.printf("LDR bruto=%u filtrado=%u auto=%d alvo=%u brilho=%u nivel=%u min=%u claro=%u escuro=%u\n",
                unsigned(raw), unsigned(autoBright_.filtered()), int(settings_.autoBrightness),
                unsigned(power::ldrToBrightness(raw, autoConfig())), unsigned(display_.backlight()),
                unsigned(settings_.brightness), unsigned(settings_.autoMinPct), unsigned(settings_.ldrBright),
                unsigned(settings_.ldrDark));
}

// fonte flash|ram: A/B da fonte embutida lida da flash mapeada x copiada para a RAM (fonte.memoria). Grava
// a escolha, recarrega a fonte e, com um livro na tela, repagina (mesma página). Medir com bench/benchb.
void App::setFontMemory(bool ram) {
  settings_.fontInRam = ram;
  ctx_.settingsDirty = true;
  saveSettingsNow();
  const uint32_t t0 = micros();
  const Status st = ui::applyReadingFont(ctx_);
  const uint32_t loadUs = micros() - t0;
  if (st == Status::Ok && reader_.isOpen() && screen_ == Screen::Reader) {
    if (reader_.relayout() != Status::Ok) navigate(ui::Nav::CardError, millis());
  }
  const hal::HeapSnapshot h = hal::HeapProbe::now();
  if (st != Status::Ok) {
    Serial.printf("FONTE erro status=%u\n", unsigned(st));
  } else {
    Serial.printf("FONTE ok modo=%s fonte=%s origem=%s ram=%lu carga_us=%lu heap_free=%lu heap_big=%lu\n",
                  ram ? "ram" : "flash", readingFont_.path(), readingFont_.sourceName(),
                  (unsigned long)readingFont_.ramBytes(), (unsigned long)loadUs, (unsigned long)h.freeB,
                  (unsigned long)h.largestB);
  }
}

}  // namespace cyd::app
