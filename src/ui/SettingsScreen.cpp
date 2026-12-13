#include "ui/SettingsScreen.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "fw_version.h"
#include "hal/CydDisplay.h"
#include "hal/Feedback.h"
#include "hal/PowerHal.h"
#include "hal/SdFileSystem.h"
#include "power/AutoBrightness.h"
#include "store/LayoutLevels.h"
#include "store/ReadingSizes.h"
#include "ui/ReadingFont.h"
#include "ui/ReadingFonts.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

using Section = SettingsScreen::Section;

constexpr int16_t kTop = kHeaderH + 6;
// Raiz: 6 linhas de 40 px (alvo de toque, RNF-12) com o cartão de 36 desenhado dentro.
constexpr uint8_t kRootCount = 6;
Rect rootRow(uint8_t i) { return Rect{0, int16_t(kHeaderH + i * 40), kScreenW, 40}; }
Rect rootCard(uint8_t i) { return Rect{8, int16_t(kHeaderH + 2 + i * 40), 224, 36}; }

// Sons e vibração: 6 linhas de 40 px (toda a área entre a barra e o rodapé); "Testar" fica no rodapé.
constexpr int16_t kSoundY = kHeaderH, kVolumeY = kSoundY + 40, kVibeY = kSoundY + 80, kStrengthY = kSoundY + 120,
                  kPageCueY = kSoundY + 160, kTapCueY = kSoundY + 200;
Rect toggleAt(int16_t y) { return Rect{176, int16_t(y + 6), 52, 28}; }
constexpr uint8_t kVolumeSteps[] = {10, 25, 40, 60, 80, 100};

// Linha "rótulo  [-] valor [+]" (alvos de 40x40, RNF-12).
constexpr int16_t kMinusX = 104, kPlusX = 192, kStepW = 40;
Rect minusRect(int16_t y) { return Rect{kMinusX, y, kStepW, 40}; }
Rect plusRect(int16_t y) { return Rect{kPlusX, y, kStepW, 40}; }

// Linha larga (Energia): rótulo em cima, "[-]  valor  [+]" embaixo com botões de 48 px.
Rect wideMinus(int16_t y) { return Rect{8, int16_t(y + 22), 48, 40}; }
Rect widePlus(int16_t y) { return Rect{184, int16_t(y + 22), 48, 40}; }

// Brilho.
constexpr Rect kBrightSlider{8, kTop + 22, 224, 36};
constexpr Rect kAutoToggle{176, kTop + 74, 52, 28};
constexpr Rect kAutoRow{0, kTop + 66, 240, 44};
constexpr int16_t kSensorY = kTop + 116;
constexpr Rect kBtnResetAuto{8, kTop + 142, 224, 40};
constexpr int16_t kHintY = kTop + 190;

// Leitura.
constexpr int16_t kSizeY = kTop;
constexpr int16_t kColorsLabelY = kTop + 40;
constexpr int16_t kColorsY = kTop + 62;
constexpr int16_t kMarginY = kTop + 106;
constexpr int16_t kSpacingY = kTop + 150;
constexpr int16_t kJustifyY = kTop + 194;
Rect colorRect(uint8_t i) { return Rect{int16_t(8 + i * 57), kColorsY, 53, 40}; }
// Justificar e Ilustrações dividem a última linha (uma 6ª linha de 40 px não cabe acima do rodapé): cada uma
// com rótulo na fonte pequena e chave menor; o toque na metade esquerda/direita troca a respectiva.
constexpr Rect kJustifyToggle{66, kJustifyY + 7, 42, 26};
constexpr Rect kIllusToggle{186, kJustifyY + 7, 42, 26};
constexpr int16_t kIllusLabelX = 118;
constexpr int16_t kHalfX = 113;
// Margens e entrelinha: 3 níveis cada (fase 5, store/LayoutLevels.h); mudar repagina pela âncora ao voltar.

// Aparência: 7 temas em 2 colunas, prévia embaixo.
Rect themeRect(uint8_t i) { return Rect{int16_t(i % 2 ? 124 : 8), int16_t(kHeaderH + 4 + (i / 2) * 40), 108, 36}; }
constexpr Rect kPreview{8, kHeaderH + 168, 224, 68};

