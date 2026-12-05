#include "app/App.h"

#include <Arduino.h>
#include <string.h>

#include "store/AtomicWrite.h"
#include "store/BookFiles.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::app {
namespace {

constexpr const char* kCydDir = "/.cyd";
constexpr const char* kFontsDir = "/.cyd/fonts";
constexpr const char* kVersionFile = "/.cyd/VERSION";
constexpr const char* kLastBookPath = "/.cyd/last.txt";
constexpr const char* kFallbackFont = "literata-20.vlw";  // nome gerado em data/fonts
constexpr uint16_t kBatteryLowMv = 3500;                  // parâmetros provisórios (ADR-0010; ajustar na F5)
constexpr uint16_t kBatteryCriticalMv = 3300;
constexpr uint8_t kDimPct = 15;
constexpr uint32_t kPollMs = 10;
constexpr uint32_t kHoldToCalibrateMs = 1500;
constexpr uint32_t kAccidentalWakeMs = 3000;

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
      diag_(ctx_) {}

void App::setup() {
  bootStartMs_ = millis();
  Serial.begin(115200);
  heap_.mark("H0");
  Serial.printf("cyd-ereader %s reset=%s\n", CYD_FW_VERSION, hal::PowerHal::resetReasonName());

  nvs_.begin();
  power_.begin();
  pinMode(board::kTouchIrq, INPUT);
  const hal::WakeCause wake = power_.wakeCause(resume_, hasResume_);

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
  if (hasProblem_ && hasResume_ && resume_.bookId == problemId_) hasResume_ = false;

  // Despertar acidental (aparelho na bolsa): toque mantido -> volta a dormir só com o BOOT (ADR-0010 §10).
  if (wake == hal::WakeCause::Touch && heldFor(touch_, kAccidentalWakeMs)) {
    log_w("despertar acidental: dormindo so com o BOOT");
    power_.deepSleep(hasResume_ ? &resume_ : nullptr, false);
  }

  if (!display_.begin(hal::PanelForce(nvs_.panelForce()))) haltDisplayError();
  heap_.mark("H1");

  ui::loadUiFont();
  const bool calibrated = touch_.begin(nvs_);
  ui::drawSplash(ctx_);
  display_.setBacklight(settings_.brightness);  // backlight só depois do primeiro quadro (§9)
  if (!calibrated || (touch_.pressed() && heldFor(touch_, kHoldToCalibrateMs))) runCalibration();

  if (mountCard()) {
    afterMount();
  } else {
    showNoCard();
  }
}

// Sem display não há tela para nada (e as faixas não existem: bandCount 0). Pisca o LED vermelho e registra
// na serial por 60 s; depois dorme só com o BOOT (que reinicia e tenta de novo), para não gastar a bateria.
void App::haltDisplayError() {
  constexpr uint32_t kBlinkMs = 250, kBlinkForMs = 60000;
  log_e("display: falha na LovyanGFX; parado em erro (LED vermelho). BOOT reinicia.");
  pinMode(board::kLedR, OUTPUT);
  const uint8_t on = board::kLedActiveLow ? LOW : HIGH, off = board::kLedActiveLow ? HIGH : LOW;
  for (uint32_t t = 0; t < kBlinkForMs; t += kBlinkMs) {
    digitalWrite(board::kLedR, ((t / kBlinkMs) & 1) ? off : on);
    if (t % 5000 == 0) Serial.println("ERRO: display nao iniciou (painel? CYD_PANEL_FORCE?)");
    delay(kBlinkMs);
  }
  digitalWrite(board::kLedR, off);
  power_.deepSleep(nullptr, false);
}

bool App::mountCard() {
  // Arquivos abertos não podem sobreviver a SD.end()/SD.begin(): fecha a fonte de leitura antes.
  readingFont_.unload();
  const bool ok = sd_.begin();
  if (!ok) log_w("SD: nao montou");
  return ok;
}

void App::showNoCard() {
  readingFont_.unload();
  noCard_.draw();
  screen_ = Screen::NoCard;
}

void App::applySettings() {
  policy_ = power::PowerPolicy(powerConfigFrom(settings_));
  battery_ = power::BatteryGauge(settings_.batteryDividerX1000, kBatteryLowMv, kBatteryCriticalMv);
  powerState_ = policy_.onActivity(millis());
  display_.setBacklight(settings_.brightness);
}

void App::loadReadingFont() {
  char path[96];
  snprintf(path, sizeof path, "%s/%s", kFontsDir, settings_.readingFont);
  Status st = readingFont_.load(sd_, path);
  if (st == Status::NotFound) {
    snprintf(path, sizeof path, "%s/%s", kFontsDir, kFallbackFont);
    st = readingFont_.load(sd_, path);
  }
  if (st == Status::NotFound) {
    // Último recurso: o primeiro .vlw da pasta.
    struct Ctx {
      char name[64];
    } c{{0}};
    sd_.list(
        kFontsDir,
        [](const store::DirEntry& e, void* p) {
          const size_t n = strlen(e.name);
          if (!e.isDir && n > 4 && n < 64 && strcasecmp(e.name + n - 4, ".vlw") == 0) {
            strcpy(static_cast<Ctx*>(p)->name, e.name);
            return false;
          }
          return true;
        },
        &c);
    if (c.name[0]) {
      snprintf(path, sizeof path, "%s/%s", kFontsDir, c.name);
      st = readingFont_.load(sd_, path);
    }
  }
  if (st == Status::Ok) {
    log_i("fonte de leitura: %s (%lu glifos)", path, (unsigned long)readingFont_.glyphCount());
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
  sd_.mkdirs(kFontsDir);
  if (!sd_.exists(kVersionFile)) store::writeAtomically(sd_, kVersionFile, reinterpret_cast<const uint8_t*>("1\n"), 2);
  const Status sst = store::loadSettings(sd_, settings_);
  if (sst == Status::NotFound) store::saveSettings(sd_, settings_);  // deixa o arquivo editável no cartão
  applySettings();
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
    // Aberturas automáticas recusam livro marcado como problemático (RNF-08).
    if (hasResume_) {
      hasResume_ = false;
      openBook(resume_.path, true, resume_.offset, bootStartMs_, true);
      if (screen_ == Screen::Reader) return;
    } else if (settings_.openLastBook) {
      char last[ui::ReaderScreen::kPathMax];
      size_t n = 0;
      if (store::readWithRecovery(sd_, kLastBookPath, reinterpret_cast<uint8_t*>(last), sizeof last - 1, n) ==
          Status::Ok) {
        last[n] = '\0';
        openBook(last, false, 0, bootStartMs_, true);
        if (screen_ == Screen::Reader) return;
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

void App::openBook(const char* path, bool useOffset, uint32_t offset, uint32_t tapMs, bool refuseProblem) {
  // Retorno visual imediato (M-04) enquanto o livro abre.
  auto& g = display_.gfx();
  ui::useUiFont(g, ui::color::kHeaderFg, ui::color::kHeaderBg);
  g.fillRect(0, 0, 240, ui::kHeaderH, ui::color::kHeaderBg);
  g.drawString(ui::str::kOpening, 6, (ui::kHeaderH - ui::uiLineHeight()) / 2);
  ui::useUiFont(g);

  const char* msg = nullptr;
  const Status st = reader_.open(path, useOffset, offset, &msg, refuseProblem);
  if (st == Status::Ok) {
    screen_ = Screen::Reader;
    metrics_.open.add(millis() - tapMs);
    heap_.mark("H4");
    if (!bootDone_) {
      bootDone_ = true;  // boot que retoma direto na página: o tempo vai até a 1ª página
      metrics_.bootMs = millis() - bootStartMs_;
      Serial.printf("BOOT %lu ms (retomada)\n", (unsigned long)metrics_.bootMs);
    }
    return;
  }
  message_.show(ui::str::kErrTitle, msg ? msg : ui::str::kErrOpenFile,
                st == Status::IoError ? ui::Nav::RetryCard : ui::Nav::Library);
  screen_ = Screen::Message;
}

void App::runCalibration() {
  ui::drawCalibrationIntro(ctx_);
  if (display_.backlight() == 0) display_.setBacklight(settings_.brightness);
  delay(1500);
  touch_.calibrate(nvs_, ui::color::kFg, ui::color::kBg);
  // Espera soltar para o último toque da calibração não virar um "tap".
  while (touch_.pressed()) delay(10);
  down_ = false;
}

void App::navigate(ui::Nav nav, uint32_t tapMs) {
  switch (nav) {
    case ui::Nav::None:
      return;
    case ui::Nav::RetryCard:
      reader_.close();
      if (mountCard()) {
        afterMount();
      } else {
        showNoCard();
      }
      return;
    case ui::Nav::Library:
      reader_.close();
      goLibrary();
      return;
    case ui::Nav::OpenBook:
      openBook(library_.selectedPath(), false, 0, tapMs);
      return;
    case ui::Nav::Reader:
      if (reader_.isOpen()) {
        reader_.redraw();
        screen_ = Screen::Reader;
      } else {
        goLibrary();
      }
      return;
    case ui::Nav::Diagnostic:
      diag_.enter(reader_.isOpen());
      screen_ = Screen::Diagnostic;
      return;
    case ui::Nav::Calibrate:
      runCalibration();
      diag_.enter(reader_.isOpen(), 2);
      screen_ = Screen::Diagnostic;
      return;
    case ui::Nav::Sleep:
      goToSleep();
    case ui::Nav::AutoTurn:
      if (!reader_.isOpen()) return;
      metrics_.autoTurnsDone = 0;
      metrics_.autoTurnsTarget = ui::DiagnosticScreen::kAutoTurnPages;
      metrics_.autoTurnFinished = false;
      Serial.printf("AUTOTURN inicio N=%lu periodo=%lu ms\n", (unsigned long)metrics_.autoTurnsTarget,
                    (unsigned long)ui::DiagnosticScreen::kAutoTurnPeriodMs);
      reader_.redraw();
      screen_ = Screen::AutoTurn;
      lastAutoMs_ = millis();
      return;
    case ui::Nav::CardError: {
      const char* msg = reader_.lastError() ? reader_.lastError() : ui::str::kErrReadSd;
      reader_.close();
      message_.show(ui::str::kErrTitle, msg, ui::Nav::RetryCard);
      screen_ = Screen::Message;
      return;
    }
  }
}

void App::handleTap(int16_t x, int16_t y, uint32_t tapMs) {
  ui::Nav nav = ui::Nav::None;
  switch (screen_) {
    case Screen::NoCard: nav = noCard_.onTap(x, y); break;
    case Screen::Library: nav = library_.onTap(x, y); break;
    case Screen::Reader: nav = reader_.onTap(x, y, tapMs); break;
    case Screen::Diagnostic: nav = diag_.onTap(x, y); break;
    case Screen::Message: nav = message_.onTap(x, y); break;
    case Screen::AutoTurn: stopAutoTurn(false); return;
    case Screen::None: return;
  }
  navigate(nav, tapMs);
}

void App::pollTouch(uint32_t nowMs) {
  if (touch_.pressed()) {
    int16_t x, y;
    if (touch_.read(x, y)) {
      if (!down_) {
        down_ = true;
        const power::PowerState before = powerState_;
        powerState_ = policy_.onActivity(nowMs);
        if (policy_.consumeWakeTouch()) swallow_ = true;  // o toque só acende a tela (RF-48)
        if (before != powerState_) applyPower(powerState_);
        if (screen_ == Screen::AutoTurn) swallow_ = false;  // o tap para a virada automática
      }
      lastX_ = x;
      lastY_ = y;
      releaseCount_ = 0;
    }
    return;
  }
  if (down_ && ++releaseCount_ >= 2) {  // ~20 ms solto: fim do toque
    down_ = false;
    const bool swallowed = swallow_;
    swallow_ = false;
    if (!swallowed) handleTap(lastX_, lastY_, nowMs);
  }
}

void App::applyPower(power::PowerState st) {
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

void App::goToSleep() {
  hal::RtcResume r{};
  const bool has = reader_.isOpen();
  if (has) {
    r.bookId = reader_.bookId();
    r.offset = reader_.offset();
    strncpy(r.path, reader_.path(), sizeof r.path - 1);
  }
  reader_.close();  // grava o progresso e apaga a guarda de boot (ADR-0010 §11)
  heap_.mark("H6");
  display_.setBacklight(0);
  display_.sleep();
  // O toque precisa estar solto, senão o ext0 (GPIO36 baixo) acorda na hora.
  const uint32_t t0 = millis();
  while (touch_.pressed() && millis() - t0 < 5000) delay(10);
  delay(100);
  touch_.prepareForDeepSleep();
  readingFont_.unload();
  sd_.end();
  power_.deepSleep(has ? &r : nullptr, !touch_.pressed());
}

void App::tick() {
  const uint32_t now = millis();
  pollTouch(now);
  if (screen_ == Screen::AutoTurn) {
    autoTurnTick(now);
    return;
  }
  if (reader_.isOpen()) reader_.tick(now);
  const power::PowerState st = policy_.tick(now);
  if (st != powerState_) {
    powerState_ = st;
    applyPower(st);
  }
  delay(kPollMs);  // sem espera ativa (ADR-0010 §9)
}

}  // namespace cyd::app
