// Display do CYD2USB: classe LGFX própria, detecção do painel, faixas de DMA e backlight (ADR-0002/0003/0004).
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "board_cyd2usb.h"

namespace cyd::hal {

enum class PanelProfile : uint8_t { St7789, Ili9341 };
enum class PanelForce : uint8_t { None = 0, St7789 = 1, Ili9341 = 2 };

// Dispositivo LovyanGFX com os parâmetros do ESP32-2432S028 (LGFX_AutoDetect_ESP32_all.hpp), sem o autodetect
// genérico. O toque (XPT2046, SPI por software) fica preso ao painel, como na LovyanGFX.
class CydLgfx : public lgfx::LGFX_Device {
 public:
  lgfx::Bus_SPI bus;
  lgfx::Panel_ST7789 st7789;
  lgfx::Panel_ILI9341 ili9341;
  lgfx::Light_PWM light;
  lgfx::Touch_XPT2046 touch;
};

class CydDisplay {
 public:
  static constexpr uint16_t kBandH = board::kBandH;
  static constexpr uint16_t kW = board::kScreenW;
  static constexpr uint16_t kH = board::kScreenH;

  // Detecta o painel (ou usa o perfil forçado: -DCYD_PANEL_FORCE tem prioridade sobre a NVS), retrato,
  // backlight em 0 e aloca as faixas. false só se a LovyanGFX não iniciar.
  bool begin(PanelForce nvsForce = PanelForce::None);

  const char* panelName() const;
  uint8_t panelId() const { return panelId_; }      // 1º byte do RDDID (0x04): 0x85 ST7789, 0x00 ILI9341
  bool panelForced() const { return forced_; }
  bool panelIdMatched() const { return idMatched_; }  // false = ID desconhecido, perfil padrão (ST7789)
  uint32_t spiWriteHz() const { return spiHz_; }
  uint8_t rotation() const;

  uint16_t* band(uint8_t i) { return bands_[i]; }
  lgfx::LGFX_Sprite& bandSprite(uint8_t i) { return sprites_[i]; }
  uint8_t bandCount() const { return bandCount_; }
  // Envia a faixa i por DMA em y0. Espera o envio anterior terminar antes de começar; com uma faixa só,
  // espera também o fim deste envio (a faixa precisa ficar livre para o próximo desenho).
  void pushBand(uint16_t y0, uint8_t i);
  void waitDma();
  void beginFrame();  // mantém a transação SPI aberta durante uma página (o barramento é exclusivo)
  void endFrame();

  // Superfície de desenho das telas: o painel, ou o sprite da captura durante um "shot" (beginCapture).
  lgfx::LovyanGFX& gfx() { return capturing_ ? static_cast<lgfx::LovyanGFX&>(cap_) : static_cast<lgfx::LovyanGFX&>(lcd_); }
  lgfx::LGFX_Device& device() { return lcd_; }  // toque, calibração (sempre o painel)

  // Captura da tela (comando "shot"): durante beginCapture(k)/endCapture(), gfx() desenha num sprite virtual
  // de 240x320 cujo buffer é a faixa 0 deslocada de k faixas para trás, com recorte nas linhas
  // [40k, 40k + 40): redesenhar a tela inteira preenche só a faixa 0 com a faixa k, sem tocar no painel.
  // captureBand() = os 240x40 pixels, RGB565 big-endian (ordem do painel). Precisa de bandCount() > 0.
  void beginCapture(uint8_t k);
  void endCapture();
  bool capturing() const { return capturing_; }
  const uint8_t* captureBand() const { return reinterpret_cast<const uint8_t*>(bands_[0]); }

  void setBacklight(uint8_t pct);  // 0..100
  uint8_t backlight() const { return backlightPct_; }
  void sleep();
  void wake();

  bool releaseSecondBand();
  bool reacquireSecondBand();

 private:
  uint8_t readPanelId(uint8_t cmd, uint32_t* full);
  void attachBand(uint8_t i);

  CydLgfx lcd_;
  lgfx::LGFX_Sprite sprites_[2];
  lgfx::LGFX_Sprite cap_;
  bool capturing_ = false;
  uint16_t* bands_[2] = {nullptr, nullptr};
  uint8_t bandCount_ = 0;
  PanelProfile profile_ = PanelProfile::St7789;
  uint8_t panelId_ = 0xFF;
  bool forced_ = false;
  bool idMatched_ = false;
  uint32_t spiHz_ = 0;
  uint8_t backlightPct_ = 0;
  bool frameOpen_ = false;
  bool asleep_ = false;
};

}  // namespace cyd::hal