// Energia.
constexpr int16_t kDimY = kTop, kOffY = kTop + 62, kSleepY = kTop + 124;
constexpr int16_t kPowerHelpY = kSleepY + 63;  // 3 linhas em fonte pequena até o rodapé
constexpr uint32_t kDimSteps[] = {0, 15, 30, 60, 120, 300};
constexpr uint32_t kOffSteps[] = {0, 60, 120, 300, 600, 1800};
constexpr uint32_t kSleepSteps[] = {0, 300, 600, 900, 1800, 3600};

// Sistema.
constexpr Rect kBtnDiag{8, kTop, 224, 40};
constexpr Rect kBtnRecal{8, kTop + 46, 224, 40};

// Nomes da lista da Aparência (com o theme.txt do cartão), lidos uma vez ao entrar: um toque não relê os 7.
char s_themeNames[8][theme::kNameMax];

// Passo numa tabela crescente: o valor atual vira o vizinho mais próximo na direção pedida.
template <class T, size_t N>
T stepIn(const T (&tbl)[N], T cur, int dir) {
  if (dir > 0) {
    for (size_t i = 0; i < N; ++i)
      if (tbl[i] > cur) return tbl[i];
    return tbl[N - 1];
  }
  for (size_t i = N; i-- > 0;)
    if (tbl[i] < cur) return tbl[i];
  return tbl[0];
}

void footerFor(lgfx::LovyanGFX& g, uint8_t n, const char* const labels[], Rect out[]) {
  const theme::Palette& p = pal();
  g.fillRect(0, kScreenH - kFooterH, kScreenW, kFooterH, p.panel);
  g.drawFastHLine(0, kScreenH - kFooterH, kScreenW, p.panelBorder);
  footerRects(n, out);
  for (uint8_t i = 0; i < n; ++i) drawButtonOn(g, out[i], labels[i], p.panel);
}

Rect backRect() {
  Rect r[1];
  footerRects(1, r);
  return r[0];
}

void label(lgfx::LovyanGFX& g, const char* s, int16_t y, int16_t h = 40, int16_t maxW = 92) {
  useUiFont(g, pal().fg, pal().bg);
  drawClipped(g, s, 12, y + (h - int16_t(uiLineHeight())) / 2, maxW);
}

void valueText(lgfx::LovyanGFX& g, const char* s, int16_t cx, int16_t y, int16_t w) {
  const theme::Palette& p = pal();
  g.fillRect(cx - w / 2, y, w, 40, p.bg);
  useUiFont(g, p.fg, p.bg);
  if (g.textWidth(s) > w - 2) g.setFont(uiFontSmall());  // "Estreita", "Normal": a menor cabe entre os botões
  g.setTextDatum(lgfx::textdatum_t::middle_center);
  g.drawString(s, cx, y + 20);
  g.setTextDatum(lgfx::textdatum_t::top_left);
  useUiFont(g);
}

// Linha compacta: rótulo à esquerda, [-] valor [+] à direita.
void stepperRow(lgfx::LovyanGFX& g, const char* lbl, const char* value, int16_t y, bool canDown, bool canUp) {
  g.fillRect(0, y, kScreenW, 40, pal().bg);
  label(g, lbl, y);
  drawButton(g, minusRect(y), str::kMinus, canDown);
  drawButton(g, plusRect(y), str::kPlus, canUp);
  valueText(g, value, (kMinusX + kStepW + kPlusX) / 2, y, kPlusX - kMinusX - kStepW);
}

void wideStepper(lgfx::LovyanGFX& g, const char* lbl, const char* value, int16_t y, bool canDown, bool canUp) {
  g.fillRect(0, y, kScreenW, 64, pal().bg);
  useUiFont(g);
  g.drawString(lbl, 12, y + 2);
  drawButton(g, wideMinus(y), str::kMinus, canDown);
  drawButton(g, widePlus(y), str::kPlus, canUp);
  valueText(g, value, kScreenW / 2, y + 22, 120);
}

void formatDuration(uint32_t s, char* out, size_t cap) {
  if (s == 0) snprintf(out, cap, "%s", str::kNever);
  else if (s < 60) snprintf(out, cap, str::kSecondsFmt, unsigned(s));
  else snprintf(out, cap, str::kMinutesFmt, unsigned(s / 60));
}

}  // namespace

