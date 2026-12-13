#include "app/NetApp.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include <new>

#include "board_cyd2usb.h"
#include "diag/ShotCodec.h"
#include "fw_version.h"
#include "hal/AppSlots.h"
#include "hal/WallClock.h"
#include "ui/Strings.h"
#include "ui/ThemeRuntime.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::app {
namespace {

constexpr uint16_t kBatteryLowMv = 3500;  // os mesmos do Leitor (só para montar o UiContext)
constexpr uint16_t kBatteryCriticalMv = 3300;
constexpr uint8_t kDimPct = 15;
constexpr uint32_t kPollMs = 10;
constexpr uint32_t kPollDownMs = 2;
constexpr uint32_t kFatalBackMs = 4000;  // sem cartão/toque/memória: mostra o motivo e volta ao Leitor

uint32_t secondsToMs(uint32_t s) { return s > 0xFFFFFFFFu / 1000u ? 0xFFFFFFFFu : s * 1000u; }

power::PowerConfig powerConfigFrom(const store::Settings& s) {
  return power::PowerConfig{secondsToMs(s.dimAfterS), secondsToMs(s.offAfterS), secondsToMs(s.sleepAfterS)};
}

bool printable(const char* s) {
  for (; *s; ++s)
    if (uint8_t(*s) < 0x20 && *s != '\t') return false;
  return true;
}

netmode::Target targetFrom(handoff::NetTarget t) {
  switch (t) {
    case handoff::NetTarget::Catalogs: return netmode::Target::Catalogs;
    case handoff::NetTarget::Receive: return netmode::Target::Receive;
    case handoff::NetTarget::Networks:
    case handoff::NetTarget::None: break;
  }
  return netmode::Target::Networks;
}

}  // namespace

NetApp::NetApp()
    : touch_(display_),
      settings_(store::defaultSettings()),
      policy_(powerConfigFrom(settings_)),
      battery_(settings_.batteryDividerX1000, kBatteryLowMv, kBatteryCriticalMv),
      ctx_{display_, touch_, sd_, nvs_, power_, heap_, settings_, metrics_, policy_, battery_, readingFont_} {}

void NetApp::setup() {
  const uint32_t bootStartMs = millis();
  Serial.begin(115200);
  // A Rede não vibra: o pino do motor fica em baixo (solto, o módulo liga sozinho).
  pinMode(board::kVibeMotor, OUTPUT);
  digitalWrite(board::kVibeMotor, LOW);
  heap_.mark("H0");
  // A Rede chegou ao setup: valida a imagem (rollback) e devolve o boot ao Leitor, nesta ordem (o
  // mark_valid age sobre a entrada do otadata da Rede, que o set_boot_partition substitui).
  SerialOta::confirmRunningImage();
  const bool readerBoot = hal::apps::makeOtherBoot(hal::apps::Role::Reader);
  ota_.setBeforeRestart(&NetApp::beforeRestart, this);
  ota_.setSwitchHandler(&NetApp::switchFromSerial, this);
  Serial.printf("cyd-ereader %s app=rede slot=%s reset=%s boot_leitor=%d\n", CYD_FW_BUILD, hal::apps::runningSlot(),
                hal::PowerHal::resetReasonName(), int(readerBoot));

  nvs_.begin();
  power_.begin();
  pinMode(board::kTouchIrq, INPUT);
  handoff::RestartIntent in;
  const handoff::Verdict iv = nvs_.takeIntent(in);
  const handoff::NetTarget target = iv == handoff::Verdict::Ok ? in.netTarget : handoff::NetTarget::None;
  origin_ = handoff::exitIntent(iv, in);
  char what[224];
  handoff::describe(origin_, what, sizeof what);
  Serial.printf("REDE entrada intencao=%s tela=%s volta %s\n", handoff::name(iv), handoff::name(target), what);

  if (!display_.begin(hal::PanelForce(nvs_.panelForce()))) haltDisplayError();
  displayOk_ = true;
  ui::initWidgets(display_);
  heap_.mark("H1");
  ui::loadUiFont();
  const bool calibrated = touch_.begin(nvs_);
  const bool card = sd_.begin(3);  // downloads e envio: um arquivo por vez (+ settings e catálogos)
  if (card) store::loadSettings(sd_, settings_);
  policy_ = power::PowerPolicy(powerConfigFrom(settings_));
  powerState_ = policy_.onActivity(millis());
  // Cores do tema (theme.txt); as imagens do tema não: a RAM fica para o TLS.
  ui::loadTheme(card ? &sd_ : nullptr, settings_.theme);
  ui::releaseThemeResources();
  display_.releaseSecondBand();  // os widgets desenham direto; a 2ª faixa (19,2 KB) volta ao heap
  auto& g = display_.gfx();
  ui::drawHeader(g, ui::str::kNetTitle);
  ui::useUiFont(g);
  g.fillRect(0, ui::kHeaderH, ui::kScreenW, ui::kScreenH - ui::kHeaderH, ui::pal().bg);
  ui::drawCentered(g, ui::str::kNetPreparing, 140);
  display_.setBacklight(settings_.brightness);
  heap_.mark("H7");  // Rede pronta, Wi-Fi ainda desligado
  metrics_.bootMs = millis() - bootStartMs;
  Serial.printf("BOOT %lu ms (rede)\n", (unsigned long)metrics_.bootMs);

  if (!calibrated) {
    showFatal(ui::str::kNetNeedCalibration);
    return;
  }
  if (!card) {
    showFatal(ui::str::kNetNeedCard);
    return;
  }
  net_ = new (std::nothrow) NetMode(ctx_, CYD_FW_VERSION);
  const char* why = net_ ? net_->begin(targetFrom(target)) : ui::str::kNetNoMemory;
  if (why) {
    // Sem o NetMode, a mensagem volta sozinha ao Leitor (kFatalBackMs); com ele, a tela ficava presa.
    delete net_;
    net_ = nullptr;
    showFatal(why);
    return;
  }
}

