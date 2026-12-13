#include "ui/DiagnosticScreen.h"

#include <Arduino.h>
#include <esp_idf_version.h>
#include <stdarg.h>
#include <stdio.h>

#include "hal/CydDisplay.h"
#include "hal/CydTouch.h"
#include "hal/HeapProbe.h"
#include "hal/PowerHal.h"
#include "hal/SdFileSystem.h"
#include "fw_version.h"
#include "ui/ReadingFont.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

enum FooterBtn : uint8_t { kBtnBack, kBtnPrev, kBtnNext, kBtnCount };
constexpr Rect kActionWide{20, 320 - kFooterH - 46, 200, 42};
constexpr Rect kActionLeft{4, 320 - kFooterH - 46, 114, 42};
constexpr Rect kActionRight{122, 320 - kFooterH - 46, 114, 42};
// Aviso no lugar do botão da ação (issue #26): cartão com fundo próprio entre a lista e o rodapé.
constexpr Rect kHintCard{4, kActionWide.y, 232, int16_t(320 - kFooterH - kActionWide.y)};
constexpr int16_t kListBottom = 320 - kFooterH - 2;  // a lista não passa daqui (o rodapé fica embaixo)

struct ColorSample {
  uint16_t c565;
  uint16_t legend565;
  const char* name;
};
constexpr ColorSample kColors[] = {
    {0xF800, 0xFFFF, str::kColorRed}, {0x07E0, 0x0000, str::kColorGreen}, {0x001F, 0xFFFF, str::kColorBlue},
    {0xFFFF, 0x0000, str::kColorWhite}, {0x0000, 0xFFFF, str::kColorBlack},
};
constexpr uint8_t kColorCount = sizeof kColors / sizeof kColors[0];

uint32_t g_targetSeed = 1;

// Linhas "rótulo ........ valor" com o valor alinhado à direita.
class Rows {
 public:
  explicit Rows(lgfx::LovyanGFX& g) : g_(g), y_(kHeaderH + 6), lh_(int16_t(uiLineHeight() + 3)) {}
  void section(const char* title) {
    g_.setTextColor(accentText(), pal().bg);
    g_.drawString(title, 6, y_);
    g_.setTextColor(pal().fg, pal().bg);
    y_ += lh_;
  }
  void row(const char* label, const char* fmt, ...) {
    char v[48];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(v, sizeof v, fmt, ap);
    va_end(ap);
    g_.setTextColor(pal().fg, pal().bg);
    g_.setTextDatum(lgfx::textdatum_t::top_right);
    g_.drawString(v, 234, y_);
    g_.setTextDatum(lgfx::textdatum_t::top_left);
    // Valor longo ("ram 17 px 45 KB", heap): o rótulo é cortado antes dele, nunca por baixo.
    const int16_t room = int16_t(234 - g_.textWidth(v) - 8 - 10);
    g_.setTextColor(pal().muted, pal().bg);
    if (room > 0) drawClipped(g_, label, 10, y_, room);
    y_ += lh_;
  }
  // Cabem mais n linhas antes de `limit`?
  bool fits(int16_t limit, uint8_t n = 1) const { return y_ + n * lh_ <= limit; }

 private:
  lgfx::LovyanGFX& g_;
  int16_t y_;
  int16_t lh_;
};

const char* stateName(power::PowerState s) {
  switch (s) {
    case power::PowerState::Active: return str::kStateActive;
    case power::PowerState::Dimmed: return str::kStateDimmed;
    case power::PowerState::ScreenOff: return str::kStateOff;
    default: return str::kStateSleep;
  }
}

void statsRow(Rows& r, const char* label, const diag::TimingStats& s) {
  r.row(label, "%lu / %lu / %lu", (unsigned long)s.last(), (unsigned long)s.p95(), (unsigned long)s.max());
}

}  // namespace

void DiagnosticScreen::enter(bool bookOpen, uint8_t page, bool fromSettings) {
  bookOpen_ = bookOpen;
  fromSettings_ = fromSettings;
  page_ = page < kPages ? page : 0;
  mode_ = Mode::Pages;
  draw();
}

