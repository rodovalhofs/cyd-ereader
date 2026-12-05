# ADR-0003 — Barramentos SPI: display no HSPI, microSD sozinho no VSPI, toque por software

**Status:** Aceita (05/12/2026). As frequências são **provisórias, a validar no hardware**.

## Contexto

- O ESP32 tem dois SPI de uso geral (SPI2/HSPI e SPI3/VSPI) [F15]. No CYD, display, toque e SD usam
  pinos próprios. Com três dispositivos, um deles precisa de SPI por software [F8].
- Os exemplos oficiais de toque e de SD inicializam os dois no VSPI e brigam pelo barramento [F4][F5].
- Os pinos do display (12/13/14/15) e do SD (18/19/23/5) são pinos IO_MUX nativos e aceitam até 80 MHz.
  Pela matriz GPIO, o teto é 40 MHz [F15].

## Decisão

| Dispositivo | Barramento | Pinos | Frequência inicial |
|---|---|---|---|
| Display | HSPI (SPI2), com DMA | 13/12/14, CS 15, DC 2 | conforme ADR-0002 (80/40 MHz) [F14] |
| microSD | **VSPI (SPI3), exclusivo** | 18/19/23, CS 5 | começar em **20 MHz**, subir para 40 MHz se o checklist passar; 80 MHz só se for estável em leitura longa (o exemplo usa 80 MHz, valor não validado no CYD2USB [F5]) |
| Toque XPT2046 | SPI por software (LovyanGFX, `spi_host = -1`) | 25/32/39/33, IRQ 36 | o padrão da LovyanGFX [F14] |

- O microSD usa a biblioteca `SD` do core (FatFs), chamada com `SD.begin(5, spiVSPI, freq)` através do
  adaptador `SdFileSystem` (ADR-0012). Nomes longos com acentos (P-10) entram no checklist.
- Ordem de inicialização: display → toque → SD. Há relato, não resolvido, de que a ordem SD × display
  afeta a LovyanGFX [F75] **(não verificado)**. Se houver problema, teste a ordem inversa e registre o
  resultado aqui.

## Alternativas consideradas

- **Toque e SD no VSPI, com troca de barramento em tempo de execução** (projeto citado em [F8]).
  Rejeitada: cria disputa e estado frágil, e o toque é lento de qualquer jeito.
- **Toque por hardware e SD por software.** Rejeitada: o SD é o dispositivo de maior vazão (fontes,
  livros, cache).
- **SdFat (MIT) [F72] no lugar de `SD`.** Fica como plano B se o desempenho ou os nomes longos falharem.
  A `SD` do core é a opção mais simples para começar.

## Consequências

- Display e SD transferem em paralelo: o DMA de uma faixa para a tela acontece enquanto o próximo glifo
  é lido do SD.
- O toque fica livre de qualquer barramento compartilhado. A leitura por software é lenta, mas basta
  para eventos de toque.
- O GPIO36 (IRQ do toque) é só entrada. Ele serve para detectar toque sem consultar o SPI, e também como
  fonte de despertar (ADR-0010).