// Sem display: atende a serial (PING/OTA/REBOOT/APP) por 60 s e dorme; o despertar já cai no Leitor.
void NetApp::haltDisplayError() {
  log_e("display: falha na LovyanGFX (rede)");
  const uint32_t start = millis();
  while (millis() - start < 60000) {
    serialTick(true);
    delay(10);
  }
  power_.deepSleep(nullptr, false);
}

void NetApp::showFatal(const char* text) {
  fatal_ = text;
  fatalMs_ = millis();
  drawFatal();
  Serial.printf("REDE erro=\"%s\"\n", text);
}

void NetApp::drawFatal() {
  auto& g = display_.gfx();
  ui::drawHeader(g, ui::str::kNetTitle);
  ui::useUiFont(g);
  g.fillRect(0, ui::kHeaderH, ui::kScreenW, ui::kScreenH - ui::kHeaderH, ui::pal().bg);
  ui::drawWrapped(g, fatal_ ? fatal_ : "", 16, 110, 208, 1);
}

// Volta ao Leitor: a intenção (a origem, ou o livro recém-baixado) e a troca de slot. Só volta em erro (Leitor
// ausente ou inválido): a mensagem fica na tela e o toque tenta de novo; a serial segue atendida (OTA).
void NetApp::leave(bool openDownloaded) {
  auto& g = display_.gfx();
  ui::drawHeader(g, ui::str::kNetTitle);
  ui::useUiFont(g);
  g.fillRect(0, ui::kHeaderH, ui::kScreenW, ui::kScreenH - ui::kHeaderH, ui::pal().bg);
  ui::drawCentered(g, ui::str::kNetLeaving, 140);
  handoff::RestartIntent in = origin_;
  if (openDownloaded && net_ && net_->bookToOpen()[0]) {
    in = handoff::RestartIntent{};
    in.kind = handoff::IntentKind::Book;
    strlcpy(in.path, net_->bookToOpen(), sizeof in.path);
  }
  if (net_) net_->shutdown();
  sd_.end();
  nvs_.saveIntent(in);
  const char* why = hal::apps::switchTo(hal::apps::Role::Reader);  // só volta em erro
  handoff::RestartIntent drop;
  nvs_.takeIntent(drop);
  Serial.printf("APP FAIL %s\n", why);
  sd_.begin(3);
  leaving_ = true;
  showFatal(ui::str::kReaderMissing);
}

void NetApp::netTick(uint32_t nowMs) {
  if (!net_ || fatal_) return;
  net_->tick(nowMs);
  if (net_->takeSwallow()) tapGate_.cancel();
  if (net_->takeActivity()) {  // tráfego (envio, download) conta como atividade: a tela não apaga no meio
    const power::PowerState before = powerState_;
    powerState_ = policy_.onActivity(millis());
    policy_.consumeWakeTouch();
    if (before != powerState_) applyPower(powerState_);
  }
  switch (net_->exitRequest()) {
    case NetMode::Exit::None: return;
    case NetMode::Exit::Leave: leave(false); return;
    case NetMode::Exit::ReadBook: leave(true); return;
  }
}

