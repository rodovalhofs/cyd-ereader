#include "app/App.h"
#include "ui/Intro.h"

#include <Arduino.h>
#include <esp_system.h>
#include <string.h>

#include "fw_version.h"
#include "hal/AppSlots.h"
#include "library/FolderListing.h"
#include "perf_flags.h"
#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "ui/ReadingFonts.h"
#include "ui/EpubBook.h"
#include "ui/Strings.h"
#include "ui/ThemeRuntime.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::app {
namespace {

constexpr const char* kCydDir = "/.cyd";
constexpr const char* kVersionFile = "/.cyd/VERSION";
constexpr const char* kLastBookPath = "/.cyd/last.txt";
constexpr uint16_t kBatteryLowMv = 3500;  // parâmetros provisórios (ADR-0010; ajustar na F5)
constexpr uint16_t kBatteryCriticalMv = 3300;
constexpr uint8_t kDimPct = 15;
constexpr uint32_t kPollMs = 10;  // laço ocioso (ADR-0010 §9: sem espera ativa)
// Com o dedo na tela o laço consulta a cada 2 ms (fase 1: 10 ms); a soltura é confirmada após
// reader::TapGate::kReleaseConfirmMs (10 ms) nos dois builds, e duas viradas por toque ficam a >= 120 ms
// (reader::TurnInterval) — issue #3, contra a virada dupla por repique.
constexpr uint32_t kPollDownMs = kPerfLegacy ? 10 : 2;
constexpr uint32_t kHoldToCalibrateMs = 1500;
constexpr uint32_t kCalMinIntroMs = 3000;     // instruções da calibração: serial atendida >= 3 s antes
constexpr uint32_t kTouchReleaseWaitMs = 5000;  // teto de "esperar soltar" (dedo apoiado não trava o laço)
constexpr uint32_t kDisplayErrSerialGraceMs = 30000;  // falha do display: adia o sono enquanto houver serial
constexpr uint32_t kAccidentalWakeMs = 3000;
constexpr uint32_t kLdrPeriodMs = power::AutoBrightness::kSampleMs;  // sensor de luz a 4 Hz (~0,2 ms cada)
constexpr uint32_t kPowerOffNoticeMs = 1500;
constexpr uint32_t kCpuMhz = 240, kCpuScreenOffMhz = 80;

// Tela apagada a 80 MHz, só no Leitor. A troca 240 <-> 80 refaz o PLL passando pelo cristal (APB a 40 MHz por um
// instante); nada fica no meio dela: o SPI do SD (EPUB em segundo plano) tem o callback de APB do core, que
// espera a transação acabar; a UART0 a 115200 usa o REF_TICK (fixo em 1 MHz); o som usa o APLL; o display já
// dormiu e o backlight está em 0. A Rede fica em 240 MHz: o Wi-Fi pode estar no meio de uma transferência.
void setCpuMhz(uint32_t mhz) {
  if (getCpuFrequencyMhz() == mhz) return;
  setCpuFrequencyMhz(mhz);
  Serial.printf("ENERGIA cpu=%lu MHz\n", (unsigned long)getCpuFrequencyMhz());
}

// Carga crítica numa janela inteira de leituras; sem divisor ligado a entrada flutua (não plausível) e não conta.
bool batteryCritical(hal::PowerHal& p, uint16_t dividerX1000) {
  power::BatteryGauge g(dividerX1000, kBatteryLowMv, kBatteryCriticalMv);
  power::BatteryReading r{};
  for (uint8_t i = 0; i < power::BatteryGauge::kWindow; ++i) r = g.update(p.readBatteryAdcMv());
  return r.critical && g.plausible();
}

// s -> ms saturando (Settings já limita a 86.400 s; isto só protege contra estouro do uint32).
uint32_t secondsToMs(uint32_t s) { return s > 0xFFFFFFFFu / 1000u ? 0xFFFFFFFFu : s * 1000u; }

power::PowerConfig powerConfigFrom(const store::Settings& s) {
  return power::PowerConfig{secondsToMs(s.dimAfterS), secondsToMs(s.offAfterS), secondsToMs(s.sleepAfterS)};
}

// true se o toque continua pressionado por `ms` (sai antes se soltar).
bool heldFor(hal::CydTouch& t, uint32_t ms) {
  const uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    if (!t.pressed()) return false;
    delay(10);
  }
  return true;
}

}  // namespace

App::App()
    : touch_(display_),
      settings_(store::defaultSettings()),
      policy_(powerConfigFrom(settings_)),
      battery_(settings_.batteryDividerX1000, kBatteryLowMv, kBatteryCriticalMv),
      ctx_{display_, touch_, sd_, nvs_, power_, heap_, settings_, metrics_, policy_, battery_, readingFont_},
      noCard_(ctx_),
      message_(ctx_),
      library_(ctx_),
      reader_(ctx_),
      comic_(ctx_),
      bookEnd_(ctx_),
      diag_(ctx_),
      settingsScreen_(ctx_),
      autoBright_(power::AutoBrightnessConfig{100, 2500, 10, 80}) {}