void SettingsScreen::enter(bool fromReader) {
  fromReader_ = fromReader;
  section_ = Section::Root;
  draw();
}

void SettingsScreen::go(Section s) {
  section_ = s;
  if (s == Section::Appearance) {
    const int i = theme::findBuiltin(ctx_.settings.theme);
    previewIdx_ = uint8_t(i < 0 ? 0 : i);
    for (uint8_t k = 0; k < theme::builtinCount() && k < 8; ++k)
      strlcpy(s_themeNames[k], cardTheme(k).name, sizeof s_themeNames[k]);
  }
  draw();
}

void SettingsScreen::leaveSection() {
  if (ctx_.settingsDirty) ctx_.changes |= chg::kSave;
  go(Section::Root);
}

void SettingsScreen::draw() {
  switch (section_) {
    case Section::Root: drawRoot(); break;
    case Section::Brightness: drawBrightness(); break;
    case Section::Reading: drawReading(); break;
    case Section::Appearance: drawAppearance(); break;
    case Section::Power: drawPower(); break;
    case Section::System: drawSystem(); break;
    case Section::Sound: drawSound(); break;
  }
}

Nav SettingsScreen::onTap(int16_t x, int16_t y) {
  switch (section_) {
    case Section::Root: return tapRoot(x, y);
    case Section::Brightness: return tapBrightness(x, y);
    case Section::Reading: return tapReading(x, y);
    case Section::Appearance: return tapAppearance(x, y);
    case Section::Power: return tapPower(x, y);
    case Section::System: return tapSystem(x, y);
    case Section::Sound: return tapSound(x, y);
  }
  return Nav::None;
}

// ---- Raiz -------------------------------------------------------------------------------------------------

void SettingsScreen::drawRoot() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  drawHeader(g, str::kSettingsTitle);
  drawListBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kScreenH - kHeaderH - kFooterH)}, kRootCount * 40);
  static const char* const kNames[kRootCount] = {str::kSecBrightness, str::kSecReading, str::kSecAppearance,
                                                 str::kSecSound, str::kSecPower, str::kSecSystemCfg};
  for (uint8_t i = 0; i < kRootCount; ++i) {
    const Rect r = rootCard(i);
    drawCard(g, r, (i & 1) != 0);
    const uint16_t fill = (i & 1) ? p.rowAlt : p.panel;
    useUiFont(g, p.fg, fill);
    const int16_t ty = r.y + (r.h - int16_t(uiLineHeight())) / 2;
    g.drawString(kNames[i], r.x + 12, ty);
    g.setTextColor(p.muted, fill);
    g.setTextDatum(lgfx::textdatum_t::top_right);
    g.drawString(">", r.x + r.w - 12, ty);
    g.setTextDatum(lgfx::textdatum_t::top_left);
  }
  static const char* const kFoot[1] = {str::kBack};
  Rect b[1];
  footerFor(g, 1, kFoot, b);
  useUiFont(g);
}

Nav SettingsScreen::tapRoot(int16_t x, int16_t y) {
  if (backRect().contains(x, y)) {
    if (ctx_.settingsDirty) ctx_.changes |= chg::kSave;
    return Nav::SettingsDone;
  }
  static const Section kTo[kRootCount] = {Section::Brightness, Section::Reading, Section::Appearance,
                                          Section::Sound, Section::Power, Section::System};
  for (uint8_t i = 0; i < kRootCount; ++i)
    if (rootRow(i).contains(x, y)) go(kTo[i]);
  return Nav::None;
}

// ---- Brilho -----------------------------------------------------------------------------------------------

void SettingsScreen::drawSensorLine() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  g.fillRect(0, kSensorY, kScreenW, 22, p.bg);
  char buf[40];
  snprintf(buf, sizeof buf, str::kLblSensorNow, unsigned(ctx_.ldrAmbient));
  useUiFont(g, p.muted, p.bg);
  g.drawString(buf, 12, kSensorY + 2);
  useUiFont(g);
  shownLdr_ = ctx_.ldrAmbient;
}