void DiagnosticScreen::draw() {
  switch (mode_) {
    case Mode::Pages: drawPage(); break;
    case Mode::ColorTest: drawColor(); break;
    case Mode::Precision: drawTarget(); break;
    case Mode::PrecisionResult: {
      auto& g = ctx_.display.gfx();
      clearScreen(g);
      drawHeader(g, str::kPrecisionTitle);
      useUiFont(g);
      char buf[48];
      snprintf(buf, sizeof buf, str::kPrecisionResultFmt, unsigned(hits_), unsigned(kPrecisionTargets));
      drawCentered(g, buf, 140);
      g.setTextColor(pal().muted, pal().bg);
      drawCentered(g, str::kTapToContinue, 180);
      break;
    }
  }
}

void DiagnosticScreen::drawPage() {
  static const char* const kTitles[kPages] = {str::kSecSystem, str::kSecDisplay, str::kSecTouch,
                                              str::kSecHeap,   str::kSecTimes,   str::kSecEnergy};
  auto& g = ctx_.display.gfx();
  clearScreen(g);
  char title[48], pg[8];
  snprintf(title, sizeof title, "%s: %s", str::kDiagTitle, kTitles[page_]);
  snprintf(pg, sizeof pg, "%u/%u", unsigned(page_ + 1), unsigned(kPages));
  drawHeader(g, title, pg);
  useUiFont(g);
  Rows r(g);

  switch (page_) {
    case 0: {
      const uint32_t s = millis() / 1000;
      r.row(str::kLblFirmware, "%s", CYD_FW_BUILD);
      r.row(str::kLblReset, "%s", hal::PowerHal::resetReasonName());
      r.row(str::kLblUptime, "%02lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
            (unsigned long)(s % 60));
      r.row(str::kLblCore, "%d.%d.%d", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR,
            ESP_ARDUINO_VERSION_PATCH);
      r.row("ESP-IDF", "%s", esp_get_idf_version());
      r.row(str::kLblRestarts, "%lu", (unsigned long)hal::PowerHal::abnormalResetCount());
      const ReadingFont& f = ctx_.readingFont;
      if (!f.loaded()) r.row(str::kLblReadingFont, "%s", str::kFontNone);
      else if (f.inRam())
        r.row(str::kLblReadingFont, "ram %u px %lu KB", unsigned(ctx_.settings.fontPx),
              (unsigned long)((f.ramBytes() + 512) / 1024));
      else r.row(str::kLblReadingFont, "%s %u px", f.sourceName(), unsigned(ctx_.settings.fontPx));
      r.row(str::kLblTheme, "%s", activeTheme().name);
      break;
    }
    case 1: {
      auto& d = ctx_.display;
      r.row(str::kLblPanel, "%s%s", d.panelName(), (d.panelIdMatched() || d.panelForced()) ? "" : " (?)");
      r.row(str::kLblPanelId, "0x%02X", unsigned(d.panelId()));
      r.row(str::kLblForced, "%s", d.panelForced() ? str::kYes : str::kNo);
      r.row(str::kLblRotation, "%u", unsigned(d.rotation()));
      r.row(str::kLblSpi, "%lu MHz", (unsigned long)(d.spiWriteHz() / 1000000));
      r.row(str::kLblBands, "%u x 240x%u", unsigned(d.bandCount()), unsigned(hal::CydDisplay::kBandH));
      drawButton(g, kActionWide, str::kBtnColorTest);
      break;
    }
    case 2: {
      auto& sd = ctx_.sd;
      r.section(str::kSecTouch);
      r.row(str::kLblCalibrated, "%s", ctx_.touch.calibrated() ? str::kYes : str::kNo);
      r.section(str::kSecSd);
      r.row(str::kLblCardType, "%s", sd.cardTypeName());
      r.row(str::kLblCapacity, "%lu MB", (unsigned long)(sd.cardBytes() / (1024 * 1024)));
      r.row(str::kLblFree, "%lu MB", (unsigned long)((sd.totalBytes() - sd.usedBytes()) / (1024 * 1024)));
      r.row(str::kLblFreq, "%lu MHz", (unsigned long)(sd.freqHz() / 1000000));
      static const char* const kPair[2] = {str::kBtnRecalibrate, str::kBtnPrecision};
      const bool small = groupNeedsSmallFont(g, kActionLeft, kPair, 2);  // uma fonte só nos dois
      drawButton(g, kActionLeft, kPair[0], true, false, small);
      drawButton(g, kActionRight, kPair[1], true, false, small);
      break;
    }
    case 3: {
      const hal::HeapSnapshot now = hal::HeapProbe::now();
      r.row(str::kLblHeapNow, "%lu/%lu/%lu", (unsigned long)now.freeB, (unsigned long)now.minFreeB,
            (unsigned long)now.largestB);
      r.row("id", "livre/mín/maior");
      const auto& hp = ctx_.heap;
      for (uint8_t i = 0; i < hp.count(); ++i) {
        // Até 10 marcos: o que não cabe acima do rodapé vira uma linha "+N" (o console "heap" lista todos).
        if (!r.fits(kListBottom, i + 1 < hp.count() ? 2 : 1)) {
          r.row(str::kMoreLabel, str::kMoreHeapFmt, unsigned(hp.count() - i));
          break;
        }
        const hal::HeapSnapshot& s = hp.at(i);
        r.row(hp.idAt(i), "%lu/%lu/%lu", (unsigned long)s.freeB, (unsigned long)s.minFreeB,
              (unsigned long)s.largestB);
      }
      break;
    }
    case 4: {
      const Metrics& m = ctx_.metrics;
      r.row(str::kLblBoot, "%lu", (unsigned long)m.bootMs);
      r.row("", "%s", str::kLblStatsHdr);
      statsRow(r, str::kLblOpen, m.open);
      statsRow(r, str::kLblTurn, m.turn);
      statsRow(r, str::kLblLayout, m.layoutMs);
      statsRow(r, str::kLblDraw, m.drawMs);
      statsRow(r, str::kLblSend, m.sendMs);
      r.row(str::kLblTurns, "%u", unsigned(m.turn.count()));
      break;
    }
    case 5: {
      const uint16_t adc = ctx_.power.readBatteryAdcMv();
      r.row(str::kLblBacklight, "%u%%", unsigned(ctx_.display.backlight()));
      r.row(str::kLblPowerState, "%s", stateName(ctx_.policy.state()));
      r.row(str::kLblAdc, "%u mV", unsigned(adc));
      const power::BatteryReading b = ctx_.battery.update(adc);
      // Bateria só com leitura plausível (sem bateria/divisor no GPIO35 a entrada flutua: fase 2b).
      if (ctx_.settings.batteryInstalled && ctx_.battery.plausible()) {
        r.row(str::kLblCell, "%u mV  %u%%", unsigned(b.cellMv), unsigned(b.percent));
      } else {
        r.row(str::kLblCell, "%s", ctx_.settings.batteryInstalled ? str::kBatteryNone : str::kLblBatteryOff);
      }
      r.row(str::kLblLdr, "%u%s", unsigned(ctx_.ldrRaw), ctx_.settings.autoBrightness ? " (auto)" : "");
      r.section(str::kSecAutoTurn);
      const Metrics& m = ctx_.metrics;
      r.row(str::kLblTurns, "%lu/%lu%s", (unsigned long)m.autoTurnsDone, (unsigned long)m.autoTurnsTarget,
            m.autoTurnFinished ? " ok" : "");
      r.row(str::kLblRestarts, "%lu", (unsigned long)hal::PowerHal::abnormalResetCount());
      if (bookOpen_) {
        drawButton(g, kActionWide, str::kBtnAutoTurn);
      } else {
        // Sem livro a virada automática não roda: o aviso ocupa o lugar do botão, num cartão com fundo próprio
        // (antes era desenhado sem fundo por cima das linhas "Viradas" e "Reinícios anormais", issue #26).
        drawCard(g, kHintCard);
        g.setFont(uiFontSmall());
        g.setTextColor(pal().muted, pal().panel);
        drawWrapped(g, str::kNeedOpenBook, kHintCard.x + 8, kHintCard.y + 3, kHintCard.w - 16);
        useUiFont(g);
      }
      break;
    }
  }

  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  drawButton(g, b[kBtnBack], str::kBack);
  drawButton(g, b[kBtnPrev], str::kPrevPage, page_ > 0);
  drawButton(g, b[kBtnNext], str::kNextPage, page_ + 1 < kPages);
}