void App::setup() {
  bootStartMs_ = millis();
  Serial.begin(115200);
  heap_.mark("H0");
  ota_.setBeforeRestart(&App::beforeRestart, this);
  ota_.setSwitchHandler(&App::switchFromSerial, this);
  Serial.printf("cyd-ereader %s app=leitor slot=%s reset=%s\n", CYD_FW_BUILD, hal::apps::runningSlot(),
                hal::PowerHal::resetReasonName());

  nvs_.begin();
  power_.begin();
  pinMode(board::kTouchIrq, INPUT);
  uint16_t lowBatteryDivider = 0;
  const hal::WakeCause wake = power_.wakeCause(resume_, hasResume_, lowBatteryDivider);
  // Dormiu por carga crítica e o BOOT acordou: ainda crítica -> volta a dormir antes da tela e do cartão.
  if (lowBatteryDivider && batteryCritical(power_, lowBatteryDivider)) {
    log_w("bateria critica: dormindo de novo (so o BOOT acorda)");
    power_.deepSleep(hasResume_ ? &resume_ : nullptr, false, lowBatteryDivider);
  }
  if (hasResume_) {
    Serial.printf("SONO volta id=%08lx%08lx cap=%u off=%lu len=%u caminho=\"%s\"\n",
                  (unsigned long)(resume_.bookId >> 32), (unsigned long)resume_.bookId, unsigned(resume_.chapter),
                  (unsigned long)resume_.offset, unsigned(strlen(resume_.path)), resume_.path);
  }
  // Volta da Rede (esp_restart no outro app): biblioteca na mesma coleção, o livro aberto ou o recém-baixado.
  const handoff::Verdict iv = nvs_.takeIntent(intent_);
  hasIntent_ = iv == handoff::Verdict::Ok;
  feedback_.begin(&sd_);
  ctx_.feedback = &feedback_;
  if (hasIntent_) hasResume_ = false;
  char what[224];
  handoff::describe(intent_, what, sizeof what);
  Serial.printf("REDE volta intencao=%s %s\n", handoff::name(iv), what);

  // Guarda de boot (RNF-08): reinício por panic/WDT com livro aberto -> não reabre e marca o livro.
  store::BookId guard = 0;
  if (nvs_.bootGuard(guard)) {
    if (hal::PowerHal::lastResetPanicOrWdt()) {
      hasProblem_ = true;
      problemId_ = guard;
      log_w("guarda de boot: livro %08lx%08lx marcado como problematico", (unsigned long)(guard >> 32),
            (unsigned long)guard);
    }
    nvs_.clearBootGuard();
  }
  // Ligar = energia, reset ou o BOOT depois do "Desligar". A volta do sono (livro na RTC ou toque) e a da
  // Rede não tocam a abertura.
  coldBoot_ = !hasIntent_ && !hasResume_ && wake != hal::WakeCause::Touch;
  if (hasProblem_ && hasResume_ && resume_.bookId == problemId_) hasResume_ = false;

  // Despertar acidental (aparelho na bolsa): toque mantido -> volta a dormir só com o BOOT (ADR-0010 §10).
  if (wake == hal::WakeCause::Touch && heldFor(touch_, kAccidentalWakeMs)) {
    log_w("despertar acidental: dormindo so com o BOOT");
    power_.deepSleep(hasResume_ ? &resume_ : nullptr, false);
  }

  if (!display_.begin(hal::PanelForce(nvs_.panelForce()))) haltDisplayError();
  ui::initWidgets(display_);
  heap_.mark("H1");

  ui::loadUiFont();
  // Estruturas permanentes do EPUB (Workspace ~12 KB, pilha da tarefa de preparação) agora, com o heap ainda
  // inteiro e fora do maior bloco: abrir livros depois não fatia o maior bloco (inflate, capas).
  ui::EpubBook::reserveEarly();
  heap_.mark("H1e");
  const bool calibrated = touch_.begin(nvs_);
  ui::drawSplash(ctx_);
  display_.setBacklight(settings_.brightness);  // backlight só depois do primeiro quadro (§9)
  if (!calibrated || (touch_.pressed() && heldFor(touch_, kHoldToCalibrateMs))) runCalibration();

  sd_.setListSizes(false);  // a biblioteca não usa o tamanho: listar não abre cada arquivo
  if (mountCard()) {
    afterMount();
  } else {
    showNoCard();
  }
}

// Sem display não há tela para nada (e as faixas não existem: bandCount 0). Pisca o LED vermelho e registra
// na serial por 60 s, atendendo PING/OTA/REBOOT (gravar outro firmware); enquanto houver tráfego na serial
// (última linha há menos de 30 s) continua acordado. Depois dorme só com o BOOT (que reinicia e tenta de
// novo), para não gastar a bateria. Recuperação remota: docs/teste-hardware.md §0.3.1.
void App::haltDisplayError() {
  constexpr uint32_t kBlinkMs = 250, kBlinkForMs = 60000;
  log_e("display: falha na LovyanGFX; parado em erro (LED vermelho). BOOT reinicia.");
  pinMode(board::kLedR, OUTPUT);
  const uint8_t on = board::kLedActiveLow ? LOW : HIGH, off = board::kLedActiveLow ? HIGH : LOW;
  const uint32_t start = millis();
  for (uint32_t t = 0;; t += kBlinkMs) {
    const bool blinkDone = millis() - start >= kBlinkForMs;
    const bool serialRecent = hadSerial_ && millis() - lastSerialMs_ < kDisplayErrSerialGraceMs;
    if (blinkDone && !serialRecent) break;
    digitalWrite(board::kLedR, ((t / kBlinkMs) & 1) ? off : on);
    if (t % 5000 == 0) Serial.println("ERRO: display nao iniciou (painel? CYD_PANEL_FORCE?)");
    for (uint32_t w = 0; w < kBlinkMs; w += 10) {
      serialTick(SerialScope::OtaOnly);
      delay(10);
    }
  }
  digitalWrite(board::kLedR, off);
  power_.deepSleep(nullptr, false);
}

