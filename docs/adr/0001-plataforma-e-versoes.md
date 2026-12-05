# ADR-0001 — Plataforma, framework e versões fixadas

**Status:** Aceita (05/12/2026). Reavaliar o Arduino 4.0 no início da Fase 3.

## Contexto

- O Arduino-ESP32 4.0.0 saiu em 19/11/2026 (ESP-IDF 6.1.1) e a plataforma oficial `espressif32` 9.0.0
  passou a usá-lo em 30/11/2026. O 4.0 quebra compatibilidade: Mbed TLS 4.0, duty do LEDC, retorno de
  `analogReadMilliVolts`, remoção de headers IDF 5.x [F53][F61][F62].
- A plataforma `espressif32` 8.0.0 (19/10/2026) traz o Arduino 3.3.12. O pioarduino 55.03.313 traz o
  3.3.13 [F62][F63].
- Ninguém verificou se LovyanGFX e TFT_eSPI funcionam no core 4.0 [F21] (pesquisa §6.1).
- O RNF-14 exige build reprodutível, com versões fixadas.

## Decisão

| Item | Valor |
|---|---|
| Build | PlatformIO + framework Arduino |
| Plataforma do firmware | `platform = espressif32 @ 8.0.0` (Arduino-ESP32 3.3.12, ESP-IDF 5.5.x) [F62] |
| Placa | `board = esp32dev` (4 MB, `flash_mode: dio`, `maximum_ram_size: 327680`) [F65]. A pinagem fica em `include/board_cyd2usb.h`, não em `build_flags` espalhadas |
| Plataforma de testes | `platform = native @ 1.2.1` (versão mais recente no registro, de 28/05/2022) [A9] |
| Partições | `board_build.partitions = min_spiffs.csv`: `app0` e `app1` com 0x1E0000 (1.966.080 B) cada, `nvs` de 0x5000, `spiffs` de 0x20000 (não usada) e `coredump` de 0x10000 [A5]. É o mesmo esquema dos exemplos do repositório CYD [F4] |

## Alternativas consideradas

- **Arduino 4.0 (`espressif32` 9.0.0).** Tem apenas 2 semanas de vida, as bibliotecas gráficas não foram
  validadas nele e o Mbed TLS 4.0 muda a validação de certificados [F53]. Fica para depois.
- **pioarduino 55.03.313 (Arduino 3.3.13).** É só um patch acima. Mas não é o registro oficial, e o
  ganho não compensa uma segunda fonte de pacotes.
- **ESP-IDF puro.** Dá mais controle de memória, mas perde a LovyanGFX "pronta" e os exemplos do CYD, e
  aumenta o custo para um único desenvolvedor.
- **Board `jczn_2432s028r`.** Só existe no pioarduino, usa `qio` [F64] e não ajuda: a pinagem continua
  sendo nossa.
- **`huge_app.csv` (app de 3 MB, sem OTA).** Inviabiliza o RNF-15 (deixar a OTA possível). O
  `min_spiffs` já dá quase 1,9 MB por app.

## Consequências

- Use APIs do core 3.x (`ledcAttach` [F54]). Evite headers IDF que o 4.0 remove (`driver/adc.h` [F53])
  para facilitar a migração futura.
- O TLS da Fase 3 roda sobre o Mbed TLS do IDF 5.5. As medições do M-10 valem para essa versão.
- A partição `coredump` (64 KB) permite analisar reinícios inesperados (RNF-08) com `pio` e
  `espcoredump`.
- O PlatformIO Core **não está instalado** na máquina de desenvolvimento (não está no PATH). A Fase 1
  começa instalando-o.
- Fecha a pergunta P-11.