void NetApp::handleTap(int16_t x, int16_t y) {
  if (fatal_) {
    if (leaving_ || !net_) {
      fatal_ = nullptr;
      leave(false);  // tenta voltar ao Leitor de novo
    }
    return;
  }
  if (!net_) return;
  net_->onTap(x, y);
  netTick(millis());
}

void NetApp::pollTouch(uint32_t nowMs) {
  bool pressed = displayOk_ && touch_.pressed();
  int16_t x = 0, y = 0;
  bool valid = pressed && touch_.read(x, y);
  if (inj_.down) {
    if (int32_t(nowMs - inj_.downUntilMs) < 0) {
      pressed = valid = true;
      x = inj_.x;
      y = inj_.y;
    } else {
      inj_.down = false;
    }
  }
  if (valid) {
    lastX_ = x;
    lastY_ = y;
  }
  switch (tapGate_.sample(pressed, valid, nowMs)) {
    case reader::TapGate::Event::None: return;
    case reader::TapGate::Event::Press: {
      const power::PowerState before = powerState_;
      powerState_ = policy_.onActivity(nowMs);
      if (policy_.consumeWakeTouch()) swallow_ = true;  // o toque só acende a tela
      if (before != powerState_) applyPower(powerState_);
      return;
    }
    case reader::TapGate::Event::Tap: {
      const bool swallowed = swallow_;
      swallow_ = false;
      if (!swallowed) handleTap(lastX_, lastY_);
      if (inj_.pending) {
        inj_.pending = false;
        Serial.printf("TAP fim x=%d y=%d engolido=%d tela=%s\n", lastX_, lastY_, int(swallowed), screenName());
      }
      return;
    }
  }
}

void NetApp::applyPower(power::PowerState st) {
  switch (st) {
    case power::PowerState::Active:
      display_.wake();
      display_.setBacklight(settings_.brightness);
      break;
    case power::PowerState::Dimmed:
      display_.setBacklight(settings_.brightness < kDimPct ? settings_.brightness : kDimPct);
      break;
    case power::PowerState::ScreenOff:
      display_.setBacklight(0);
      display_.sleep();
      break;
    case power::PowerState::DeepSleep: goToSleep();
  }
}

// Dormir na Rede: rádio e servidor desligados; o despertar (toque ou BOOT) já cai no Leitor, que é o boot.
void NetApp::goToSleep() {
  if (net_) net_->shutdown();
  heap_.mark("H6");
  display_.setBacklight(0);
  display_.sleep();
  const uint32_t t0 = millis();
  while (touch_.pressed() && millis() - t0 < 5000) delay(10);
  delay(100);
  touch_.prepareForDeepSleep();
  const uint32_t t1 = millis();
  while (touch_.pressed() && millis() - t1 < 50) delay(1);
  sd_.end();
  power_.deepSleep(nullptr, !touch_.pressed());
}

void NetApp::tick() {
  const uint32_t now = millis();
  serialTick();
  pollTouch(now);
  netTick(now);
  const power::PowerState st = policy_.tick(now);
  if (st != powerState_) {
    powerState_ = st;
    applyPower(st);
  }
  const bool busy = net_ && !fatal_ && net_->busy();
  delay(busy ? 1 : (tapGate_.down() ? kPollDownMs : kPollMs));
  // Sem NetMode (sem cartão, sem calibração, sem memória): volta sozinho ao Leitor depois de mostrar o motivo.
  if (fatal_ && !leaving_ && !net_ && millis() - fatalMs_ >= kFatalBackMs) {
    fatal_ = nullptr;
    leave(false);
  }
}

// ---- serial: OTA + console da Rede ------------------------------------------------------------------

void NetApp::beforeRestart(void* self) {
  NetApp* app = static_cast<NetApp*>(self);
  if (app->net_) app->net_->shutdown();
}

const char* NetApp::switchFromSerial(void* self, uint8_t role) {
  NetApp* app = static_cast<NetApp*>(self);
  if (hal::apps::Role(role) != hal::apps::Role::Reader) return "papel";
  if (app->net_) app->net_->shutdown();
  app->sd_.end();
  app->nvs_.saveIntent(app->origin_);
  const char* why = hal::apps::switchTo(hal::apps::Role::Reader);
  handoff::RestartIntent drop;
  app->nvs_.takeIntent(drop);
  app->sd_.begin(3);
  app->leaving_ = true;
  app->showFatal(ui::str::kReaderMissing);
  return why;
}