bool App::mountCard() {
  // Arquivos abertos não podem sobreviver a SD.end()/SD.begin(): só a fonte lida glifo a glifo do cartão
  // (modo SD) é fechada. A embutida (flash) e a cópia na RAM ficam: realocar ~40-77 KB a cada remontagem
  // fragmenta o heap. applyReadingFont só recarrega se a fonte pedida mudou.
  if (readingFont_.needsCard()) readingFont_.unload();
  feedback_.stop();  // o WAV de ligar pode estar sendo lido do cartão (begin() remonta)
  const bool ok = sd_.begin();
  if (!ok) log_w("SD: nao montou");
  return ok;
}

void App::showNoCard() {
  if (readingFont_.needsCard()) readingFont_.unload();  // flash/RAM ficam para quando o cartão voltar
  noCard_.draw();
  screen_ = Screen::NoCard;
}

void App::applySettings() {
  policy_ = power::PowerPolicy(powerConfigFrom(settings_));
  battery_ = power::BatteryGauge(settings_.batteryDividerX1000, kBatteryLowMv, kBatteryCriticalMv);
  powerState_ = policy_.onActivity(millis());
  autoBright_.setConfig(autoConfig());
  autoBright_.reset();
  lastLdrMs_ = millis() - kLdrPeriodMs;  // 1ª leitura do sensor no próximo tick
  display_.setBacklight(activeBrightness());
}

power::AutoBrightnessConfig App::autoConfig() const {
  return power::AutoBrightnessConfig{settings_.ldrBright, settings_.ldrDark, settings_.autoMinPct,
                                     settings_.brightness};
}

uint8_t App::activeBrightness() const {
  return settings_.autoBrightness && autoBright_.valid() ? autoBright_.current() : settings_.brightness;
}

void App::saveSettingsNow() {
  if (!ctx_.settingsDirty || !sd_.mounted()) return;
  if (store::saveSettings(sd_, settings_) == Status::Ok) {
    ctx_.settingsDirty = false;
    log_i("configuracoes gravadas");
  } else {
    log_w("configuracoes: falha ao gravar (fica para a proxima)");
  }
}

void App::processChanges() {
  const uint8_t c = ctx_.changes;
  ctx_.changes = 0;
  if (c & ui::chg::kPower) {
    policy_ = power::PowerPolicy(powerConfigFrom(settings_));
    powerState_ = policy_.onActivity(millis());
  }
  if (c & ui::chg::kBrightness) {
    autoBright_.setConfig(autoConfig());  // ajuste do usuário: vale na hora, sem rampa
    if (settings_.autoBrightness && !autoBright_.valid()) autoBright_.sample(ctx_.ldrRaw = power_.readLdrRaw());
    ctx_.autoPct = autoBright_.target();
  }
  if (c & (ui::chg::kBrightness | ui::chg::kPower)) applyPower(powerState_);
  if (c & ui::chg::kSave) saveSettingsNow();
}

void App::ldrTick(uint32_t nowMs) {
  if (nowMs - lastLdrMs_ < kLdrPeriodMs || tapGate_.down()) return;
  lastLdrMs_ = nowMs;
  ctx_.ldrRaw = power_.readLdrRaw();
  if (++ldrTicks_ >= 4) {
    ldrTicks_ = 0;
    if (settings_.batteryInstalled && battery_.update(power_.readBatteryAdcMv()).critical && battery_.plausible()) {
      log_w("bateria critica: dormindo (so o BOOT acorda)");
      goToSleep(true);
    }
  }
  if (settings_.autoBrightness) {
    autoBright_.sample(ctx_.ldrRaw);
    ctx_.ldrAmbient = autoBright_.ambientRaw();
    ctx_.autoPct = autoBright_.target();
  }
  if (screen_ == Screen::Settings) settingsScreen_.tick();
}

// Rampa do brilho automático: desliza até o alvo (sem degraus) enquanto a tela está ativa.
void App::rampTick(uint32_t nowMs) {
  const uint32_t dt = nowMs - lastRampMs_;
  lastRampMs_ = nowMs;
  uint8_t out = 0;
  if (settings_.autoBrightness && autoBright_.step(dt, out) && powerState_ == power::PowerState::Active)
    display_.setBacklight(out);
}

