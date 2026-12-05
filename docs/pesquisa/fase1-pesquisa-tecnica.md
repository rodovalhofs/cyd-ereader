# Pesquisa técnica — Fase 1 (cyd-ereader)

> Levantamento feito em 05/12/2026 com base em fontes primárias: datasheets e documentação da
> Espressif, código-fonte e README das bibliotecas, repositório `witnessmenow/ESP32-Cheap-Yellow-Display`,
> documentação do PlatformIO e dos catálogos OPDS. Cada afirmação traz a referência `[Fn]` da seção
> **Fontes**. Itens marcados **(não verificado)** ainda não foram confirmados por fonte primária ou
> no hardware. Contas próprias aparecem como **(cálculo)**. As seções "Recomendações" e "Riscos"
> são **opinião técnica**, não fatos.

Placa-alvo: ESP32-2432S028 com duas portas USB (micro-USB + USB-C), chamada "CYD2USB".
ESP32-WROOM-32, 4 MB de flash, sem PSRAM.

---

## 1. Hardware do CYD2USB

### 1.1 Controlador da tela

| Fonte | O que diz sobre o CYD2USB |
|---|---|
| `cyd.md` do repositório CYD [F1] | Existe uma placa com a mesma etiqueta ESP32-2432S028 e duas portas USB, e nela "the colours are inverted on the display". Correções sugeridas: selecionar o ambiente `cyd2usb` no PlatformIO, usar o `User_Setup.h` do CYD2USB ou chamar `tft.invertDisplay(1)`. Também cita um problema de gama ("seems to help") com escrita em `ILI9341_GAMMASET`. |
| `DisplayConfig/CYD2USB/User_Setup.h` [F3] e `platformio.ini` dos exemplos [F4] | Ambiente `cyd2usb`: `ST7789_DRIVER`, `TFT_RGB_ORDER=TFT_BGR`, `TFT_INVERSION_OFF`. Ambiente `cyd` (uma USB): `ILI9341_2_DRIVER`. |
| rzeldent/platformio-espressif32-sunton [F11] | Tabela de placas: `ESP32-2432S028R` (micro-USB) usa ILI9341; `Rv2` (USB-C) usa ILI9341; `Rv3` ("USB-C + micro USB") usa **ST7789**. |
| LovyanGFX, autodetecção [F14] | Para o 2432S028, lê o ID do painel (comando `0x04`) e distingue ILI9341 (ID `0x00`) de ST7789 (ID `0x85`). Com isso, o mesmo firmware sobe nas duas versões. |
| AKHYui/Ereader-Cheap-Yellow-Display [F12] (fonte secundária) | "boards with two ports (Micro-USB + USB-C) use an ST7789", configurado como "ST7789 + no inversion + BGR". |

**Conclusão:** o CYD2USB usa, em regra, **ST7789**. As fontes concordam com a configuração
**ST7789 + BGR + inversão desligada**. A placa física ainda precisa confirmar isso, porque há lotes
diferentes [F11][F12].

**Por que as cores aparecem "invertidas":** na TFT_eSPI, a sequência de inicialização do ST7789 envia
`INVON` por padrão [F13, `ST7789_Init.h`]. Com `TFT_INVERSION_OFF`, a biblioteca envia `INVOFF` em
seguida [F13, `TFT_eSPI.cpp`]. Ou seja, o painel do CYD2USB não usa a inversão que a maioria dos ST7789
IPS exige. Isso explica a nota "colours are inverted" [F1] **(interpretação)**.

**Rotação e espelhamento:** os exemplos usam `tft.setRotation(1)` para paisagem [F4]. Na LovyanGFX, a
configuração do ST7789 do 2432S028 aplica `offset_rotation = 2` ao **toque**. A do ILI9341 aplica
`offset_rotation = 2` ao **painel** [F14]. A orientação retrato do produto precisa ser validada na placa
**(não verificado)**.

### 1.2 Pinagem

| Função | GPIO | Barramento | Fonte |
|---|---|---|---|
| TFT MOSI / MISO / SCLK | 13 / 12 / 14 | HSPI (SPI2) | [F2][F3][F10] |
| TFT CS / DC | 15 / 2 | — | [F2][F3] |
| TFT RST | não ligado (`-1`, usa o reset da placa) | — | [F3] |
| Backlight | 21 (nível alto acende) | PWM via LEDC | [F2][F3][F6] |
| Toque XPT2046 CLK / MOSI / MISO / CS / IRQ | 25 / 32 / 39 / 33 / 36 | os exemplos usam VSPI com pinos remapeados | [F2][F4][F10] |
| microSD SCK / MISO / MOSI / CS | 18 / 19 / 23 / 5 | VSPI (SPI3), pinos padrão | [F2][F5][F10] |
| LED RGB R / G / B | 4 / 16 / 17 (ativo em nível baixo) | — | [F2][F10] |
| LDR (sensor de luz) | 34 (entrada analógica) | ADC1_CH6 | [F2][F7][F16] |
| Alto-falante | 26 (amplificador; DAC/I2S) | — | [F2] |
| Botão BOOT | 0 | — | [F2] |
| Livres nos conectores | 22, 27 (CN1); 35 (P3, só entrada) | — | [F2] |

**Observações de hardware**
- Os pinos do display (12, 13, 14, 15) são os pinos nativos IO_MUX do SPI2. Os do microSD (18, 19, 23, 5)
  são os nativos do SPI3. Pinos IO_MUX aceitam até 80 MHz; pela matriz GPIO, o teto é de 40 MHz
  [F15]. Os pinos do toque (25, 32, 39, 33) não são nativos e passam pela matriz [F15] **(cálculo a
  partir da tabela)**.
- As configurações do repositório usam `SPI_FREQUENCY=55000000` para o display [F3][F4]. A LovyanGFX
  usa 80 MHz na escrita do ST7789 e 40 MHz no ILI9341 [F14].
- Os GPIO 34 a 39 são somente entrada e não têm pull-up/pull-down por software [F16]. Isso afeta o LDR
  (34), o IRQ do toque (36) e o MISO do toque (39).
- O ADC2 não funciona com Wi-Fi ativo [F16]. O LDR fica no ADC1 (GPIO34), então funciona com Wi-Fi
  [F16].