// "Nível: N%" e o controle: o que o automático muda sozinho (tick redesenha só isto).
void SettingsScreen::drawLevel() {
  auto& g = ctx_.display.gfx();
  const store::Settings& s = ctx_.settings;
  char buf[32];
  const uint8_t level = s.autoBrightness ? ctx_.autoPct : s.brightness;
  shownPct_ = ctx_.autoPct;
  snprintf(buf, sizeof buf, "%s: %u%%", s.autoBrightness ? str::kLblLevelHere : str::kLblLevel, unsigned(level));
  g.fillRect(0, kTop, kScreenW, kBrightSlider.y - kTop, pal().bg);
  useUiFont(g);
  g.drawString(buf, 12, kTop);
  drawSlider(g, kBrightSlider, level, pal().bg);
}

void SettingsScreen::drawBrightness() {
  auto& g = ctx_.display.gfx();
  const store::Settings& s = ctx_.settings;
  drawHeader(g, str::kSecBrightness);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, pal().bg);
  drawLevel();
  useUiFont(g);
  drawWrapped(g, str::kLblAuto, 12, kAutoRow.y + 4, 156);
  drawToggle(g, kAutoToggle, s.autoBrightness, pal().bg);
  if (s.autoBrightness) {
    drawSensorLine();
    drawButton(g, kBtnResetAuto, str::kBtnResetAuto);
    g.setFont(uiFontSmall());  // 2 linhas acima do rodapé (na normal eram 3, a última sob o "Voltar")
    g.setTextColor(pal().muted, pal().bg);
    drawLines(g, str::kHintAuto, 12, kHintY, 216, 2, int16_t(g.fontHeight()));
  }
  static const char* const kFoot[1] = {str::kBack};
  Rect b[1];
  footerFor(g, 1, kFoot, b);
  useUiFont(g);
}

Nav SettingsScreen::tapBrightness(int16_t x, int16_t y) {
  store::Settings& s = ctx_.settings;
  if (backRect().contains(x, y)) {
    leaveSection();
    return Nav::None;
  }
  if (kBrightSlider.contains(x, y) || (y >= kTop && y < kBrightSlider.y)) {
    setBrightness(ctx_, sliderValue(kBrightSlider, x));
    dirty();
    ctx_.changes |= chg::kBrightness;
    drawLevel();  // só o "Nível" e a barra: o resto da tela não muda
    return Nav::None;
  } else if (kAutoRow.contains(x, y)) {
    s.autoBrightness = !s.autoBrightness;
  } else if (s.autoBrightness && kBtnResetAuto.contains(x, y)) {  // volta à curva de fábrica
    const store::Settings d = store::defaultSettings();
    s.ldrBright = d.ldrBright;
    s.ldrDark = d.ldrDark;
    s.autoMinPct = d.autoMinPct;
    s.brightness = d.brightness;
  } else {
    return Nav::None;
  }
  dirty();
  ctx_.changes |= chg::kBrightness;
  drawBrightness();
  return Nav::None;
}

void SettingsScreen::tick() {
  if (section_ != Section::Brightness || !ctx_.settings.autoBrightness) return;
  if (ctx_.autoPct != shownPct_) drawLevel();  // a luz mudou e o automático escolheu outro brilho
  else if (ctx_.ldrAmbient != shownLdr_) drawSensorLine();
}

// ---- Brilho escolhido no controle (Configurações e menu de leitura) -------------------------------------

void setBrightness(UiContext& ctx, uint8_t v) {
  store::Settings& s = ctx.settings;
  if (v < 5) v = 5;  // 0% apagaria a tela sem jeito de ver o controle
  if (s.autoBrightness) {  // ensina a curva: nesta luz, este brilho
    power::AutoBrightnessConfig c{s.ldrBright, s.ldrDark, s.autoMinPct, s.brightness};
    power::teach(c, ctx.ldrAmbient ? ctx.ldrAmbient : ctx.ldrRaw, v);
    s.ldrBright = c.rawBright;
    s.ldrDark = c.rawDark;
    s.autoMinPct = c.minPct;
    s.brightness = c.maxPct;
    ctx.autoPct = v;
  } else {
    s.brightness = v;
  }
  ctx.settingsDirty = true;
  ctx.changes |= chg::kBrightness;
}

// ---- Sons e vibração -------------------------------------------------------------------------------------