void App::loadReadingFont() {
  // Embutida (flash, padrão), cópia na RAM (fonte.memoria=ram) ou override do SD (/.cyd/fonts/leitura-<px>.vlw).
  const Status st = ui::applyReadingFont(ctx_);
  if (st == Status::Ok) {
    log_i("fonte de leitura: %s (%s, %lu glifos)", readingFont_.path(), readingFont_.sourceName(),
          (unsigned long)readingFont_.glyphCount());
  } else {
    log_w("fonte de leitura: indisponivel (status=%u)", unsigned(st));
  }
}

void App::markProblemBook() {
  store::BookProgress p{};
  if (store::loadProgress(sd_, problemId_, p) != Status::Ok) p = store::BookProgress{0, 0, 0, 0, false};
  p.problem = true;
  store::saveProgress(sd_, problemId_, p);
}

void App::afterMount(bool allowRemount) {
  sd_.mkdirs(kCydDir);
  if (!sd_.exists(kVersionFile)) store::writeAtomically(sd_, kVersionFile, reinterpret_cast<const uint8_t*>("1\n"), 2);
  const Status sst = store::loadSettings(sd_, settings_);
  if (sst == Status::NotFound) store::saveSettings(sd_, settings_);  // deixa o arquivo editável no cartão
  ctx_.settingsDirty = false;
  applySettings();
  ui::loadTheme(&sd_, settings_.theme);  // embutido + /.cyd/themes/<tema> (theme.txt e imagens opcionais)
  if (!firstMountDone_ && coldBoot_) ui::playIntro(ctx_);
  loadReadingFont();
  heap_.mark("H2");

  if (hasProblem_) {
    markProblemBook();
    hasProblem_ = false;
    message_.show(ui::str::kProblemTitle, ui::str::kProblemText, ui::Nav::Library);
    screen_ = Screen::Message;
    firstMountDone_ = true;
    hasResume_ = false;
    bootDone();
    return;
  }

  if (!firstMountDone_) {
    firstMountDone_ = true;
    if (hasIntent_) {
      hasIntent_ = false;
      if (intent_.kind == handoff::IntentKind::Book) {
        // Não recusa livro marcado: ele estava aberto (ou acabou de ser baixado) antes da troca, que é reset por
        // software; se travar agora, a guarda de boot marca e a intenção já foi apagada, então não há laço.
        openBook(intent_.path, intent_.useOffset, reader::Position{intent_.chapter, intent_.offset}, bootStartMs_);
        if (bookShown()) return;
        // Não abriu: a biblioteca fica na pasta do livro (a mensagem de erro, se houver, volta para lá).
        char* slash = strrchr(intent_.path, '/');
        if (slash && slash != intent_.path) *slash = '\0';
      }
      library_.enterFolder(intent_.path);
      if (screen_ == Screen::Message) {
        bootDone();
        return;
      }
      goLibrary(allowRemount);
      return;
    }
    // Aberturas automáticas recusam livro marcado como problemático (RNF-08).
    if (hasResume_) {
      hasResume_ = false;
      openBook(resume_.path, true, reader::Position{resume_.chapter, resume_.offset}, bootStartMs_, true);
      if (bookShown()) return;
    } else if (settings_.openLastBook) {
      char last[ui::ReaderScreen::kPathMax];
      size_t n = 0;
      if (store::readWithRecovery(sd_, kLastBookPath, reinterpret_cast<uint8_t*>(last), sizeof last - 1, n) ==
          Status::Ok) {
        last[n] = '\0';
        openBook(last, false, reader::Position{}, bootStartMs_, true);
        if (bookShown()) return;
      }
    }
  }
  library_.enterRoot();
  goLibrary(allowRemount);
}

void App::bootDone() {
  if (bootDone_) return;
  bootDone_ = true;
  metrics_.bootMs = millis() - bootStartMs_;
  heap_.mark("H3");
  Serial.printf("BOOT %lu ms\n", (unsigned long)metrics_.bootMs);
}

void App::goLibrary(bool allowRemount) {
  Status st = library_.reload(true);
  if (st == Status::IoError) {
    if (!allowRemount) {  // já remontou e falhou de novo: erro com "Tentar de novo" (toque do usuário)
      feedback_.cue(feedback::Cue::Error);
      message_.show(ui::str::kErrTitle, ui::str::kErrReadSd, ui::Nav::RetryCard);
      screen_ = Screen::Message;
      bootDone();
      return;
    }
    if (!mountCard()) {
      showNoCard();
      return;
    }
    afterMount(false);  // uma remontagem só
    return;
  }
  library_.draw();
  screen_ = Screen::Library;
  bootDone();
}

void App::closeBook() {
  reader_.close();
  comic_.close();
}