- O exemplo do LDR usa `analogSetAttenuation(ADC_0db)` [F7]. O repositório lista um mod de hardware
  para ampliar a faixa do LDR, por ela ser "pretty limited" [F9]. O README de um case do repositório
  alerta que a luz do backlight interfere na leitura se não houver barreira física
  (https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/3dModels/Markus_CYD_Simple_Case/readme.md).
- Backlight com PWM: o exemplo usa LEDC a 5 kHz com 12 bits [F6]. No core 3.x, `ledcAttach(pin, freq,
  bits)` substitui `ledcSetup` + `ledcAttachPin` [F54]. No core 4.0, o duty máximo passa a ser
  `1 << resolução` [F53]. A LovyanGFX já configura PWM no GPIO21, canal 7 [F14].
- USB-C do CYD2USB: não tem resistores nas linhas CC, por isso **não funciona com cabo USB-C↔USB-C**.
  Use cabo USB-A↔USB-C [F1].
- Gravação: se aparecer "Wrong boot mode detected (0x13)", a correção documentada é trocar o capacitor
  EN-GND por um de 1 a 10 µF. Na versão Type-C, ele é o C5 [F8].

### 1.3 Conflitos conhecidos

- **Display, toque e SD em barramentos diferentes.** O ESP32 tem dois SPI de uso geral (SPI2 e SPI3)
  [F15]. No CYD, cada um dos três dispositivos usa pinos próprios. Para usar os três ao mesmo tempo,
  um deles precisa de SPI por software. A recomendação do repositório é fazer isso no toque, com
  XPT2046_Bitbang [F8][F76].
- Os exemplos oficiais de toque inicializam `SPIClass(VSPI)` nos pinos do toque [F4]. O exemplo de SD
  usa `SPIClass(VSPI)` nos pinos padrão [F5]. **Os dois disputam o VSPI.** Há um projeto do repositório
  que troca o barramento entre SD e toque em tempo de execução [F8, projeto GymSession citado lá].
- A LovyanGFX, na autodetecção do 2432S028, configura o XPT2046 com `spi_host = -1`, ou seja, SPI por
  software, nos pinos 25/32/39/33 [F14]. Isso deixa o VSPI livre para o microSD.
- O suporte de toque embutido na TFT_eSPI assume o toque **no mesmo barramento do display** [F18].
  Por isso não serve para o CYD [F30].
- A TFT_eSPI orienta definir `TFT_MISO/MOSI/SCLK` explicitamente quando SD e display compartilham
  barramento [F18]. No CYD eles não compartilham.