void SettingsScreen::drawSound() {
  auto& g = ctx_.display.gfx();
  drawHeader(g, str::kSecSound);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, pal().bg);
  for (int16_t y = kSoundY; y <= kTapCueY; y = int16_t(y + 40)) drawSoundRow(y);
  static const char* const kFoot[2] = {str::kBack, str::kBtnTest};
  Rect b[2];
  footerFor(g, 2, kFoot, b);
  useUiFont(g);
}

// Uma linha de Sons e vibração (o toque redesenha só a linha que mudou).
void SettingsScreen::drawSoundRow(int16_t y) {
  auto& g = ctx_.display.gfx();
  const store::Settings& s = ctx_.settings;
  if (y == kSoundY || y == kVibeY) {
    label(g, y == kSoundY ? str::kLblSound : str::kLblVibe, y, 40, 150);
    drawToggle(g, toggleAt(y), y == kSoundY ? s.soundOn : s.vibeOn, pal().bg);
  } else if (y == kVolumeY) {
    char buf[8];
    snprintf(buf, sizeof buf, str::kPctFmt, unsigned(s.soundVolume));
    stepperRow(g, str::kLblVolume, buf, y, s.soundVolume > kVolumeSteps[0],
               s.soundVolume < kVolumeSteps[sizeof kVolumeSteps - 1]);
  } else if (y == kStrengthY) {
    const uint8_t st = s.vibeStrength >= 1 && s.vibeStrength <= 3 ? s.vibeStrength : 2;
    stepperRow(g, str::kLblStrength, str::kStrengthNames[st - 1], y, st > 1, st < 3);
  } else {
    const uint8_t c = uint8_t(y == kPageCueY ? s.pageCue : s.tapCue) & 3;
    stepperRow(g, y == kPageCueY ? str::kLblPageCue : str::kLblTapCue, str::kReadingCueNames[c], y, c > 0, c < 3);
  }
  useUiFont(g);
}

Nav SettingsScreen::tapSound(int16_t x, int16_t y) {
  store::Settings& s = ctx_.settings;
  Rect b[2];
  footerRects(2, b);
  if (b[0].contains(x, y)) {
    leaveSection();
    return Nav::None;
  }
  if (b[1].contains(x, y)) {
    if (ctx_.feedback) ctx_.feedback->cue(feedback::Cue::Test);
    return Nav::None;
  }
  // Colunas dos botões [-] e [+] da linha tocada (stepperRow).
  const int dir = x >= kPlusX && x < kPlusX + kStepW ? +1 : x >= kMinusX && x < kMinusX + kStepW ? -1 : 0;
  if (y >= kSoundY && y < kSoundY + 40) {
    s.soundOn = !s.soundOn;
  } else if (y >= kVibeY && y < kVibeY + 40) {
    s.vibeOn = !s.vibeOn;
  } else if (dir && y >= kVolumeY && y < kVolumeY + 40) {
    s.soundVolume = stepIn(kVolumeSteps, s.soundVolume, dir);
  } else if (dir && y >= kStrengthY && y < kStrengthY + 40) {
    const int v = s.vibeStrength + dir;
    if (v < 1 || v > 3) return Nav::None;
    s.vibeStrength = uint8_t(v);
  } else if (dir && y >= kPageCueY && y < kTapCueY + 40) {
    store::ReadingCue& m = y < kTapCueY ? s.pageCue : s.tapCue;
    const int v = int(m) + dir;
    if (v < 0 || v > 3) return Nav::None;
    m = store::ReadingCue(v);
  } else {
    return Nav::None;
  }
  dirty();
  drawSoundRow(int16_t(kSoundY + (y - kSoundY) / 40 * 40));
  return Nav::None;
}

// ---- Leitura ----------------------------------------------------------------------------------------------

void SettingsScreen::drawReading() {
  auto& g = ctx_.display.gfx();
  drawHeader(g, str::kSecReading);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, pal().bg);
  useUiFont(g);
  g.drawString(str::kLblColors, 12, kColorsLabelY);
  for (int16_t y : {kSizeY, kColorsY, kMarginY, kSpacingY, kJustifyY}) drawReadingRow(y);
  static const char* const kFoot[1] = {str::kBack};
  Rect b[1];
  footerFor(g, 1, kFoot, b);
  useUiFont(g);
}