Status App::openBook(const char* path, bool useOffset, reader::Position pos, uint32_t tapMs, bool refuseProblem,
                     ui::ReaderScreen::OpenMode mode) {
  // Retorno visual imediato (M-04) enquanto o livro abre.
  auto& g = display_.gfx();
  ui::useUiFont(g, ui::pal().headerFg, ui::pal().headerTop);
  g.fillRect(0, 0, 240, ui::kHeaderH, ui::pal().headerTop);
  g.drawString(ui::str::kOpening, 6, (ui::kHeaderH - ui::uiLineHeight()) / 2);
  ui::useUiFont(g);

  const char* msg = nullptr;
  const bool comic = library::formatFromName(path) == library::BookFormat::Comic;
  if (comic) reader_.close();
  else comic_.close();
  const Status st = comic ? comic_.open(path, useOffset, pos.offset, &msg, refuseProblem)
                          : reader_.open(path, useOffset, pos, &msg, refuseProblem, mode);
  const bool normal = mode == ui::ReaderScreen::OpenMode::Normal;
  if (st == Status::Ok) {
    screen_ = comic ? Screen::Comic : Screen::Reader;
    if (normal) metrics_.open.add(millis() - tapMs);  // M-01 é do toque, não da bancada
    heap_.mark("H4");
    if (!bootDone_) {
      bootDone_ = true;  // boot que retoma direto na página: o tempo vai até a 1ª página
      metrics_.bootMs = millis() - bootStartMs_;
      Serial.printf("BOOT %lu ms (retomada)\n", (unsigned long)metrics_.bootMs);
    }
    return st;
  }
  if (!normal) return st;  // a bancada decide o que mostrar
  feedback_.cue(feedback::Cue::Error);
  message_.show(ui::str::kErrTitle, msg ? msg : ui::str::kErrOpenFile,
                st == Status::IoError ? ui::Nav::RetryCard : ui::Nav::Library);
  screen_ = Screen::Message;
  return st;
}

// Espera o toque soltar, atendendo a serial (OTA alcançável), com teto: dedo apoiado não trava o laço.
void App::waitTouchReleased(uint32_t maxMs) {
  const uint32_t t0 = millis();
  while (touch_.pressed() && millis() - t0 < maxMs) {
    serialTick(SerialScope::NoReader);
    delay(10);
  }
}

void App::runCalibration() {
  tapGate_.cancel();
  waitTouchReleased(kTouchReleaseWaitMs);  // o toque que pediu a calibração (botão ou gesto no boot)
  ui::drawCalibrationIntro(ctx_);
  if (display_.backlight() == 0) display_.setBacklight(settings_.brightness);
  // A rotina da LovyanGFX bloqueia até tocar nos 4 alvos (sem serial). Ela só começa com alguém tocando
  // na tela; até lá (e por pelo menos 3 s, o tempo de ler as instruções) a serial segue atendida:
  // PING/OTA/REBOOT e help/heap/irq. Placa sem calibração e sem ninguém por perto continua gravável.
  const uint32_t t0 = millis();
  for (;;) {
    serialTick(SerialScope::NoReader);
    if (millis() - t0 >= kCalMinIntroMs && touch_.pressed()) break;
    delay(kPollMs);
  }
  waitTouchReleased(kTouchReleaseWaitMs);  // o toque que começou não pode virar o 1º alvo
  touch_.calibrate(nvs_, ui::pal().fg, ui::pal().bg);
  // Espera soltar para o último toque da calibração não virar um "tap".
  waitTouchReleased(kTouchReleaseWaitMs);
  tapGate_.cancel();
}