void NetApp::noteSerialActivity() {
  if (!displayOk_) return;
  const power::PowerState before = powerState_;
  powerState_ = policy_.onActivity(millis());
  policy_.consumeWakeTouch();
  if (before != powerState_) applyPower(powerState_);
}

void NetApp::serialTick(bool otaOnly) {
  while (Serial.available() > 0) {
    if (!serialIn_.push(char(Serial.read()))) continue;
    const char* line = serialIn_.line();
    if (!*line) continue;
    noteSerialActivity();
    if (ota_.handleLine(line, serialIn_.endedWithCr())) {  // PING / OTA / REBOOT / APP
      noteSerialActivity();
      continue;
    }
    if (otaOnly) {
      if (printable(line)) Serial.println("ERRO display falhou: so PING | OTA | REBOOT | APP");
      continue;
    }
    const bool secret = diag::isSecretLine(line);  // "wifi join": nunca ecoar; apagar depois
    diag::Command c;
    if (!diag::parseCommand(line, c)) {
      if (secret) Serial.println("ERRO comando wifi (digite help)");
      else if (printable(line)) Serial.printf("ERRO comando '%s' (digite help)\n", line);
      if (secret) serialIn_.wipe();
      continue;
    }
    if (secret) serialIn_.wipe();
    runCommand(c);
    diag::wipeCommand(c);
  }
}

void NetApp::runCommand(diag::Command& c) {
  switch (c.kind) {
    case diag::CmdKind::None:
    case diag::CmdKind::Unknown: return;
    case diag::CmdKind::Help:
      Serial.println(
          "comandos (Rede): wifi scan|status|join|forget | net get <url> | opds <url> [n] | recv on|off | hora "
          "[<epoch>] | heap | irq | sleep | tap <x> <y> | shot | help");
      Serial.println("  wifi scan: redes visiveis; wifi status: estado, IP, sinal, hora");
      Serial.println("  wifi join <ssid> [senha]: so para testes; conecta e salva (SSID com espaco entre aspas;");
      Serial.println("    a senha e o resto da linha). A linha nunca e ecoada nem registrada");
      Serial.println("  wifi forget <ssid>: esquece a rede salva (NVS)");
      Serial.println("  net get <url>: baixa sem gravar; status, bytes, tempo e heap minimo durante o TLS");
      Serial.println("  opds <url> [n]: le o feed e lista as n primeiras entradas (padrao 10, ate 32)");
      Serial.println("  recv on: servidor de envio pelo Wi-Fi (http://<ip>/); recv off: volta ao Leitor");
      Serial.println("  hora [<epoch>]: mostra/acerta o relogio (o NTP acerta ao conectar; horario de Brasilia)");
      Serial.println("  OTA: PING | OTA <bytes> <md5> [leitor|rede] | REBOOT | APP leitor|rede (tools/ota/serial_ota.py)");
      Serial.println("  bench/put/fonte/glifos/bm/lib/ldr: so no Leitor (APP leitor)");
      return;
    case diag::CmdKind::Heap: printHeap(); return;
    case diag::CmdKind::Irq:
      Serial.printf("IRQ gpio36=%d pressionado=%d calibrado=%d\n", digitalRead(board::kTouchIrq),
                    int(touch_.pressed()), int(touch_.calibrated()));
      return;
    case diag::CmdKind::Sleep:
      Serial.println("SLEEP ok (acorda no Leitor, pelo toque ou pelo BOOT)");
      goToSleep();
    case diag::CmdKind::Tap: injectTap(c.x, c.y); return;
    case diag::CmdKind::Shot: runShot(); return;
    case diag::CmdKind::Clock: {
      if (c.setClock) {
        struct timeval tv{};
        tv.tv_sec = time_t(c.epoch);
        settimeofday(&tv, nullptr);
        hal::wallclock::applyTimezone();
      }
      char hhmm[6];
      const bool valid = hal::wallclock::hhmm(hhmm, sizeof hhmm);
      // ntp=1: a hora veio do NTP e o TLS confere a validade do certificado (NetTransport::certDatesOk).
      Serial.printf("HORA ok valida=%d agora=%s epoch=%lu ntp=%d\n", int(valid), valid ? hhmm : "-",
                    (unsigned long)time(nullptr), int(hal::WifiHal::clockSynced()));
      return;
    }
    case diag::CmdKind::Wifi:
      if (!net_ || fatal_) {
        Serial.println("WIFI erro=rede_indisponivel");
        return;
      }
      switch (c.wifiOp) {
        case diag::WifiOp::Status: net_->cmdStatus(); return;
        case diag::WifiOp::Forget: net_->cmdForget(c.ssid); return;
        case diag::WifiOp::Scan: net_->cmdScan(); return;
        case diag::WifiOp::Join: net_->cmdJoin(c.ssid, c.secret); return;
      }
      return;
    case diag::CmdKind::NetGet:
      if (net_ && !fatal_) net_->cmdGet(c.url);
      else Serial.println("NET erro=rede_indisponivel");
      return;
    case diag::CmdKind::Opds:
      if (net_ && !fatal_) net_->cmdOpds(c.url, c.count);
      else Serial.println("OPDS erro=rede_indisponivel");
      return;
    case diag::CmdKind::Recv:
      if (!c.on) {
        Serial.println("RECV desligando: voltando ao Leitor");
        leave(false);
        return;
      }
      if (net_ && !fatal_) net_->cmdReceive();
      else Serial.println("RECV erro=rede_indisponivel");
      return;
    case diag::CmdKind::Bench:
    case diag::CmdKind::BenchBack:
    case diag::CmdKind::Put:
    case diag::CmdKind::Ldr:
    case diag::CmdKind::Font:
    case diag::CmdKind::Glyphs:
    case diag::CmdKind::Bookmark:
    case diag::CmdKind::Library:
      Serial.println("ERRO comando do Leitor: a Rede nao tem o leitor (APP leitor troca de firmware)");
      return;
  }
}