void DiagnosticScreen::drawColor() {
  auto& g = ctx_.display.gfx();
  const ColorSample& c = kColors[colorIdx_];
  g.fillScreen(c.c565);
  useUiFont(g, c.legend565, c.c565);
  drawCentered(g, c.name, 140);
  drawCentered(g, str::kTapToContinue, 290);
  useUiFont(g);
}

void DiagnosticScreen::targetRect(uint8_t i, int16_t& x, int16_t& y) const {
  // Posições pseudoaleatórias (LCG) espalhadas por toda a tela, alvo de 40x40 px (M-12).
  uint32_t h = g_targetSeed * 2654435761u + (i + 1) * 40503u;
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  h ^= h >> 15;
  x = int16_t(h % (hal::CydDisplay::kW - 40 + 1));
  y = int16_t((h / 241) % (hal::CydDisplay::kH - 40 + 1));
}

void DiagnosticScreen::drawTarget() {
  auto& g = ctx_.display.gfx();
  clearScreen(g);
  int16_t x, y;
  targetRect(targetIdx_, x, y);
  useUiFont(g, pal().muted, pal().bg);
  char buf[24];
  snprintf(buf, sizeof buf, "%u/%u", unsigned(targetIdx_ + 1), unsigned(kPrecisionTargets));
  const int16_t ty = (y < 60) ? 290 : 8;
  drawCentered(g, buf, ty);
  g.fillRect(x, y, 40, 40, pal().button);
  g.drawRect(x, y, 40, 40, pal().fg);
  g.drawFastHLine(x + 10, y + 20, 20, 0xF800);
  g.drawFastVLine(x + 20, y + 10, 20, 0xF800);
  useUiFont(g);
}