void App::navigate(ui::Nav nav, uint32_t tapMs) {
  switch (nav) {
    case ui::Nav::None:
      return;
    case ui::Nav::RetryCard:
      closeBook();
      if (mountCard()) {
        afterMount();
      } else {
        showNoCard();
      }
      return;
    case ui::Nav::Library:
      closeBook();
      library_.closeMenu();
      goLibrary();
      return;
    case ui::Nav::OpenBook:
      openBook(library_.selectedPath(), false, reader::Position{}, tapMs);
      return;
    case ui::Nav::Reader:
      if (comic_.isOpen()) {  // "Voltar" do fim: o último pedaço
        if (comic_.redraw() != Status::Ok) {
          navigate(ui::Nav::CardError, tapMs);
          return;
        }
        screen_ = Screen::Comic;
      } else if (reader_.isOpen()) {
        if (reader_.applySettings() != Status::Ok) {
          navigate(ui::Nav::CardError, tapMs);
          return;
        }
        screen_ = Screen::Reader;
      } else {
        goLibrary();
      }
      return;
    case ui::Nav::Diagnostic:
      diag_.enter(reader_.isOpen(), 0, screen_ == Screen::Settings);
      screen_ = Screen::Diagnostic;
      return;
    case ui::Nav::Calibrate:
      runCalibration();
      if (screen_ == Screen::Settings) {  // Configurações > Sistema > Recalibrar: volta para lá
        settingsScreen_.draw();
        return;
      }
      diag_.enter(reader_.isOpen(), 2, diag_.fromSettings());
      screen_ = Screen::Diagnostic;
      return;
    case ui::Nav::Sleep:
      goToSleep();
    case ui::Nav::PowerOff:
      powerOff();
    case ui::Nav::Settings:
      if (screen_ == Screen::Diagnostic) {  // "Voltar" do Diagnóstico aberto por Configurações > Sistema
        settingsScreen_.draw();
        screen_ = Screen::Settings;
        return;
      }
      library_.closeMenu();
      settingsScreen_.enter(screen_ == Screen::Reader && reader_.isOpen());
      screen_ = Screen::Settings;
      return;
    case ui::Nav::SettingsDone:
      saveSettingsNow();
      if (settingsScreen_.fromReader() && reader_.isOpen()) {
        // Repagina pela âncora se o layout mudou (tamanho, margens...); senão só redesenha (cores, tema).
        if (reader_.applySettings() != Status::Ok) {
          navigate(ui::Nav::CardError, tapMs);
          return;
        }
        screen_ = Screen::Reader;
      } else {
        closeBook();
        library_.draw();
        screen_ = Screen::Library;
      }
      return;
    case ui::Nav::AutoTurn:
      if (!reader_.isOpen()) return;
      metrics_.autoTurnsDone = 0;
      metrics_.autoTurnsTarget = ui::DiagnosticScreen::kAutoTurnPages;
      metrics_.autoTurnFinished = false;
      Serial.printf("AUTOTURN inicio N=%lu periodo=%lu ms\n", (unsigned long)metrics_.autoTurnsTarget,
                    (unsigned long)ui::DiagnosticScreen::kAutoTurnPeriodMs);
      if (reader_.applySettings() != Status::Ok) {
        navigate(ui::Nav::CardError, tapMs);
        return;
      }
      screen_ = Screen::AutoTurn;
      lastAutoMs_ = millis();
      return;
    case ui::Nav::WifiBooks:
      enterNetApp(handoff::NetTarget::Networks);
      return;
    case ui::Nav::BookEnd: {
      // Fim do livro (issue #25; quadrinho, #56): marca como lido, lista a pasta do livro (o próximo e a
      // página dele na biblioteca) e mostra a tela. Só aqui: a virada normal não passa por nada disto.
      ui::BookEndInfo book;
      char title[96];
      if (comic_.isOpen()) {
        comic_.markFinished();
        book.id = comic_.bookId();
        book.path = comic_.path();
        comic_.title(title, sizeof title);
      } else {
        reader_.markFinished();
        book.id = reader_.bookId();
        book.path = reader_.path();
        reader_.bookTitle(title, sizeof title);
        book.author = reader_.bookAuthor();
        book.cover = reader_.hasCover();
      }
      book.title = title;
      feedback_.cue(feedback::Cue::BookEnd);
      bookEnd_.show(library_.locateBook(book.path), book);
      screen_ = Screen::BookEnd;
      return;
    }
    case ui::Nav::Restart: {
      const bool comic = comic_.isOpen();
      if ((comic ? comic_.restart() : reader_.restart()) != Status::Ok) {
        navigate(ui::Nav::CardError, tapMs);
        return;
      }
      screen_ = comic ? Screen::Comic : Screen::Reader;
      return;
    }
    case ui::Nav::CardError: {
      const char* msg = reader_.lastError() ? reader_.lastError() : ui::str::kErrReadSd;
      closeBook();
      feedback_.cue(feedback::Cue::Error);
      message_.show(ui::str::kErrTitle, msg, ui::Nav::RetryCard);
      screen_ = Screen::Message;
      return;
    }
  }
}

void App::handleTap(int16_t x, int16_t y, uint32_t tapMs) {
  ui::Nav nav = ui::Nav::None;
  if (!bookShown()) feedback_.cue(feedback::Cue::Tap);  // na leitura, quem avisa é a virada
  switch (screen_) {
    case Screen::NoCard: nav = noCard_.onTap(x, y); break;
    case Screen::Library: nav = library_.onTap(x, y); break;
    case Screen::Reader: nav = reader_.onTap(x, y, tapMs); break;
    case Screen::Comic: nav = comic_.onTap(x, y, tapMs); break;
    case Screen::Diagnostic: nav = diag_.onTap(x, y); break;
    case Screen::Message: nav = message_.onTap(x, y); break;
    case Screen::Settings: nav = settingsScreen_.onTap(x, y); break;
    case Screen::BookEnd: nav = bookEnd_.onTap(x, y); break;
    case Screen::AutoTurn: stopAutoTurn(false); return;
    case Screen::None: return;
  }
  navigate(nav, tapMs);
  processChanges();
}

void App::pollTouch(uint32_t nowMs) {
  bool pressed = touch_.pressed();
  int16_t x = 0, y = 0;
  bool valid = pressed && touch_.read(x, y);
  if (inj_.down) {  // toque injetado (comando "tap"): o dedo "fica" no ponto até downUntilMs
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
    case reader::TapGate::Event::None:
      if (tapGate_.down() && !holdTried_ && !swallow_ && bookShown() && nowMs - pressMs_ >= kHoldMs) {
        holdTried_ = true;
        const bool held = screen_ == Screen::Comic ? comic_.onHold() : reader_.onHold(lastX_, lastY_);
        if (held) swallow_ = true;  // a soltura não vira a página
      }
      return;
    case reader::TapGate::Event::Press: {
      pressMs_ = nowMs;
      holdTried_ = false;
      const power::PowerState before = powerState_;
      powerState_ = policy_.onActivity(nowMs);
      if (policy_.consumeWakeTouch()) swallow_ = true;  // o toque só acende a tela (RF-48)
      if (before != powerState_) applyPower(powerState_);
      if (screen_ == Screen::AutoTurn) swallow_ = false;  // o tap para a virada automática
      return;
    }
    case reader::TapGate::Event::Tap: {
      const bool swallowed = swallow_;
      swallow_ = false;
      // O tempo de virada conta do 1º instante solto (inclui a confirmação da soltura).
      if (!swallowed) handleTap(lastX_, lastY_, tapGate_.releaseMs());
      if (inj_.pending) {
        inj_.pending = false;
        Serial.printf("TAP fim x=%d y=%d engolido=%d tela=%s\n", lastX_, lastY_, int(swallowed), screenName());
      }
      return;
    }
  }
}