- Há relato de ordem de inicialização SD × display afetando o funcionamento com LovyanGFX. A issue
  foi fechada por inatividade, sem solução [F75, #634] **(não verificado)**.

---

## 2. Biblioteca gráfica: TFT_eSPI × LovyanGFX × LVGL

### 2.1 Framebuffer completo cabe?

- Conta: 320 × 240 × 2 bytes = **153.600 bytes** **(cálculo)**.
- O ESP32 tem 520 KB de SRAM, sendo 320 KB de DRAM. A alocação estática de DRAM é limitada a 160 KB;
  o restante só pode ser alocado como heap em tempo de execução [F17].
- README da TFT_eSPI: no ESP32 sem PSRAM, um sprite de 16 bits fica "limited to about 200x200 pixels
  (~80Kbytes)". Um sprite de 8 bits chega a 320×240 (~76 KB). Um de 1 bit ocupa 9.600 bytes para a
  tela inteira [F18].
- Projeto de leitor no CYD (sem PSRAM): "its largest contiguous free block is only ~80 KB". Ele
  renderiza em uma única faixa de 240×64 com DMA [F12] (fonte secundária).

**Conclusão:** um framebuffer de 16 bpp da tela inteira **não cabe** como bloco único. Alternativas
viáveis **(cálculo)**:

| Buffer | Bytes | Observação |
|---|---|---|
| Faixa 320×40 a 16 bpp | 25.600 | renderização por faixas (*band rendering*) |
| Faixa 240×64 a 16 bpp | 30.720 | abordagem do projeto [F12] |
| Tela inteira a 4 bpp com paleta de 16 cores | 38.400 | TFT_eSPI [F78] e LovyanGFX [F23] suportam sprite com paleta |
| Tela inteira a 8 bpp | 76.800 | no limite segundo [F18]; arriscado com Wi-Fi |
| Tela inteira a 1 bpp | 9.600 | sem antialiasing |

Não verifiquei se o antialiasing das fontes suaves funciona dentro de sprites com paleta de 4 bpp
**(não verificado — testar em protótipo)**.

### 2.2 Comparação

| Critério | TFT_eSPI | LovyanGFX | LVGL (sobre uma das duas) |
|---|---|---|---|
| Licença | Partes FreeBSD, MIT e BSD (Adafruit) [F20] | FreeBSD no núcleo. Inclui código MIT/BSD e a fonte IPA (IPA Font License) [F22] | MIT [F29] |
| Compatível com GPL-3.0? | Sim. MIT e BSD são compatíveis [F32] | Sim no núcleo [F32]. **A IPA Font License é incompatível com a GPL** [F32]: não usar as fontes japonesas IPA (ver Riscos) | Sim [F32] |
| Manutenção | Última release V2.5.43 em 06/03/2024. Commits até 04/2026, 363 issues abertas [F21] | Release 1.3.1 em 29/11/2026, com releases frequentes [F25] | v9.6.0 em 16/09/2026 [F29] |
| Configuração pronta para CYD/CYD2USB | Sim: `User_Setup.h` e ambientes `cyd`/`cyd2usb` no repositório oficial [F3][F4] | Sim: autodetecção ILI9341/ST7789 por ID do painel, toque XPT2046 por SPI de software e backlight PWM [F14]. O repositório CYD tem exemplo [F77] | Exemplos LVGL 8/9 no repositório CYD, com ajustes manuais [F30] |
| Toque no CYD | Built-in inutilizável (assume barramento compartilhado) [F18][F30]. Exige XPT2046_Touchscreen (MIT) [F70] ou Bitbang (GPL-3.0) [F71] | Embutido, com SPI de software [F14] | Depende do driver usado por baixo |
| Fontes suaves (antialiasing) | Formato VLW (Processing), com qualquer caractere Unicode de 16 bits e strings UTF-8 [F18] | VLW, U8g2, GFXfont, BDF e "BFF" (bitmap compacto com cmap/loca/glyf/kern) [F23] | Fontes C, binfont carregado de arquivo e Tiny TTF (stb_truetype) [F27][F28] |
| Fontes no SD | Sim: `loadFont(nome, fs::FS&)`. Bitmaps lidos do arquivo sob demanda [F18][F19] | Sim: `loadFont(fs, path)` [F24]. Bitmaps lidos sob demanda [F23] | binfont: por padrão carrega tudo na RAM. Com `dynamic_glyph_load`, só descritores, cmap e kerning ficam na RAM [F27]. Tiny TTF pode ler do arquivo, com cache de 256 glifos por padrão [F28] |
| RAM das métricas de fonte | VLW: 12 bytes/glifo (unicode 2, altura 1, largura 1, avanço 1, dY 2, dX 1, ponteiro 4) [F19] **(cálculo)** | VLW: cerca de 9 bytes/glifo (ponteiro 4, unicode 2, largura 1, avanço 1, dX 1) [F23] **(cálculo)** | Depende do formato [F27] |
| RAM mínima da própria biblioteca | Baixa (sem heap obrigatório além de sprites) **(não verificado)** | Baixa **(não verificado)** | Heap > 2 KB, com > 48 KB recomendados se houver muitos widgets. Stack > 8 KB recomendado. Buffer de desenho > 10 linhas horizontais recomendado [F26] |
| Busca de glifo | Busca linear no vetor de códigos [F19] | — | — |
| TrueType em tempo real | Via OpenFontRender (FreeType, licença FTL) [F18][F31]. FTL é compatível com GPLv3 [F32] | Não (BFF é bitmap pré-gerado) [F23] | Tiny TTF [F28] |

**Leitura dos dados (interpretação):** para um leitor de livros, a interface tem poucas telas. O que
mais pesa é a qualidade do texto corrido. LVGL acrescenta heap, buffers de desenho e complexidade de
configuração [F26][F30], sem ganho claro para paginar texto. LovyanGFX e TFT_eSPI resolvem bem fontes
suaves vindas do SD. A LovyanGFX ainda traz, pronto, o que o CYD2USB exige: detecção do painel, toque
por SPI de software e backlight PWM [F14].

---

## 3. Renderização de texto: o que outros leitores ESP32 fazem

### 3.1 Projetos analisados

| Projeto | Hardware / RAM | Pilha técnica | Licença | Reaproveitável? |
|---|---|---|---|---|
| **CrossPoint Reader** [F33] | ESP32-C3 (Xteink X4/X3) com "~380KB of usable RAM", além de variantes S3 | EPUB 2/3 com hifenização, kerning, sumário, OPDS (até 8 servidores), cache agressivo no SD em `.crosspoint/` com cache de layout por capítulo [F33][F34]. Libs: expat, miniz, uzlib, ZipFile e InflateReader próprios, SdFat [F36] | Código próprio MIT. **O binário combinado é GPLv3** porque inclui wolfSSL [F36] | **Alta**, principalmente como referência de arquitetura e de código MIT: ZIP em streaming, InflateReader, hifenização Liang com tries serializados (inclui **pt**) [F38], formato de cache por seção. O código está acoplado ao `freeink-sdk` e a e-paper; precisa de adaptação |
| **atomic14/diy-esp32-epub-reader** [F40] | M5Paper e LilyGo EPD47, **exige PSRAM** ("parsing the ePub files needs a fair amount of memory") | miniz modificado para PSRAM, TinyXML2 (DOM), quebra de linha por programação dinâmica [F40] | MIT [F40] | **Baixa** para código, por depender de PSRAM e de DOM. **Média** para ideias (algoritmo de justificação, organização em blocos) |
| **turgu1/EPub-InkPlate** [F41] | Inkplate (tem PSRAM) | FreeType 2.14.3 com kerning, hifenização Knuth-Liang em 16 idiomas incluindo português (tries do typst/hypher, ">415K of data" no total) [F41] | MIT no código. Dependências com licenças próprias (ver `licenses.txt`) [F41] | Média, como referência. FreeType e o volume de dados não cabem na meta sem PSRAM **(interpretação)** |
| **AKHYui/Ereader-Cheap-Yellow-Display** [F12] | O próprio CYD, sem PSRAM, ST7789 | Renderizador por faixas 240×64 com DMA, TXT/EPUB só texto, fontes bitmap próprias [F12] | **PolyForm Noncommercial 1.0.0** [F12]: **incompatível com GPL; não copiar código** | Só como evidência de viabilidade e de números (bloco contíguo ~80 KB) |

### 3.2 ZIP/inflate sem PSRAM

- O formato Deflate permite referências até 32 KB atrás, então o descompressor em streaming precisa de
  uma janela de **32 KB** [F42].
- Comentário do CrossPoint: o InflateReader (uzlib) tem estado de ~1 KB, contra ~11 KB do `tinfl`
  (miniz). O modo streaming aloca um **anel de 32 KB**. Esse anel pode ser dividido em **4 segmentos de
  8 KB**, porque "on a fragmented heap the largest free block sits just under 32KB long before total
  free memory runs out" [F35]. As rotas de alto desempenho (entradas do ZIP) usam miniz por ser "several
  times faster" [F35].
- O CrossPoint evita carregar o diretório central inteiro do ZIP em livros grandes [F34].
- Licenças: miniz MIT (v3.1.2) [F44]; uzlib licença zlib [F43]; expat MIT (R_2_11_0) [F45]. Todas são
  compatíveis com GPL [F32].

### 3.3 Parser XHTML em streaming

- O CrossPoint usa **expat** (SAX, MIT) [F36][F39].
- O atomic14 usa **TinyXML2** (DOM). Isso exige o capítulo inteiro na memória, o que é inviável sem
  PSRAM para capítulos grandes [F40] **(interpretação)**.
- O yxml é um parser minúsculo sem alocação, com licença MIT no espelho consultado [F46]. **Não verifiquei
  a fonte original.**
- Feeds OPDS reais trazem atributos longos: o feed do Gutenberg embute ícones como `data:image/png;base64,...`
  em `href` (vários KB por atributo) [F55, verificado por requisição em 05/12/2026]. O parser precisa
  descartar ou truncar valores longos sem bufferizar tudo **(interpretação)**.

### 3.4 Paginação e cache

- CrossPoint: na primeira abertura, faz parsing e layout do capítulo e grava `sections/*.bin` no SD. Nas
  seguintes, lê do cache. A chave de invalidação inclui parâmetros como a fonte [F34]. O motivo
  declarado é "RAM is limited on ESP32-C3, so expensive parsed/layout data is persisted to SD" [F34].
- O atomic14 calcula a altura dos blocos e quebra linhas por programação dinâmica [F40].

### 3.5 Fontes

- A TFT_eSPI gera VLW com um sketch Processing a partir de qualquer TTF, com qualquer conjunto de
  caracteres Unicode de 16 bits [F18].
- O LVGL gera binfont com `lv_font_conv --format bin` (MIT) [F27][F73].
- O CrossPoint usa formato próprio `.cpfont` em dispositivos sem RAM externa e aceita TTF/OTF só com
  RAM externa [F33].
- Fontes com OFL-1.1, como Literata e Noto [F74], são livres. A FSF considera a OFL "a free copyleft
  license for fonts" [F32]. A compatibilidade de uma fonte OFL **embutida no binário GPL** não está
  tratada na página da FSF [F32] **(não verificado)**.

---

## 4. Hifenização em português

| Opção | Tamanho | Licença | Fonte |
|---|---|---|---|
| Padrões `hyph-pt.tex` (hyph-utf8, v1.4 de 13/07/2024) | 5.487 bytes de texto | **BSD 3-clause** | [F37][F47] |
| Trie compilado do typst/hypher (`tries/pt.bin`) | **1.065 bytes** | Código Apache-2.0; padrões BSD-3 | [F47] |
| Trie serializado do CrossPoint (`hyph-pt.trie.h`) | **1.061 bytes** de dados; o de inglês tem 26.943 | MIT (código) + BSD-3 (padrões) | [F38][F37] **(contagem própria do array)** |
| Dicionário LibreOffice `hyph_pt_BR.dic` (via Pyphen) | 11.260 bytes, 1.247 linhas | LGPLv3/MPL (dicionário); Pyphen tri-licenciado GPL 2.0+/LGPL 2.1+/MPL 1.1 | [F48] |

- O algoritmo Liang já roda em ESP32: CrossPoint (C3, sem PSRAM) tem `LiangHyphenation.cpp` e testes
  com `portuguese_hyphenation_tests.txt` [F38]. O EPub-InkPlate também usa hifenização em português [F41].
- `hyphenmins` dos padrões pt: mínimo de 2 letras à esquerda e 3 à direita [F37].
- A Apache-2.0 é compatível com GPLv3 [F32]; BSD-3 é compatível com GPL [F32].
- **Viabilidade (interpretação):** com ~1 KB de padrões, hifenizar no aparelho é barato. Isso é
  necessário de qualquer forma, porque EPUBs baixados por OPDS não passam pelo conversor de PC. No PC,
  o conversor pode inserir hífens suaves (U+00AD) usando Pyphen + `hyph_pt_BR`. Assim o aparelho só
  quebra onde houver U+00AD **(sugestão)**.

---

## 5. HTTPS/TLS e catálogos OPDS

### 5.1 Custo de TLS no ESP32

- Tabela da Espressif (exemplo `https_request`, com validação do servidor): **42.196 B** de heap no
  padrão. Com buffers TX/RX dinâmicos (`CONFIG_MBEDTLS_DYNAMIC_BUFFER` + liberação de config e CA),
  **22.013 B**. Valores aproximados e dependentes de versão [F49].
- O Arduino-ESP32 é compilado com `CONFIG_MBEDTLS_DYNAMIC_BUFFER=y`, `DYNAMIC_FREE_PEER_CERT=y` e
  `DYNAMIC_FREE_CONFIG_DATA=y`, mas sem `ASYMMETRIC_CONTENT_LEN` [F50] (configuração do branch atual do
  lib-builder; confirmar a da versão escolhida).
- Bundle de CAs Mozilla no Arduino: `useBuiltinCACertBundle()` acrescenta ~70 KB de **flash** e só é
  linkado se usado [F52].
- Arduino-ESP32 4.0: `NetworkClientSecure` passa a rodar sobre Mbed TLS 4.0 (PSA Crypto). DHE de
  campo finito e `TLS_RSA_*` foram removidos. O `HTTPClient` deixou de pular a verificação de
  certificado quando não há CA configurada [F53].
- Experiência do CrossPoint (C3, wolfSSL): restam "~50KB free heap" durante uma sessão de leitura. Sem
  ECC de precisão simples, o handshake TLS 1.3 dá falta de memória. Pedir *max_fragment_length* de
  2 KB mantém o buffer de recepção perto de 2 KB, em vez de ~17 KB; servidores que ignoram o pedido
  forçam um buffer de ~16,7 KB [F39].
- Wi-Fi: cada buffer RX/TX tem 1,6 KB fixo. Na tabela de configurações da Espressif (teste iperf,
  app ESP-IDF), a memória disponível vai de 37,1 KB (perfil Iperf) a 185,2 KB (Minimum). No perfil
  Default sobram 144,5 KB [F51]. O Arduino usa `WIFI_STATIC_RX_BUFFER_NUM=8` [F50]. Não há número
  oficial do consumo do Wi-Fi no Arduino **(medir)**.

**Viabilidade (interpretação):** TLS com ~22 a 42 KB, somado à pilha Wi-Fi, não deve conviver
com janela de inflate de 32 KB + buffer de tela + cache de layout ao mesmo tempo, em ~80 KB de bloco
contíguo [F12][F18]. É viável com **modo exclusivo de rede**: ao entrar no navegador OPDS, liberar
inflate e buffers do leitor; baixar em streaming direto para o SD; e só abrir o livro depois de
desligar o Wi-Fi. A confirmação depende de medir no hardware.

### 5.2 Catálogos OPDS públicos

| Catálogo | URL | Situação em 05/12/2026 | Fonte |
|---|---|---|---|
| Project Gutenberg (raiz) | `https://www.gutenberg.org/ebooks.opds/` | 200, `application/atom+xml`. **OPDS 1.x Atom** (namespace `http://opds-spec.org/2010/catalog`). `http://` redireciona com 301 para `https://` | [F55] (requisição direta) |
| Gutenberg, livros em português | `https://www.gutenberg.org/ebooks/search.opds/?query=l.pt` | 200; 25 itens por página, paginação por `start_index`; busca por OpenSearch | [F55] |
| Quantidade em português | — | "Portuguese (647)" na página de idiomas | [F55] |
| Formatos de download (Gutenberg) | ex.: `/ebooks/55752.epub.noimages`, `.epub3.images`, `.epub.images` | `link rel="http://opds-spec.org/acquisition"` com `length`. Redireciona (302) para `/cache/epub/<id>/pg<id>.epub`; `http://` também redireciona para HTTPS | [F55] |
| Standard Ebooks OPDS | `https://standardebooks.org/feeds/opds` | **401**. Só "New Releases RSS/Atom" é aberto a todos; os demais feeds são benefício do Patrons Circle (login por e-mail, senha vazia) | [F57] |
| Standard Ebooks novidades | `https://standardebooks.org/feeds/atom/new-releases` | 200 (Atom, não OPDS completo) | [F57] |
| Unglue.it | `https://unglue.it/api/opds/` | 200, `profile=opds-catalog; kind=navigation`. Acervo em português não verificado | [F58] |
| Feedbooks (domínio público) | `https://catalog.feedbooks.com/catalog/public_domain.atom` | **403** | requisição direta |
| ManyBooks | `https://manybooks.net/opds` | **403** | requisição direta |
| Internet Archive bookserver | `https://bookserver.archive.org/catalog/` | sem resposta (timeout) | requisição direta **(não verificado se foi desativado)** |
| Wikisource (WS Export) | gera OPDS por idioma/categoria (`app:opds --lang --category`) | o site responde com desafio anti-bot (Anubis), inviável para o ESP32 **(interpretação)** | [F60] |
| **calibre Content server (local)** | `http://<pc>:8080/opds` | OPDS 1 e 2 com busca. Exemplos em `http://`; HTTPS é opcional e recomendado | [F59] |

- **Plain HTTP:** nenhum dos catálogos públicos testados serve OPDS por HTTP sem redirecionar para HTTPS
  (requisição direta). A única rota HTTP confiável é um **servidor local** (calibre) na rede do
  usuário [F59].
- **Política do Gutenberg:** o site é "intended for human users only". Uso automatizado pode levar a
  bloqueio de IP; para coleta em massa, recomenda espelhos ou `/robot/harvest` [F56]. Navegação
  interativa por OPDS, iniciada pelo usuário, parece compatível **(interpretação)**. Recomenda-se não
  fazer pré-busca nem varredura automática.

---

## 6. Arduino-ESP32, PlatformIO e testes nativos

### 6.1 Versões em 05/12/2026

| Item | Versão | Base | Fonte |
|---|---|---|---|
| Arduino-ESP32 | **4.0.0** (19/11/2026) e **3.3.13** (17/11/2026) | 4.0 → ESP-IDF 6.1.1; 3.3.13 → ESP-IDF 5.5.x | [F61][F63] |
| PlatformIO `espressif32` (oficial) | **v9.0.0** (30/11/2026) | Arduino 4.0.0 / IDF 6.1.1 | [F62] |
| PlatformIO `espressif32` (oficial) | v8.0.0 (19/10/2026) | Arduino 3.3.12 | [F62] |
| pioarduino `platform-espressif32` | 61.04.00 (Arduino 4.0.0) e 55.03.313 (Arduino 3.3.13) | — | [F63] |

- O Arduino 4.0 tem mudanças incompatíveis: Mbed TLS 4.0, duty do LEDC, retorno de
  `analogReadMilliVolts`, remoção de headers IDF 5.x como `driver/adc.h` [F53].
- A TFT_eSPI tem issues abertas de compatibilidade com o core 3.x em exemplos ou alvos específicos,
  por exemplo #3667 ("doesn't compile in ESP32 core 3.x.y") [F21]. A compatibilidade de TFT_eSPI e
  LovyanGFX com o **core 4.0** não foi verificada **(não verificado)**.

### 6.2 Board ID para o CYD

| Opção | Onde existe | Observação |
|---|---|---|
| `esp32dev` | Plataforma oficial [F65]. Usado em todos os exemplos do repositório CYD [F4] | 4 MB, `flash_mode: dio`, `maximum_ram_size: 327680` [F65]. Pinos e driver definidos por `build_flags` [F4] |
| `jczn_2432s028r` ("ESP32-2432S028R CYD") | Variante no core Arduino, com macros `CYD_*` (TFT em HSPI, toque e SD em VSPI) [F10]. Board JSON no pioarduino [F64] | `flash_mode: qio` [F64]. **Não encontrei esse JSON na plataforma oficial do PlatformIO** (busca no branch `develop`) |
| `esp32-2432S028Rv3` | Repositório comunitário rzeldent (GPL-3.0) [F11] | Pensado para LVGL/esp32-smartdisplay, com muitas flags próprias [F11] |

- Os exemplos do repositório CYD usam `board_build.partitions=min_spiffs.csv` [F4].

### 6.3 Testes nativos (`pio test -e native`)

- O PlatformIO roda os mesmos testes no host ("native") ou em placas [F67]. Frameworks: Doctest,
  GoogleTest, Unity e Custom [F67]. O padrão de `test_framework` é `unity` [F68].
- `test_build_src` tem padrão `no`. Com `yes`, compila também o `src_dir` junto com os testes [F69].
- Plataforma `native` no Windows: o PlatformIO **não instala toolchain**. É preciso instalar o MSYS2 e
  colocar `C:\msys64\mingw64\bin`, `C:\msys64\ucrt64\bin` e `C:\msys64\usr\bin` no PATH, conferindo com
  `gcc --version`. A documentação recomenda fixar a versão (`platform = native@x.y.z`) [F66].
- Exemplo real: o CrossPoint mantém `test/` com testes de hifenização por idioma e um script que
  registra testes de unidade [F38][F39].

---

## Recomendações para a arquitetura

> **Esta seção é recomendação técnica, não decisão.** As decisões ficam nos ADRs da Fase 1.

1. **Plataforma:** PlatformIO + Arduino, **fixando a versão** em `platform = espressif32 @ 8.0.0`
   (Arduino 3.3.12) [F62], ou pioarduino 55.03.313 (Arduino 3.3.13) [F63]. Reavaliar o Arduino 4.0
   depois que as bibliotecas gráficas confirmarem suporte, pois o 4.0 saiu em 19/11/2026 com mudanças
   incompatíveis [F53][F61].
2. **Board:** `board = esp32dev` com pinos em `build_flags` ou num header de placa próprio, seguindo o
   padrão do repositório CYD [F4][F65]. Isolar o perfil do painel (ST7789/BGR/sem inversão ×
   ILI9341) num único ponto.
3. **Biblioteca gráfica: LovyanGFX** como primeira opção. Motivos: detecção ILI9341/ST7789 pelo ID do
   painel, toque XPT2046 por SPI de software (o VSPI fica exclusivo para o microSD), backlight PWM,
   fontes VLW lidas do SD sob demanda, sprites com paleta e manutenção ativa [F14][F23][F25].
   Plano B: TFT_eSPI com o perfil `cyd2usb` do repositório oficial [F3] + XPT2046_Bitbang (GPL-3.0)
   [F71]. **Não usar LVGL** na tela de leitura (custo de RAM e configuração sem ganho para texto
   corrido [F26][F30]).
4. **Barramentos:** display no HSPI (IO_MUX, 40 a 80 MHz) [F15]; microSD sozinho no VSPI (IO_MUX)
   [F15]; toque por SPI de software [F8][F14]. Validar a frequência do SD empiricamente: o exemplo usa
   80 MHz [F5], valor não validado no CYD2USB.
5. **Buffer de tela:** não usar framebuffer de 16 bpp da tela inteira (153.600 B não cabem) [F18]. Usar
   **renderização por faixas** a 16 bpp (por exemplo, 320×40 = 25,6 KB) com DMA, ou um sprite de
   página a 4 bpp (38,4 KB) se o protótipo confirmar o antialiasing com paleta.
6. **Pipeline de EPUB (Fase 2):** leitura do ZIP em streaming sem carregar o diretório central inteiro
   [F34] → inflate com janela de 32 KB segmentada (4×8 KB) [F35][F42] → SAX (expat, MIT) [F45] →
   layout com métricas da fonte + Liang pt → **cache de paginação no SD** por (livro, capítulo, fonte,
   tamanho, margens) [F34]. Reaproveitar ideias e, quando útil, código **MIT** do CrossPoint,
   preservando os avisos [F36]. **Não copiar** código do AKHYui (licença não comercial) [F12].
7. **Fontes:** VLW (ou formato próprio) com Latin-1 + Latin Extended-A + pontuação tipográfica (U+2013,
   U+2014, U+2018, U+2019, U+201C, U+201D, U+2026, U+00AD), gerado no PC a partir de fontes OFL como
   Literata [F74]. Fontes de leitura ficam no SD, como arquivo separado do binário. Uma fonte pequena
   de interface/fallback vai em flash.
8. **Hifenização:** Liang no aparelho com o trie pt (~1 KB, BSD-3) [F37][F38][F47]. No conversor de PC,
   opcionalmente, U+00AD via Pyphen [F48].
9. **Conversor de PC:** gerar **EPUB otimizado** (UTF-8, CSS simplificado, imagens reduzidas, U+00AD), e
   não um formato próprio, porque o aparelho já precisa abrir EPUB do OPDS. O cache de paginação
   continua sendo gerado no aparelho.
10. **Rede/OPDS (Fase 3):** "modo rede" exclusivo, que libera os buffers do leitor antes de abrir TLS.
    Download em streaming para o SD. Gutenberg (HTTPS) como catálogo padrão, com o filtro `l.pt` [F55].
    Suporte a calibre/OPDS local por HTTP como alternativa sem TLS [F59]. Standard Ebooks fica fora,
    por exigir patrocínio [F57].
11. **Medições obrigatórias na Fase 1:** `ESP.getFreeHeap()` e `heap_caps_get_largest_free_block()`
    depois de iniciar display + SD + fonte, e depois de conectar o Wi-Fi + 1 handshake TLS com o
    Gutenberg. Esses números alimentam o orçamento de RAM do `docs/arquitetura.md`.
12. **Testes:** `[env:native]` com Unity [F68] para UTF-8, quebra de linha, hifenização, paginação e
    parsers. Exige MSYS2/GCC no Windows [F66]. Isolar a lógica pura do hardware para permitir isso.

---

## Riscos

| Risco | Impacto | Evidência | Mitigação sugerida |
|---|---|---|---|
| Painel do lote diferente do esperado (ILI9341 em placa "2USB", gama, BGR) | Médio | Lotes variam [F11][F12]; nota de gama [F1] | Autodetecção por ID [F14]; perfil de painel isolado; tela de teste de cores no checklist |
| Fragmentação do heap (bloco contíguo ~80 KB ou menos) | Alto | [F12][F18][F35] | Buffers segmentados, alocação fixa no boot, faixas pequenas, medir o maior bloco livre |
| TLS + Wi-Fi + leitor simultâneos | Alto | 22 a 42 KB de TLS [F49], buffers Wi-Fi [F51], ~50 KB livres no C3 em leitura [F39] | Modo rede exclusivo; streaming para SD; HTTP local como alternativa [F59] |
| Contenção do VSPI (toque × SD) | Médio | [F4][F5][F8] | Toque por SPI de software [F14][F71] |
| Arduino 4.0 recém-lançado; compatibilidade de bibliotecas | Médio | [F53][F61][F21] | Fixar plataforma 8.0.0 / Arduino 3.3.x |
| TFT_eSPI com manutenção mais lenta | Baixo/Médio | Última release em 03/2024 [F21] | Preferir LovyanGFX |
| Licenças: fonte IPA na LovyanGFX (incompatível com GPL) | Baixo | [F22][F32] | Não referenciar fontes IPA. Conferir que não entram no binário (o *linker* costuma descartar símbolos não usados, **não verificado**) |
| Licenças: copiar código do AKHYui (PolyForm NC) | Alto se ocorrer | [F12] | Não copiar; usar só como referência de fatos |
| Licenças: CrossPoint com wolfSSL (GPL) e padrões LPPL (ru/sv/uk) | Baixo | [F36] | Copiar só arquivos MIT, com aviso; usar só o trie **pt** (BSD-3) [F37] |
| Antialiasing em sprite com paleta não funcionar como esperado | Médio | não verificado | Protótipo cedo; plano B de faixas a 16 bpp |
| Acervo em pt nos catálogos públicos limitado (647 títulos no Gutenberg) | Médio | [F55] | Conversor de PC; calibre local [F59] |
| Gutenberg bloquear acesso automatizado | Baixo/Médio | [F56] | Sem pré-busca nem varredura; User-Agent identificável e genérico; respeitar ritmo humano |
| Feeds OPDS com atributos enormes (data URI base64) | Médio | [F55] | Parser SAX que descarta valores longos |
| Cabo USB-C↔USB-C não funciona no CYD2USB | Baixo | [F1] | Documentar no README/teste de hardware |

---

## Fontes

Consultadas em 05/12/2026. "Requisição direta" indica um teste HTTP feito nessa data.

- [F1] witnessmenow, `cyd.md` (CYD2USB): https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/cyd.md
- [F2] witnessmenow, `PINS.md`: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md
- [F3] witnessmenow, `DisplayConfig/CYD2USB/User_Setup.h`: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/DisplayConfig/CYD2USB/User_Setup.h
- [F4] witnessmenow, exemplo 2-TouchTest (`platformio.ini` e `.ino`): https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/tree/main/Examples/Basics/2-TouchTest
- [F5] witnessmenow, exemplo 3-SDCardTest: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/Examples/Basics/3-SDCardTest/3-SDCardTest.ino
- [F6] witnessmenow, exemplo 4-BacklightControlTest: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/Examples/Basics/4-BacklightControlTest/4-BacklightControlTest.ino
- [F7] witnessmenow, exemplo 5-LDRTest: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/Examples/Basics/5-LDRTest/5-LDRTest.ino
- [F8] witnessmenow, `TROUBLESHOOTING.md`: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/TROUBLESHOOTING.md
- [F9] witnessmenow, `Mods/README.md`: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/Mods/README.md
- [F10] Espressif, variante `jczn_2432s028r/pins_arduino.h`: https://github.com/espressif/arduino-esp32/blob/master/variants/jczn_2432s028r/pins_arduino.h
- [F11] rzeldent, platformio-espressif32-sunton (README e `esp32-2432S028Rv3.json`): https://github.com/rzeldent/platformio-espressif32-sunton
- [F12] AKHYui, Ereader-Cheap-Yellow-Display (README e LICENSE): https://github.com/AKHYui/Ereader-Cheap-Yellow-Display
- [F13] Bodmer, TFT_eSPI `ST7789_Init.h` e `TFT_eSPI.cpp`: https://github.com/Bodmer/TFT_eSPI/blob/master/TFT_Drivers/ST7789_Init.h e https://github.com/Bodmer/TFT_eSPI/blob/master/TFT_eSPI.cpp
- [F14] lovyan03, LovyanGFX `LGFX_AutoDetect_ESP32_all.hpp`: https://github.com/lovyan03/LovyanGFX/blob/master/src/lgfx/v1_autodetect/LGFX_AutoDetect_ESP32_all.hpp
- [F15] Espressif, ESP-IDF v6.1.1, SPI Master Driver (ESP32): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/spi_master.html
- [F16] Espressif, ESP-IDF v6.1.1, GPIO (ESP32): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/gpio.html
- [F17] Espressif, ESP-IDF v6.1.1, Memory Types: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/memory-types.html
- [F18] Bodmer, TFT_eSPI README: https://github.com/Bodmer/TFT_eSPI/blob/master/README.md
- [F19] Bodmer, TFT_eSPI `Extensions/Smooth_font.cpp` e `.h`: https://github.com/Bodmer/TFT_eSPI/blob/master/Extensions/Smooth_font.cpp
- [F20] Bodmer, TFT_eSPI `license.txt`: https://github.com/Bodmer/TFT_eSPI/blob/master/license.txt
- [F21] Bodmer, TFT_eSPI releases, commits e issue #3667: https://github.com/Bodmer/TFT_eSPI/releases e https://github.com/Bodmer/TFT_eSPI/issues/3667
- [F22] lovyan03, LovyanGFX README (licenças): https://github.com/lovyan03/LovyanGFX/blob/master/README.md
- [F23] lovyan03, LovyanGFX `lgfx_fonts.hpp/.cpp` e `LGFX_Sprite.hpp`: https://github.com/lovyan03/LovyanGFX/blob/master/src/lgfx/v1/lgfx_fonts.cpp
- [F24] lovyan03, LovyanGFX `LGFXBase.hpp` (`loadFont`): https://github.com/lovyan03/LovyanGFX/blob/master/src/lgfx/v1/LGFXBase.hpp
- [F25] lovyan03, LovyanGFX releases: https://github.com/lovyan03/LovyanGFX/releases
- [F26] LVGL v9.6, Requirements: https://github.com/lvgl/lvgl/blob/release/v9.6/docs/src/introduction/requirements.mdx
- [F27] LVGL v9.6, BinFont Loader: https://github.com/lvgl/lvgl/blob/release/v9.6/docs/src/main-modules/fonts/binfont_loader.mdx
- [F28] LVGL v9.6, Tiny TTF: https://github.com/lvgl/lvgl/blob/release/v9.6/docs/src/libs/font_support/tiny_ttf.mdx
- [F29] LVGL releases e licença: https://github.com/lvgl/lvgl/releases
- [F30] witnessmenow, `Examples/LVGL9/README.md`: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/Examples/LVGL9/README.md
- [F31] takkaO, OpenFontRender (licença FTL): https://github.com/takkaO/OpenFontRender
- [F32] FSF, Various Licenses and Comments about Them: https://www.gnu.org/licenses/license-list.html
- [F33] CrossPoint Reader, README: https://github.com/crosspoint-reader/crosspoint-reader
- [F34] CrossPoint Reader, `docs/contributing/architecture.md`: https://github.com/crosspoint-reader/crosspoint-reader/blob/develop/docs/contributing/architecture.md
- [F35] CrossPoint Reader, `lib/InflateReader/InflateReader.h`: https://github.com/crosspoint-reader/crosspoint-reader/blob/develop/lib/InflateReader/InflateReader.h
- [F36] CrossPoint Reader, `licenses/README.md` e `LICENSE`: https://github.com/crosspoint-reader/crosspoint-reader/blob/develop/licenses/README.md
- [F37] CrossPoint Reader, `licenses/hyphenation.txt` (aviso de hyph-pt): https://github.com/crosspoint-reader/crosspoint-reader/blob/develop/licenses/hyphenation.txt
- [F38] CrossPoint Reader, `lib/Epub/Epub/hyphenation/` (inclui `generated/hyph-pt.trie.h`) e `test/hyphenation_eval/`: https://github.com/crosspoint-reader/crosspoint-reader/tree/develop/lib/Epub/Epub/hyphenation
- [F39] CrossPoint Reader, `platformio.ini`: https://github.com/crosspoint-reader/crosspoint-reader/blob/develop/platformio.ini
- [F40] atomic14, diy-esp32-epub-reader (README, LICENSE MIT): https://github.com/atomic14/diy-esp32-epub-reader
- [F41] turgu1, EPub-InkPlate (README, `licenses.txt`): https://github.com/turgu1/EPub-InkPlate
- [F42] IETF, RFC 1951 (DEFLATE), distâncias de até 32 KB: https://www.rfc-editor.org/rfc/rfc1951
- [F43] pfalcon, uzlib (README, licença zlib): https://github.com/pfalcon/uzlib
- [F44] richgel999, miniz (MIT, v3.1.2): https://github.com/richgel999/miniz
- [F45] libexpat (MIT, R_2_11_0): https://github.com/libexpat/libexpat
- [F46] yxml, espelho JulStrat/yxml (MIT): https://github.com/JulStrat/yxml (original em https://dev.yorhel.nl/yxml, não consultado)
- [F47] typst, hypher (Apache-2.0; `patterns/hyph-pt.tex`, `tries/pt.bin`): https://github.com/typst/hypher
- [F48] Kozea, Pyphen (`pyphen/dictionaries/hyph_pt_BR.dic` e `README_hyph_pt_BR.txt`): https://github.com/Kozea/Pyphen
- [F49] Espressif, ESP-IDF v6.1.1, Mbed TLS ("Reducing Heap Usage"): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/protocols/mbedtls.html
- [F50] Espressif, esp32-arduino-lib-builder `configs/defconfig.common`: https://github.com/espressif/esp32-arduino-lib-builder/blob/master/configs/defconfig.common
- [F51] Espressif, ESP-IDF v6.1.1, Wi-Fi Performance and Power Save (Wi-Fi Buffer Usage): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/wifi-driver/wifi-performance-and-power-save.html
- [F52] Espressif, Arduino `NetworkClientSecure/README.md`: https://github.com/espressif/arduino-esp32/blob/master/libraries/NetworkClientSecure/README.md
- [F53] Espressif, Arduino-ESP32 Migration 3.x → 4.0: https://docs.espressif.com/projects/arduino-esp32/en/latest/migration_guides/3.x_to_4.0.html
- [F54] Espressif, Arduino-ESP32 Migration 2.x → 3.0: https://docs.espressif.com/projects/arduino-esp32/en/latest/migration_guides/2.x_to_3.0.html
- [F55] Project Gutenberg, OPDS: https://www.gutenberg.org/ebooks.opds/, https://www.gutenberg.org/ebooks/search.opds/?query=l.pt, https://www.gutenberg.org/ebooks/55752.opds, https://www.gutenberg.org/ebooks/ (requisições diretas)
- [F56] Project Gutenberg, Robot Access Policy: https://www.gutenberg.org/policy/robot_access.html
- [F57] Standard Ebooks, Feeds: https://standardebooks.org/feeds (OPDS em https://standardebooks.org/feeds/opds retornou 401)
- [F58] Unglue.it, OPDS: https://unglue.it/api/opds/ (requisição direta)
- [F59] calibre User Manual, The calibre Content server: https://manual.calibre-ebook.com/server.html
- [F60] Wikimedia, ws-export (README, comando `app:opds`): https://github.com/wikimedia/ws-export
- [F61] Espressif, arduino-esp32 releases: https://github.com/espressif/arduino-esp32/releases
- [F62] PlatformIO, platform-espressif32 releases (v9.0.0, v8.0.0): https://github.com/platformio/platform-espressif32/releases
- [F63] pioarduino, platform-espressif32 releases: https://github.com/pioarduino/platform-espressif32/releases
- [F64] pioarduino, `boards/jczn_2432s028r.json`: https://github.com/pioarduino/platform-espressif32/blob/main/boards/jczn_2432s028r.json
- [F65] PlatformIO, `boards/esp32dev.json`: https://github.com/platformio/platform-espressif32/blob/develop/boards/esp32dev.json
- [F66] PlatformIO, Native platform: https://docs.platformio.org/en/latest/platforms/native.html
- [F67] PlatformIO, Unit Testing: https://docs.platformio.org/en/latest/advanced/unit-testing/index.html
- [F68] PlatformIO, `test_framework`: https://docs.platformio.org/en/latest/projectconf/sections/env/options/test/test_framework.html
- [F69] PlatformIO, `test_build_src`: https://docs.platformio.org/en/latest/projectconf/sections/env/options/test/test_build_src.html
- [F70] PaulStoffregen, XPT2046_Touchscreen (licença estilo MIT no cabeçalho): https://github.com/PaulStoffregen/XPT2046_Touchscreen
- [F71] TheNitek, XPT2046_Bitbang_Arduino_Library (GPL-3.0): https://github.com/TheNitek/XPT2046_Bitbang_Arduino_Library
- [F72] greiman, SdFat (MIT): https://github.com/greiman/SdFat
- [F73] LVGL, lv_font_conv (MIT): https://github.com/lvgl/lv_font_conv
- [F74] Google Fonts, Literata (OFL-1.1): https://github.com/googlefonts/literata ; Noto (OFL-1.1): https://github.com/notofonts/latin-greek-cyrillic
- [F75] LovyanGFX issues #634, #637, #693: https://github.com/lovyan03/LovyanGFX/issues/634 , https://github.com/lovyan03/LovyanGFX/issues/637 , https://github.com/lovyan03/LovyanGFX/issues/693
- [F76] witnessmenow, exemplo 8-Buttons (toque por bitbang): https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/tree/main/Examples/Basics/8-Buttons
- [F77] witnessmenow, exemplo LovyanGFX: https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/tree/main/Examples/AlternativeLibraries/LovyanGFX
- [F78] Bodmer, TFT_eSPI `Extensions/Sprite.h` (1/4/8/16 bpp, paleta): https://github.com/Bodmer/TFT_eSPI/blob/master/Extensions/Sprite.h
