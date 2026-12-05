# cyd-ereader

![versão](https://img.shields.io/badge/vers%C3%A3o-0.2.0-blue)

Leitor de e-books para a placa **CYD ESP32-2432S028** (versão CYD2USB, com duas portas USB). Lê TXT e EPUB
direto do microSD, navega em catálogos OPDS pelo Wi-Fi e tem um conversor para o PC. Firmware em C++ com
PlatformIO e Arduino-ESP32.

## Status

**Versão 0.2.0** (fase 2a, desempenho; versão atual do branch, ainda não lançada). A 0.1.0 entregou a
fundação: tela, toque, microSD, biblioteca por pastas, leitura de TXT, diagnóstico e energia básica. A 0.2.0
traz a virada de página e a abertura rápidas, a bancada serial, o OTA pela serial e o versionamento. O
EPUB ainda não começou.

- Histórico de mudanças: [`CHANGELOG.md`](CHANGELOG.md).
- Política de versões (SemVer, fases → versões, tags): [`docs/versionamento.md`](docs/versionamento.md).
  A versão fica num lugar só, `[cyd] version` no `platformio.ini`, e aparece no boot, no `PING` e no
  diagnóstico, com o hash do git (`0.2.0+g1a2b3c4`).

## Funcionalidades

Planejadas por fase. Os requisitos completos estão em [`docs/requisitos.md`](docs/requisitos.md).

| Fase | Entrega |
|---|---|
| 1. Fundação | Tela e cores, toque calibrado, microSD, biblioteca com coleções (subpastas), leitura de TXT em UTF-8 e CP1252, percentual, retomada de posição, diagnóstico, dormir e acordar |
| 2. EPUB | Leitura de EPUB 2 e 3 sem DRM, capítulos, sumário, cache de paginação, capas |
| 3. Wi-Fi e OPDS | Configuração de Wi-Fi, catálogos OPDS (Project Gutenberg em PT-BR por padrão), busca e download para o microSD |
| 4. Conversor no PC | Processamento em lote de EPUB e TXT no Windows 11, com relatório |
| 5. Refinamento | Fonte e tamanho, margens, temas, brilho, marcadores, barra de status, indicador de bateria, economia automática |
| 6. Entrega 1.0 | Binário pronto para gravação, manual do usuário em PT-BR, tela "Sobre" |

Fora da 1.0: DRM, OPDS 2.0, catálogos com login, PDF, MOBI, imagens dentro do texto e Bluetooth.

## Hardware

- **Placa:** CYD2USB (ESP32-WROOM-32, 4 MB de flash, **sem PSRAM**), tela de 240 × 320 (ST7789 ou ILI9341),
  toque resistivo XPT2046, microSD e Wi-Fi 2,4 GHz.
- **Alimentação:** USB para gravar e depurar. Para uso portátil, a montagem de bateria de lítio é externa,
  sem modificar a placa. Veja [`docs/hardware/bateria.md`](docs/hardware/bateria.md).

## Como compilar e gravar

Pré-requisitos: Windows 11, Python 3.12 e PlatformIO Core. Os comandos usam `python -m platformio` a partir
da raiz do repositório.

```
python -m platformio run -e cyd2usb                  # compila
python -m platformio run -e cyd2usb -t upload        # grava na placa
python -m platformio device monitor -b 115200        # monitor serial
```

- Se houver mais de uma porta COM, acrescente `-p COMx` (por exemplo, `-p COM5`).
- Use cabo USB com dados. Um cabo USB-C↔USB-C não funciona no CYD2USB.

> Ambientes do `platformio.ini`: `cyd2usb` (firmware, monitor a 115200), `cyd2usb_legacy` (caminho de
> desempenho da fase 1, para a comparação A/B) e `native` (testes no PC). Depois que a placa tiver um
> firmware com OTA, grave pela serial sem os botões: `python tools/ota/serial_ota.py --port COM5 flash
> .pio/build/cyd2usb/firmware.bin` (docs/teste-hardware.md §0.3.1). As
> versões fixadas estão no ADR-0001 e em `docs/arquitetura.md` §16.3.

## Testes

**Testes nativos (no PC, sem placa):**

```
python -m platformio test -e native
```

A lógica pura de `lib/` roda no PC com Unity. O ambiente `native` precisa de um GCC no PATH. O ADR-0011
indica o MSYS2 em `C:\msys64\mingw64\bin`.

Os scripts `tools/test-native.ps1` (PowerShell) e `tools/test-native.sh` (Git Bash) põem o MSYS2 no PATH e
rodam o comando acima, repassando argumentos (por exemplo, `-f test_text` para uma só suíte).

**Testes na placa:** checklist manual em [`docs/teste-hardware.md`](docs/teste-hardware.md), com o
diagnóstico do aparelho.

**Corpus de teste:** os TXT de teste são gerados por script:

```
python -I tools/fixtures/gen_txt_corpus.py
```

Os arquivos ficam em `test/fixtures/txt/`. Veja [`test/fixtures/README.md`](test/fixtures/README.md).

**Fontes de leitura (VLW):** os arquivos `data/fonts/literata-17.vlw` e `literata-20.vlw` já estão versionados.
Para regenerar (ou gerar a fonte de teste de `test/fixtures/unit/font/`):

```
python tools/fontgen/fontgen.py
```

Não use `-I` aqui: o `freetype-py` fica no site-packages do usuário. Veja
[`tools/fontgen/README.md`](tools/fontgen/README.md).

## Preparar o microSD

1. Formate o cartão em FAT32 (até 32 GB).
2. Crie a pasta `/books/` e copie os TXT (subpastas viram coleções).
3. Crie `/.cyd/fonts/` e copie para lá os arquivos de `data/fonts/*` (`literata-17.vlw`, `literata-20.vlw`
   e `OFL.txt`). A fonte padrão de leitura é `literata-20.vlw`. Sem fonte no cartão, o firmware segue sem
   fonte de leitura.
4. Ejete com segurança, insira na placa e grave o firmware (seção anterior). O restante de `/.cyd/` é
   criado pelo firmware.

## Cartão microSD

Formato **FAT32**, até 32 GB. Os livros ficam em `/books/`. Cada subpasta vira uma **coleção** na biblioteca.
O firmware guarda os próprios dados em `/.cyd/`.

```
/books/
  livro.txt
  Contos/                  (coleção)
    outro.txt
    Subcoleção/            (coleção dentro de coleção, até 4 níveis)
      mais.txt
  .oculto/                 (pastas e arquivos que começam com "." são ignorados)
/.cyd/                     (criada pelo firmware; não edite)
  settings.txt
  fonts/                   (fontes de leitura, geradas por tools/fontgen)
  books/<BookId>/          (progresso e caches por livro)
```

O firmware cria `/.cyd/` sozinho, mas as fontes de leitura precisam ser copiadas para `/.cyd/fonts/`.

## Documentação

| Documento | Conteúdo |
|---|---|
| [`docs/requisitos.md`](docs/requisitos.md) | O que o produto faz, requisitos funcionais, não funcionais e metas |
| [`docs/arquitetura.md`](docs/arquitetura.md) | Módulos, memória, armazenamento, energia e especificação da Fase 1 |
| [`docs/adr/`](docs/adr/) | Decisões de arquitetura (ADR-0001 a ADR-0012) |
| [`docs/roadmap.md`](docs/roadmap.md) | Fases e critérios de aceite |
| [`docs/teste-hardware.md`](docs/teste-hardware.md) | Checklist de validação na placa |
| [`docs/hardware/bateria.md`](docs/hardware/bateria.md) | Montagem da bateria de lítio |
| [`docs/pesquisa/fase1-pesquisa-tecnica.md`](docs/pesquisa/fase1-pesquisa-tecnica.md) | Pesquisa técnica da Fase 1, com as fontes |
| [`docs/versionamento.md`](docs/versionamento.md) | Política de versões (SemVer), mapa de fases para versões e tags |
| [`CHANGELOG.md`](CHANGELOG.md) | Mudanças por versão |
| [`CONTEXT.md`](CONTEXT.md) | Glossário do projeto (livro, coleção, posição, faixa etc.) |

## Licença

Código sob **GPL-3.0** (arquivo [`LICENSE`](LICENSE)).

As fontes OFL (SIL Open Font License 1.1) são de terceiros: a Literata, usada na leitura, fica no microSD, e
a Noto Sans, usada na interface, fica embutida no firmware. Os arquivos de licença OFL acompanham as fontes,
e os avisos de terceiros ficam no repositório, conforme o RNF-10 de `docs/requisitos.md`.