void App::applyPower(power::PowerState st) {
  if (st == power::PowerState::Active || st == power::PowerState::Dimmed) setCpuMhz(kCpuMhz);  // antes de desenhar
  switch (st) {
    case power::PowerState::Active:
      display_.wake();
      display_.setBacklight(activeBrightness());
      break;
    case power::PowerState::Dimmed: {
      const uint8_t b = activeBrightness();
      display_.setBacklight(b < kDimPct ? b : kDimPct);
      break;
    }
    case power::PowerState::ScreenOff:
      display_.setBacklight(0);
      display_.sleep();
      setCpuMhz(kCpuScreenOffMhz);
      break;
    case power::PowerState::DeepSleep:
      goToSleep();
  }
}

void App::stopAutoTurn(bool finished) {
  metrics_.autoTurnFinished = finished;
  if (finished) heap_.mark("H5-final");
  Serial.printf("AUTOTURN fim viradas=%lu concluida=%d reinicios=%lu\n", (unsigned long)metrics_.autoTurnsDone,
                finished, (unsigned long)hal::PowerHal::abnormalResetCount());
  reader_.flushProgress();
  diag_.enter(true, 3);  // tabela de heap com H5 / H5-final
  screen_ = Screen::Diagnostic;
}

void App::autoTurnTick(uint32_t nowMs) {
  if (nowMs - lastAutoMs_ < ui::DiagnosticScreen::kAutoTurnPeriodMs) return;
  lastAutoMs_ = nowMs;
  const power::PowerState before = powerState_;
  powerState_ = policy_.onActivity(nowMs);  // mantém a tela acesa durante o teste
  policy_.consumeWakeTouch();               // não foi toque: não pode engolir o próximo tap
  if (before != powerState_) applyPower(powerState_);
  const Status st = reader_.autoTurnStep();
  if (st != Status::Ok) {
    log_w("virada automatica: status=%u", unsigned(st));
    navigate(ui::Nav::CardError, nowMs);
    return;
  }
  const uint32_t n = ++metrics_.autoTurnsDone;
  if (n == 10) heap_.mark("H5@10");  // referência do M-09
  if (n % 100 == 0) heap_.mark("H5");
  if (n >= metrics_.autoTurnsTarget) stopAutoTurn(true);
}

void App::goToSleep(bool lowBattery) {
  confirmImageOnce();  // chegou ao "Dormir": a imagem funciona (rollback do OTA)
  hal::RtcResume r{};
  const bool has = reader_.isOpen() || comic_.isOpen();
  if (comic_.isOpen()) {
    r.bookId = comic_.bookId();
    r.offset = comic_.tile();  // quadrinho: o pedaço (capítulo 0)
    strncpy(r.path, comic_.path(), sizeof r.path - 1);
  } else if (has) {
    r.bookId = reader_.bookId();
    const reader::Position pos = reader_.position();
    r.chapter = pos.chapter;  // EPUB: capítulo no spine (TXT: 0)
    r.offset = pos.offset;
    strncpy(r.path, reader_.path(), sizeof r.path - 1);
  }
  if (!lowBattery) feedback_.cue(feedback::Cue::Sleep);  // carga crítica: motor e alto-falante não, a gravação sim
  closeBook();  // grava o progresso e apaga a guarda de boot (ADR-0010 §11)
  saveSettingsNow();
  heap_.mark("H6");
  display_.setBacklight(0);
  display_.sleep();
  // O toque precisa estar solto, senão o ext0 (GPIO36 baixo) acorda na hora.
  const uint32_t t0 = millis();
  while (touch_.pressed() && millis() - t0 < 5000) delay(10);
  delay(100);
  touch_.prepareForDeepSleep();
  // A leitura forçada do prepareForDeepSleep pode deixar o PENIRQ baixo por instantes: espera subir antes
  // de decidir o ext0 (baixo aqui desligaria o despertar pelo toque).
  const uint32_t t1 = millis();
  while (touch_.pressed() && millis() - t1 < 50) delay(1);
  readingFont_.unload();
  feedback_.waitIdle(1000);
  feedback_.stop();
  sd_.end();
  power_.deepSleep(has ? &r : nullptr, !lowBattery && !touch_.pressed(),
                   lowBattery ? settings_.batteryDividerX1000 : 0);
}