// Uma linha da Leitura (o toque redesenha só a linha que mudou).
void SettingsScreen::drawReadingRow(int16_t y) {
  auto& g = ctx_.display.gfx();
  const store::Settings& s = ctx_.settings;
  using store::kLayoutLevels;
  using store::kMarginLevels;
  using store::kSpacingLevels;
  if (y == kSizeY) {
    char buf[16];
    snprintf(buf, sizeof buf, str::kFontPxFmt, unsigned(s.fontPx));
    stepperRow(g, str::kLblFontSize, buf, y, store::stepReadingSize(s.fontPx, -1) != s.fontPx,
               store::stepReadingSize(s.fontPx, +1) != s.fontPx);
  } else if (y == kColorsY) {
    static const char* const kColors[4] = {str::kColorTheme, str::kColorLight, str::kColorSepia, str::kColorDark};
    const bool small = groupNeedsSmallFont(g, colorRect(0), kColors, 4);  // "Escuro" não cabe: os 4 na pequena
    for (uint8_t i = 0; i < 4; ++i)
      drawButton(g, colorRect(i), kColors[i], true, uint8_t(s.readingColors) == i, small);
  } else if (y == kMarginY) {
    stepperRow(g, str::kLblMargins, str::kMarginNames[store::nearestLevel(kMarginLevels, s.marginPx)], y,
               s.marginPx > kMarginLevels[0], s.marginPx < kMarginLevels[kLayoutLevels - 1]);
  } else if (y == kSpacingY) {
    stepperRow(g, str::kLblSpacing, str::kSpacingNames[store::nearestLevel(kSpacingLevels, s.lineSpacingPct)], y,
               s.lineSpacingPct > kSpacingLevels[0], s.lineSpacingPct < kSpacingLevels[kLayoutLevels - 1]);
  } else {
    g.fillRect(0, kJustifyY, kScreenW, 40, pal().bg);
    useUiFont(g, pal().fg, pal().bg);
    g.setFont(uiFontSmall());
    g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.drawString(str::kLblJustify, 12, kJustifyY + 20);
    g.drawString(str::kLblIllustrations, kIllusLabelX, kJustifyY + 20);
    g.setTextDatum(lgfx::textdatum_t::top_left);
    drawToggle(g, kJustifyToggle, s.justify, pal().bg);
    drawToggle(g, kIllusToggle, s.illustrations, pal().bg);
  }
  useUiFont(g);
}

Nav SettingsScreen::tapReading(int16_t x, int16_t y) {
  store::Settings& s = ctx_.settings;
  if (backRect().contains(x, y)) {
    leaveSection();
    return Nav::None;
  }
  if (minusRect(kSizeY).contains(x, y) || plusRect(kSizeY).contains(x, y)) {
    const uint8_t prev = s.fontPx;
    s.fontPx = store::stepReadingSize(prev, plusRect(kSizeY).contains(x, y) ? +1 : -1);
    if (s.fontPx == prev) return Nav::None;
    // Carrega já (a leitura repagina ao voltar, ReaderScreen::applySettings); sem livro aberto também.
    if (applyReadingFont(ctx_) != Status::Ok) {
      s.fontPx = prev;
      applyReadingFont(ctx_);
    }
  } else if (y >= kColorsY && y < kColorsY + 40) {
    bool hit = false;
    for (uint8_t i = 0; i < 4; ++i)
      if (colorRect(i).contains(x, y)) {
        s.readingColors = store::ReadingColors(i);
        hit = true;
      }
    if (!hit) return Nav::None;
  } else if (minusRect(kMarginY).contains(x, y) || plusRect(kMarginY).contains(x, y)) {
    s.marginPx = store::stepLevel(store::kMarginLevels, s.marginPx, plusRect(kMarginY).contains(x, y) ? +1 : -1);
  } else if (minusRect(kSpacingY).contains(x, y) || plusRect(kSpacingY).contains(x, y)) {
    s.lineSpacingPct =
        store::stepLevel(store::kSpacingLevels, s.lineSpacingPct, plusRect(kSpacingY).contains(x, y) ? +1 : -1);
  } else if (y >= kJustifyY && y < kJustifyY + 40) {
    if (x < kHalfX) s.justify = !s.justify;
    else s.illustrations = !s.illustrations;
  } else {
    return Nav::None;
  }
  dirty();
  const int16_t row = y < kColorsY    ? kSizeY
                      : y < kMarginY  ? kColorsY
                      : y < kSpacingY ? kMarginY
                      : y < kJustifyY ? kSpacingY
                                      : kJustifyY;
  drawReadingRow(row);
  return Nav::None;
}

