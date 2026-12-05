#include "hal/CydDisplay.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

namespace cyd::hal {
namespace {

#define CYD_STR2(x) #x
#define CYD_STR(x) CYD_STR2(x)

constexpr size_t kBandPixels = size_t(board::kScreenW) * board::kBandH;
constexpr size_t kBandBytes = kBandPixels * 2;  // 19.200 B (ADR-0004)

// Faixa 1 estática (arquitetura §5.1): a RAM interna do ESP32 (.bss) é endereçável pelo DMA.
alignas(4) uint16_t s_band0[kBandPixels];

constexpr uint8_t kIdSt7789 = 0x85;
constexpr uint8_t kIdIli9341 = 0x00;

PanelForce buildForce() {
#ifdef CYD_PANEL_FORCE
  const char* f = CYD_STR(CYD_PANEL_FORCE);
  if (strcmp(f, "ST7789") == 0) return PanelForce::St7789;
  if (strcmp(f, "ILI9341") == 0) return PanelForce::Ili9341;
#endif
  return PanelForce::None;
}

}  // namespace

// Mesma sequência de _read_panel_id do autodetect da LovyanGFX (comando, 1 bit de dummy, 4 bytes).
uint8_t CydDisplay::readPanelId(uint8_t cmd, uint32_t* full) {
  lgfx::Bus_SPI probe;
  auto cfg = probe.config();
  cfg.freq_write = 8000000;
  cfg.freq_read = 8000000;
  cfg.use_lock = true;
  cfg.dma_channel = 0;  // sem DMA na detecção (nota do autodetect da LovyanGFX)
  cfg.spi_host = SPI2_HOST;
  cfg.pin_mosi = board::kTftMosi;
  cfg.pin_miso = board::kTftMiso;
  cfg.pin_sclk = board::kTftSck;
  cfg.pin_dc = board::kTftDc;
  cfg.spi_mode = 0;
  cfg.spi_3wire = false;
  probe.config(cfg);
  probe.init();

  lgfx::gpio_hi(board::kTftCs);
  lgfx::pinMode(board::kTftCs, lgfx::pin_mode_t::output);

  probe.beginTransaction();
  lgfx::gpio_hi(board::kTftCs);
  probe.writeCommand(0, 8);
  probe.wait();
  lgfx::gpio_lo(board::kTftCs);
  probe.writeCommand(cmd, 8);
  probe.beginRead(1);
  uint32_t res = 0;
  for (int i = 0; i < 4; ++i) res += (probe.readData(8) & 0xFF) << (i * 8);
  probe.endTransaction();
  lgfx::gpio_hi(board::kTftCs);
  probe.release();
  if (full) *full = res;
  return uint8_t(res & 0xFF);
}

bool CydDisplay::begin(PanelForce nvsForce) {
  PanelForce force = buildForce();
  if (force == PanelForce::None) force = nvsForce;

  uint32_t full = 0;
  panelId_ = readPanelId(0x04, &full);
  if (force != PanelForce::None) {
    forced_ = true;
    profile_ = force == PanelForce::Ili9341 ? PanelProfile::Ili9341 : PanelProfile::St7789;
    idMatched_ = false;
  } else if (panelId_ == kIdSt7789) {
    profile_ = PanelProfile::St7789;
    idMatched_ = true;
  } else if (panelId_ == kIdIli9341 && [&] {
               uint32_t st = 0;  // RDDST (0x09) diferente de 0 distingue ILI9341 de "nada respondeu"
               readPanelId(0x09, &st);
               return (st & 0xFFFFFF) != 0;
             }()) {
    profile_ = PanelProfile::Ili9341;
    idMatched_ = true;
  } else {
    profile_ = PanelProfile::St7789;  // o perfil comum do CYD2USB (ADR-0002)
    idMatched_ = false;
  }
  log_i("painel: id=0x%02X (0x%08lX) perfil=%s forcado=%d", panelId_, (unsigned long)full, panelName(), forced_);

  const bool st = profile_ == PanelProfile::St7789;
  spiHz_ = st ? 80000000 : 40000000;

  {
    auto cfg = lcd_.bus.config();
    cfg.spi_host = SPI2_HOST;  // HSPI (ADR-0003)
    cfg.spi_mode = 0;
    cfg.freq_write = spiHz_;
    cfg.freq_read = 16000000;
    cfg.spi_3wire = false;
    cfg.use_lock = true;
    cfg.dma_channel = SPI_DMA_CH_AUTO;
    cfg.pin_sclk = board::kTftSck;
    cfg.pin_mosi = board::kTftMosi;
    cfg.pin_miso = board::kTftMiso;
    cfg.pin_dc = board::kTftDc;
    lcd_.bus.config(cfg);
  }
  lgfx::Panel_Device* panel = st ? static_cast<lgfx::Panel_Device*>(&lcd_.st7789)
                                 : static_cast<lgfx::Panel_Device*>(&lcd_.ili9341);
  {
    auto cfg = panel->config();
    cfg.pin_cs = board::kTftCs;
    cfg.pin_rst = board::kTftRst;
    cfg.pin_busy = -1;
    cfg.bus_shared = false;
    cfg.readable = true;
    cfg.offset_rotation = st ? 0 : 2;  // autodetect: rotação 2 no painel ILI9341 (validar, P-01)
    panel->config(cfg);
  }
  {
    auto cfg = lcd_.light.config();
    cfg.pin_bl = board::kTftBl;
    cfg.freq = 12000;
    cfg.pwm_channel = 7;
    cfg.invert = false;
    cfg.offset = 0;
    lcd_.light.config(cfg);
  }
  {
    auto cfg = lcd_.touch.config();
    cfg.x_min = 300;
    cfg.x_max = 3900;
    cfg.y_min = 3700;
    cfg.y_max = 200;
    cfg.pin_int = board::kTouchIrq;  // getTouchRaw não consulta o SPI se o PENIRQ estiver alto
    cfg.bus_shared = false;
    cfg.spi_host = -1;  // SPI por software
    cfg.pin_sclk = board::kTouchClk;
    cfg.pin_mosi = board::kTouchMosi;
    cfg.pin_miso = board::kTouchMiso;
    cfg.pin_cs = board::kTouchCs;
    cfg.offset_rotation = st ? 2 : 0;  // autodetect: rotação 2 no toque do ST7789 (validar, P-01)
    lcd_.touch.config(cfg);
  }
  panel->setBus(&lcd_.bus);
  panel->setLight(&lcd_.light);
  panel->setTouch(&lcd_.touch);
  lcd_.setPanel(panel);

  lcd_.setBrightness(0);  // backlight só depois do primeiro quadro (§9)
  backlightPct_ = 0;
  if (!lcd_.init()) return false;
  lcd_.setRotation(0);  // retrato 240x320
  lcd_.fillScreen(TFT_BLACK);

  bands_[0] = s_band0;
  attachBand(0);
  bandCount_ = 1;
  reacquireSecondBand();
  return true;
}

void CydDisplay::attachBand(uint8_t i) {
  sprites_[i].setColorDepth(16);
  sprites_[i].setBuffer(bands_[i], kW, kBandH, 16);
}

const char* CydDisplay::panelName() const {
  return profile_ == PanelProfile::St7789 ? "ST7789" : "ILI9341";
}

uint8_t CydDisplay::rotation() const { return const_cast<CydLgfx&>(lcd_).getRotation(); }

void CydDisplay::waitDma() { lcd_.waitDMA(); }

void CydDisplay::beginCapture(uint8_t k) {
  lcd_.waitDMA();  // a faixa 0 pode estar indo para o painel
  // Ponteiro "virtual" do sprite de 240x320: a linha 40k cai no início da faixa 0. Só as linhas do recorte
  // são escritas, todas dentro dos 19.200 B da faixa (o resto do buffer virtual nunca é tocado).
  const uintptr_t base = reinterpret_cast<uintptr_t>(bands_[0]) - uintptr_t(k) * kBandBytes;
  cap_.setColorDepth(16);
  cap_.setBuffer(reinterpret_cast<void*>(base), kW, kH, 16);
  cap_.setClipRect(0, int32_t(k) * kBandH, kW, kBandH);
  cap_.fillScreen(TFT_BLACK);  // recortado: limpa só a faixa
  capturing_ = true;
}

void CydDisplay::endCapture() {
  capturing_ = false;
  cap_.clearClipRect();
}

void CydDisplay::beginFrame() {
  if (!frameOpen_) {
    lcd_.startWrite();
    frameOpen_ = true;
  }
}

void CydDisplay::endFrame() {
  if (frameOpen_) {
    lcd_.waitDMA();
    lcd_.endWrite();
    frameOpen_ = false;
  }
}

void CydDisplay::pushBand(uint16_t y0, uint8_t i) {
  lcd_.waitDMA();
  // O sprite de 16 bpp guarda RGB565 com bytes trocados (ordem do painel): envio direto, sem conversão.
  lcd_.pushImageDMA(0, y0, kW, kBandH, reinterpret_cast<const lgfx::swap565_t*>(bands_[i]));
  if (bandCount_ < 2) lcd_.waitDMA();
}

void CydDisplay::setBacklight(uint8_t pct) {
  if (pct > 100) pct = 100;
  backlightPct_ = pct;
  lcd_.setBrightness(uint8_t((uint16_t(pct) * 255 + 50) / 100));
}

void CydDisplay::sleep() {
  if (asleep_) return;
  lcd_.waitDMA();
  lcd_.sleep();
  asleep_ = true;
}

void CydDisplay::wake() {
  if (!asleep_) return;  // SLPOUT só quando de fato dormindo
  lcd_.wakeup();
  asleep_ = false;
}

bool CydDisplay::releaseSecondBand() {
  if (bandCount_ < 2) return false;
  lcd_.waitDMA();
  sprites_[1].deleteSprite();
  heap_caps_free(bands_[1]);
  bands_[1] = nullptr;
  bandCount_ = 1;
  return true;
}

bool CydDisplay::reacquireSecondBand() {
  if (bandCount_ >= 2) return true;
  void* p = heap_caps_malloc(kBandBytes, MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
  if (!p) {
    log_w("faixa 2: sem memoria (%u B); seguindo com 1 faixa", unsigned(kBandBytes));
    return false;
  }
  bands_[1] = static_cast<uint16_t*>(p);
  attachBand(1);
  bandCount_ = 2;
  return true;
}

}  // namespace cyd::hal