void App::powerOff() {
  confirmImageOnce();  // chegou ao "Desligar": a imagem funciona (rollback do OTA)
  feedback_.cue(feedback::Cue::Sleep);
  closeBook();     // grava o progresso e apaga a guarda de boot
  saveSettingsNow();
  auto& g = display_.gfx();
  ui::clearScreen(g);
  ui::drawHeader(g, ui::str::kPowerOffTitle);
  ui::useUiFont(g);
  ui::drawWrapped(g, ui::str::kPowerOffText, 16, 130, 208, 1);
  if (display_.backlight() == 0) display_.setBacklight(activeBrightness());
  delay(kPowerOffNoticeMs);
  display_.setBacklight(0);
  display_.sleep();
  touch_.prepareForDeepSleep();
  readingFont_.unload();
  feedback_.waitIdle(1000);
  feedback_.stop();
  sd_.end();
  log_i("desligado: so o BOOT/RST liga de novo");
  power_.deepSleep(nullptr, false);  // sem ext0 no toque: só o BOOT (ext1, GPIO0) ou o RST
}

void App::confirmImageOnce() {
  if (imageConfirmed_) return;
  imageConfirmed_ = true;
  SerialOta::confirmRunningImage();
}

void App::tick() {
  const uint32_t now = millis();
  serialTick();
  pollTouch(now);
  if (screen_ == Screen::AutoTurn) {
    autoTurnTick(now);
    confirmImageOnce();
    return;
  }
  // idle: tela de leitura sem dedo na tela -> o leitor pode calcular as páginas anteriores antes da hora.
  if (reader_.isOpen()) reader_.tick(now, screen_ == Screen::Reader && !tapGate_.down() && !inj_.down);
  comic_.tick(now);
  ldrTick(now);
  rampTick(now);
  const power::PowerState st = policy_.tick(now);
  if (st != powerState_) {
    powerState_ = st;
    applyPower(st);
  }
  confirmImageOnce();  // 1º tick completo: a imagem OTA nova é validada (senão o bootloader volta à anterior)
  // Sem espera ativa (ADR-0010 §9); mais rápido com o dedo na tela.
  delay(tapGate_.down() ? kPollDownMs : kPollMs);
}

// ---- Rede (fase 3, 0.7.0): o outro firmware da placa ------------------------------------------------

handoff::RestartIntent App::originIntent() const {
  handoff::RestartIntent in{};
  if (comic_.isOpen()) {
    in.kind = handoff::IntentKind::Book;
    in.useOffset = true;
    in.offset = comic_.tile();
    strlcpy(in.path, comic_.path(), sizeof in.path);
  } else if (reader_.isOpen()) {
    in.kind = handoff::IntentKind::Book;
    in.useOffset = true;
    const reader::Position pos = reader_.position();
    in.chapter = pos.chapter;
    in.offset = pos.offset;
    strlcpy(in.path, reader_.path(), sizeof in.path);
  } else {
    in.kind = handoff::IntentKind::Library;
    strlcpy(in.path, library_.folder(), sizeof in.path);
  }
  return in;
}

void App::enterNetApp(handoff::NetTarget t) {
  // Confere antes de mexer em qualquer coisa: sem a Rede no outro slot, mensagem e nada mais.
  const hal::apps::SlotInfo o = hal::apps::other();
  if (o.role != hal::apps::Role::Net) {
    library_.closeMenu();
    message_.show(ui::str::kNetAppTitle, ui::str::kNetAppMissing, ui::Nav::Library);
    screen_ = Screen::Message;
    Serial.printf("APP FAIL %s\n", o.hasImage ? "outro_firmware" : "ausente");
    return;
  }
  auto& g = display_.gfx();
  ui::drawHeader(g, ui::str::kNetTitle);
  ui::useUiFont(g);
  g.fillRect(0, ui::kHeaderH, ui::kScreenW, ui::kScreenH - ui::kHeaderH, ui::pal().bg);
  ui::drawCentered(g, ui::str::kNetOpening, 140);
  handoff::RestartIntent in = originIntent();
  in.netTarget = t;
  closeBook();  // grava o progresso e apaga a guarda de boot
  library_.closeMenu();
  saveSettingsNow();
  nvs_.saveIntent(in);
  confirmImageOnce();
  readingFont_.unload();
  feedback_.stop();
  sd_.end();
  const char* why = hal::apps::switchTo(hal::apps::Role::Net);  // só volta em erro
  handoff::RestartIntent drop;
  nvs_.takeIntent(drop);  // a intenção não vale para este app
  Serial.printf("APP FAIL %s\n", why);
  if (mountCard()) {
    afterMount();
  } else {
    showNoCard();
  }
  message_.show(ui::str::kNetAppTitle, ui::str::kNetAppInvalid, ui::Nav::Library);
  screen_ = Screen::Message;
}

const char* App::switchFromSerial(void* self, uint8_t role) {
  App* app = static_cast<App*>(self);
  if (hal::apps::Role(role) != hal::apps::Role::Net) return "papel";
  if (app->screen_ == Screen::AutoTurn) return "ocupado";
  handoff::RestartIntent in = app->originIntent();
  in.netTarget = handoff::NetTarget::Networks;
  app->closeBook();
  app->saveSettingsNow();
  app->nvs_.saveIntent(in);
  const char* why = hal::apps::switchTo(hal::apps::Role::Net);
  handoff::RestartIntent drop;
  app->nvs_.takeIntent(drop);
  if (app->bookShown()) app->goLibrary();  // o livro foi fechado
  return why;
}

}  // namespace cyd::app