// ---- Aparência --------------------------------------------------------------------------------------------

void SettingsScreen::drawPreview() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  const Rect r = kPreview;
  drawBackdrop(g, r);
  drawTitleBar(g, Rect{r.x, r.y, r.w, 24}, str::kLblPreview);
  const Rect card{int16_t(r.x + 2), int16_t(r.y + 28), 140, 38};
  drawCard(g, card);
  drawBookIcon(g, card.x + 6, card.y + 7, p.panel);
  useUiFont(g, p.fg, p.panel);
  drawClipped(g, str::kPreviewItem, card.x + 34, card.y + (card.h - int16_t(uiLineHeight())) / 2, card.w - 38);
  drawButton(g, Rect{int16_t(r.x + 148), int16_t(r.y + 28), 76, 38}, str::kPreviewButton);
  g.drawRect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, p.line);
  useUiFont(g);
}

void SettingsScreen::drawAppearance() {
  auto& g = ctx_.display.gfx();
  // A página inteira é desenhada no tema escolhido (só código: as imagens do SD não entram na prévia).
  beginPreview(cardTheme(previewIdx_));
  drawHeader(g, str::kSecAppearance);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, pal().bg);
  for (uint8_t i = 0; i < theme::builtinCount() && i < 8; ++i)
    drawButton(g, themeRect(i), s_themeNames[i], true, i == previewIdx_);
  drawPreview();
  static const char* const kFoot[2] = {str::kBack, str::kBtnApply};
  Rect b[2];
  footerFor(g, 2, kFoot, b);
  useUiFont(g);
  endPreview();
}

Nav SettingsScreen::tapAppearance(int16_t x, int16_t y) {
  Rect b[2];
  footerRects(2, b);
  if (b[0].contains(x, y)) {  // Voltar: descarta a prévia
    go(Section::Root);
    return Nav::None;
  }
  if (b[1].contains(x, y)) {  // Aplicar
    const theme::ThemeSpec& t = theme::builtin(previewIdx_);
    if (strcmp(ctx_.settings.theme, t.id) != 0) {
      strlcpy(ctx_.settings.theme, t.id, sizeof ctx_.settings.theme);
      dirty();
      ctx_.changes |= chg::kSave;
    }
    // Sempre recarrega (mesmo tema): relê o theme.txt e as imagens trocadas no cartão.
    loadTheme(ctx_.sd.mounted() ? &ctx_.sd : nullptr, ctx_.settings.theme);
    go(Section::Root);
    return Nav::None;
  }
  for (uint8_t i = 0; i < theme::builtinCount() && i < 8; ++i) {
    if (themeRect(i).contains(x, y) && i != previewIdx_) {
      previewIdx_ = i;
      drawAppearance();
      break;
    }
  }
  return Nav::None;
}

// ---- Energia ----------------------------------------------------------------------------------------------

void SettingsScreen::drawPower() {
  auto& g = ctx_.display.gfx();
  drawHeader(g, str::kSecPower);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, pal().bg);
  for (int16_t y : {kDimY, kOffY, kSleepY}) drawPowerRow(y);
  g.setFont(uiFontSmall());
  g.setTextColor(pal().muted, pal().bg);
  drawLines(g, str::kPowerHelp, 12, kPowerHelpY, 216, 3, int16_t(g.fontHeight()));
  static const char* const kFoot[1] = {str::kBack};
  Rect b[1];
  footerFor(g, 1, kFoot, b);
  useUiFont(g);
}