void NetApp::printHeap() {
  for (uint8_t i = 0; i < heap_.count(); ++i) {
    const hal::HeapSnapshot& s = heap_.at(i);
    Serial.printf("HEAP %s free=%lu min=%lu big=%lu t=%lu\n", heap_.idAt(i), (unsigned long)s.freeB,
                  (unsigned long)s.minFreeB, (unsigned long)s.largestB, (unsigned long)s.atMs);
  }
  const hal::HeapSnapshot s = hal::HeapProbe::now();
  // free8: só a RAM endereçável por byte (MALLOC_CAP_8BIT), a que o Wi-Fi e o TLS usam; "free" soma também a IRAM
  // de 32 bits (~36 KB que nunca servem a esses buffers). Sem "min8" de propósito: o mínimo do IDF soma o mínimo de
  // CADA região, de momentos diferentes, e a montagem do SD segura o maior bloco de propósito (SdFileSystem) — a
  // soma dá ~2,4 KB sem o heap ter chegado perto disso (medido em 07/12/2026: ver o mínimo local no net get).
  // pilha_min: o menor espaço livre (bytes) que a pilha do laço já teve; o handshake TLS roda nela.
  Serial.printf("HEAP agora free=%lu min=%lu big=%lu free8=%lu t=%lu app=rede tema=%s pilha_min=%u\n",
                (unsigned long)s.freeB, (unsigned long)s.minFreeB, (unsigned long)s.largestB,
                (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned long)s.atMs, ui::activeTheme().id,
                unsigned(uxTaskGetStackHighWaterMark(nullptr)));
}

const char* NetApp::screenName() const {
  if (fatal_) return "rede_mensagem";
  return net_ ? net_->viewName() : "rede";
}

void NetApp::injectTap(int16_t x, int16_t y) {
  constexpr uint32_t kInjectDownMs = 40;
  if (!displayOk_) {
    Serial.println("TAP erro=sem_tela");
    return;
  }
  if (inj_.down || inj_.pending) {
    Serial.println("TAP erro=ocupado (toque anterior em andamento)");
    return;
  }
  if (tapGate_.down()) tapGate_.cancel();
  inj_.x = x;
  inj_.y = y;
  inj_.down = true;
  inj_.pending = true;
  inj_.downUntilMs = millis() + kInjectDownMs;
  Serial.printf("TAP ok x=%d y=%d tela=%s\n", x, y, screenName());
}

// Mesmo protocolo do Leitor (AppConsole.cpp): 8 faixas de 240x40 no buffer da faixa 0, linhas RLE em base64.
void NetApp::runShot() {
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
    if (fatal_ || !net_) drawFatal();
    else net_->draw();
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
  noteSerialActivity();
}

}  // namespace cyd::app
