# ADR-0002 — Biblioteca gráfica e toque: LovyanGFX com configuração própria do CYD

**Status:** Aceita (05/12/2026). A versão exata e o perfil do painel são **decisões provisórias, a
validar no hardware** (primeiro build e P-01).

## Contexto

- A tela de leitura precisa de texto corrido com antialiasing e acentos, fontes lidas do SD e baixo uso
  de RAM. A interface tem poucas telas (pesquisa §2.2).
- O CYD2USB usa, em regra, ST7789 com BGR e inversão desligada. Há lotes com ILI9341 [F1][F3][F11][F12].
- O toque XPT2046 está em pinos fora do SPI de hardware livre. O SD precisa do VSPI (ADR-0003).
- O toque embutido na TFT_eSPI assume barramento compartilhado com o display, e por isso não serve para
  o CYD [F18][F30].

## Decisão

1. **LovyanGFX**, fixada em `lovyan03/LovyanGFX @ 1.3.1` (29/11/2026) [A9][F25]. Se não compilar no
   Arduino 3.3.12, recue para 1.2.36 (30/10/2026) [A9] e registre o motivo aqui.
2. **Classe de configuração própria** (`src/hal/CydDisplay`), que replica os parâmetros do 2432S028 do
   `LGFX_AutoDetect_ESP32_all.hpp` [F14] sem usar o autodetect genérico, que testa dezenas de placas:
   - **Painel:** no boot, lê o ID do painel (comando `0x04`). `0x85` → ST7789 (BGR, inversão desligada);
     `0x00` → ILI9341 [F14]. A flag `-DCYD_PANEL_FORCE=ST7789|ILI9341` força o perfil. O perfil ativo
     aparece no diagnóstico (RF-11).
   - **Frequência de escrita:** a do autodetect (80 MHz no ST7789, 40 MHz no ILI9341) [F14]. Se houver
     artefatos, baixe para 40 MHz.
   - **Toque:** `Touch_XPT2046` com `spi_host = -1` (SPI por software) nos pinos 25/32/39/33, com IRQ no
     36 [F14].
   - **Backlight:** `Light_PWM` no GPIO21 [F14].
   - **Rotação:** retrato. O `offset_rotation` do painel e do toque deve ser validado na placa (P-01),
     porque a LovyanGFX aplica `offset_rotation = 2` ao toque no ST7789 e ao painel no ILI9341 [F14].
3. **Calibração do toque:** `calibrateTouch()` da LovyanGFX gera 8 valores `uint16_t`, gravados na
   **NVS** (ADR-0012). Assim, o toque funciona mesmo sem cartão (RF-03).
4. **Sem LVGL.** O LVGL pede heap de mais de 2 KB (48 KB recomendados), pilha de mais de 8 KB e buffer de
   desenho [F26], e não traz ganho para paginar texto.

## Alternativas consideradas

- **TFT_eSPI** com o perfil `cyd2usb` [F3] + XPT2046_Touchscreen (MIT) [F70] ou XPT2046_Bitbang
  (GPL-3.0, compatível com o projeto) [F71]. Funciona, mas a última release é de 03/2024 [F21], e o
  perfil de painel é fixado em tempo de compilação. **Plano B**, caso a LovyanGFX falhe no hardware.
- **LVGL sobre LovyanGFX.** Rejeitado pelo custo de RAM [F26].
- **Autodetect completo da LovyanGFX.** Mais código e mais tempo de boot, e é uma "caixa-preta" para um
  único modelo de placa.

## Consequências

- O núcleo da LovyanGFX tem licença FreeBSD, compatível com GPL [F22][F32]. **Nunca referencie as fontes
  IPA (`lgfxJapan*`)** [F22][F32]. Verificação no checklist de build: `xtensa-esp32-elf-nm firmware.elf`
  não deve listar símbolos `lgfxJapan`/`IPA`.
- A LovyanGFX traz decodificadores JPEG/PNG usados nas miniaturas de capa (ADR-0006). Confira a licença
  deles antes de usá-los na Fase 2 **(não verificado)**.
- Toda a dependência da LovyanGFX fica em `src/hal` e `src/ui`. Nenhum módulo de `lib/` a inclui
  (ADR-0011).