// Um dos três tempos (o toque redesenha só ele).
void SettingsScreen::drawPowerRow(int16_t y) {
  auto& g = ctx_.display.gfx();
  const store::Settings& s = ctx_.settings;
  char buf[16];
  if (y == kDimY) {
    formatDuration(s.dimAfterS, buf, sizeof buf);
    wideStepper(g, str::kLblDimAfter, buf, y, s.dimAfterS > 0, s.dimAfterS < kDimSteps[5]);
  } else if (y == kOffY) {
    formatDuration(s.offAfterS, buf, sizeof buf);
    wideStepper(g, str::kLblOffAfter, buf, y, s.offAfterS > 0, s.offAfterS < kOffSteps[5]);
  } else {
    formatDuration(s.sleepAfterS, buf, sizeof buf);
    wideStepper(g, str::kLblSleepAfter, buf, y, s.sleepAfterS > 0, s.sleepAfterS < kSleepSteps[5]);
  }
  useUiFont(g);
}

Nav SettingsScreen::tapPower(int16_t x, int16_t y) {
  store::Settings& s = ctx_.settings;
  if (backRect().contains(x, y)) {
    leaveSection();
    return Nav::None;
  }
  if (wideMinus(kDimY).contains(x, y)) s.dimAfterS = stepIn(kDimSteps, s.dimAfterS, -1);
  else if (widePlus(kDimY).contains(x, y)) s.dimAfterS = stepIn(kDimSteps, s.dimAfterS, +1);
  else if (wideMinus(kOffY).contains(x, y)) s.offAfterS = stepIn(kOffSteps, s.offAfterS, -1);
  else if (widePlus(kOffY).contains(x, y)) s.offAfterS = stepIn(kOffSteps, s.offAfterS, +1);
  else if (wideMinus(kSleepY).contains(x, y)) s.sleepAfterS = stepIn(kSleepSteps, s.sleepAfterS, -1);
  else if (widePlus(kSleepY).contains(x, y)) s.sleepAfterS = stepIn(kSleepSteps, s.sleepAfterS, +1);
  else return Nav::None;
  dirty();
  ctx_.changes |= chg::kPower;
  drawPowerRow(y < kOffY ? kDimY : y < kSleepY ? kOffY : kSleepY);
  return Nav::None;
}

// ---- Sistema ----------------------------------------------------------------------------------------------

void SettingsScreen::drawSystem() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  drawHeader(g, str::kSecSystemCfg);
  g.fillRect(0, kHeaderH, kScreenW, kScreenH - kHeaderH - kFooterH, p.bg);
  drawButton(g, kBtnDiag, str::kBtnDiagnostic);
  drawButton(g, kBtnRecal, str::kBtnRecalibrateTouch);

  const int16_t lh = uiLineHeight() + 6;
  int16_t y = kBtnRecal.y + kBtnRecal.h + 10;
  char buf[48];
  auto row = [&](const char* k, const char* v) {
    useUiFont(g, p.muted, p.bg);
    g.drawString(k, 12, y);
    useUiFont(g, p.fg, p.bg);
    drawClipped(g, v, 110, y, 122);
    y += lh;
  };
  row(str::kLblVersion, CYD_FW_BUILD);
  // Bateria só com leitura plausível (CYD2USB sem bateria: GPIO35 flutua e mostraria lixo).
  const power::BatteryReading b = ctx_.battery.update(ctx_.power.readBatteryAdcMv());
  if (ctx_.settings.batteryInstalled && ctx_.battery.plausible()) {
    snprintf(buf, sizeof buf, str::kBatteryFmt, unsigned(b.cellMv / 1000), unsigned(b.cellMv % 1000 / 10),
             unsigned(b.percent));
    row(str::kLblBattery, buf);
  } else {
    row(str::kLblBattery, str::kBatteryNone);
  }
  const ReadingFont& f = ctx_.readingFont;
  snprintf(buf, sizeof buf, "%s %u px", f.sourceName(), unsigned(ctx_.settings.fontPx));
  row(str::kLblFontSource, buf);
  row(str::kLblTheme, activeTheme().name);
  static const char* const kFoot[1] = {str::kBack};
  Rect fb[1];
  footerFor(g, 1, kFoot, fb);
  useUiFont(g);
}

Nav SettingsScreen::tapSystem(int16_t x, int16_t y) {
  if (backRect().contains(x, y)) {
    leaveSection();
    return Nav::None;
  }
  if (kBtnDiag.contains(x, y)) return Nav::Diagnostic;
  if (kBtnRecal.contains(x, y)) return Nav::Calibrate;
  return Nav::None;
}

}  // namespace cyd::ui