Nav DiagnosticScreen::onTap(int16_t x, int16_t y) {
  switch (mode_) {
    case Mode::ColorTest:
      if (++colorIdx_ >= kColorCount) {
        mode_ = Mode::Pages;
        page_ = 1;
      }
      draw();
      return Nav::None;
    case Mode::Precision: {
      int16_t tx, ty;
      targetRect(targetIdx_, tx, ty);
      const bool hit = Rect{tx, ty, 40, 40}.contains(x, y);
      if (hit) ++hits_;
      Serial.printf("PRECISAO alvo=%u x=%d y=%d toque=%d,%d %s\n", unsigned(targetIdx_ + 1), tx + 20, ty + 20, x, y,
                    hit ? "ok" : "erro");
      if (++targetIdx_ >= kPrecisionTargets) {
        Serial.printf("PRECISAO acertos=%u/%u\n", unsigned(hits_), unsigned(kPrecisionTargets));
        mode_ = Mode::PrecisionResult;
      }
      draw();
      return Nav::None;
    }
    case Mode::PrecisionResult:
      mode_ = Mode::Pages;
      page_ = 2;
      draw();
      return Nav::None;
    case Mode::Pages:
      break;
  }

  Rect b[kBtnCount];
  footerRects(kBtnCount, b);
  if (b[kBtnBack].contains(x, y)) {
    if (fromSettings_) return Nav::Settings;  // Configurações > Sistema > Diagnóstico: volta para lá
    return bookOpen_ ? Nav::Reader : Nav::Library;
  }
  if (b[kBtnPrev].contains(x, y)) {
    if (page_ > 0) {
      --page_;
      draw();
    }
    return Nav::None;
  }
  if (b[kBtnNext].contains(x, y)) {
    if (page_ + 1 < kPages) {
      ++page_;
      draw();
    }
    return Nav::None;
  }
  if (page_ == 1 && kActionWide.contains(x, y)) {
    mode_ = Mode::ColorTest;
    colorIdx_ = 0;
    draw();
  } else if (page_ == 2 && kActionLeft.contains(x, y)) {
    return Nav::Calibrate;
  } else if (page_ == 2 && kActionRight.contains(x, y)) {
    mode_ = Mode::Precision;
    targetIdx_ = 0;
    hits_ = 0;
    g_targetSeed = millis() | 1;
    draw();
  } else if (page_ == 5 && kActionWide.contains(x, y) && bookOpen_) {
    return Nav::AutoTurn;
  }
  return Nav::None;
}

}  // namespace cyd::ui
