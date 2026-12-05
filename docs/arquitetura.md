# Arquitetura — cyd-ereader

> Versão 0.1, de 05/12/2026. Cobre o produto inteiro e detalha a **Fase 1** (§16).
> - Requisitos: [`requisitos.md`](requisitos.md).
> - Decisões: [`adr/`](adr/).
> - Fatos de hardware e bibliotecas: [`pesquisa/fase1-pesquisa-tecnica.md`](pesquisa/fase1-pesquisa-tecnica.md).
>
> Referências: `[Fn]` são as fontes da pesquisa; `[An]` são as fontes adicionais do §17. Números marcados
> **(cálculo)** são contas próprias. **(parâmetro)** indica um valor de projeto ajustável, não uma
> medição. Nenhum número de heap total foi medido ainda: as sondas do §16.6 existem para isso.

## Índice

1. Visão em camadas
2. Mapa de módulos
3. Regras de dependência
4. Costuras (seams) e testabilidade
5. Orçamento de RAM
6. Renderização em faixas
7. microSD, NVS e memória RTC
8. Partições da flash
9. Fluxo de boot
10. Fluxo de leitura
11. Pipeline de EPUB (Fase 2)
12. Modo rede e OPDS (Fase 3)
13. Energia e bateria
14. Telas da interface
15. Configurações
16. **Especificação da fundação (Fase 1)**
17. Fontes adicionais

---

## 1. Visão em camadas

```
┌──────────────────────────────────────────────────────────────────────────┐
│ src/app      Composição: cria adaptadores, injeta nos módulos, laço       │
├──────────────────────────────────────────────────────────────────────────┤
│ src/ui       Telas, PageRenderer (faixas), textos PT-BR                   │
├───────────────────────────────┬──────────────────────────────────────────┤
│ src/hal  (só na placa)        │ lib/  (C++17 puro: placa + PC)            │
│ CydDisplay  CydTouch          │ text   store   font   flow   layout       │
│ SdFileSystem  NvsStore        │ reader library power diag                 │
│ PowerHal  HeapProbe           │ F2: zip inflate xml epub hyph             │
│ F3: WifiHal HttpFetcher       │ F3: opds                                  │
├───────────────────────────────┴──────────────────────────────────────────┤
│ Terceiros: Arduino-ESP32 3.3.12 · LovyanGFX 1.3.1 · SD/FatFs ·            │
│            F2: uzlib, expat (vendorizados em lib/)                        │
└──────────────────────────────────────────────────────────────────────────┘
```

**Princípio:** o comportamento fica em módulos **profundos e puros** em `lib/`. O `src/` é fino: ele
traduz hardware em chamadas desses módulos e desenha o resultado.

## 2. Mapa de módulos

| Módulo | Responsabilidade (o que esconde) | Tipo | Fase |
|---|---|---|---|
| `lib/core` | `Status` e tipos mínimos compartilhados | puro | 1 |
| `lib/text` | Decodificação UTF-8 tolerante, tabela CP1252, detecção de codificação, colação pt-BR | puro | 1 |
| `lib/store` | Interface `FileSystem`/`File`, `MemFileSystem`, troca segura em FAT, códec `chave=valor`, `BookId`, progresso, configurações e metadados | puro | 1 |
| `lib/font` | Interface `FontMetrics`, parser `VlwMetrics`, `FixedMetrics` | puro | 1 |
| `lib/flow` | Interface `FlowSource` (blocos + code points com deslocamento), `TxtFlow` (codificação, modo de parágrafo, corte forçado) | puro | 1 (F2: `EpubFlow`) |
| `lib/layout` | Quebra de linha gulosa, justificação, hifenização plugável, montagem da página; `PageText` (cache de texto da página e desenho por faixa via `GlyphSink`) | puro | 1 |
| `lib/reader` | `ReaderSession` (abrir em posição, avançar, voltar, histórico, percentual), zonas de toque, `ProgressSaver` | puro | 1 |
| `lib/library` | Listagem de pasta em arena (coleções + livros), ordenação, formato por extensão | puro | 1 (F2: índice persistente) |
| `lib/power` | `PowerPolicy` (estados por inatividade), `BatteryGauge` (mV → %) | puro | 1 |
| `lib/diag` | `TimingStats` (último, máximo, percentis num anel); `Console` (leitor de linhas e comandos seriais da bancada) | puro | 1 |
| `lib/hyph` | Liang + trie pt na flash | puro | 2 |
| `lib/zip`, `lib/inflate`, `lib/xml`, `lib/epub` | ZIP em streaming, inflate segmentado, expat limitado, OPF/NCX/nav, `XhtmlToFlow`, `EpubFlow` | puro | 2 |
| `lib/opds` | Parser de feed OPDS 1.x (SAX), códec de `catalogs.txt` | puro | 3 |
| `src/hal/CydDisplay` | Configuração LovyanGFX, detecção do painel, rotação, backlight PWM, DMA | hardware | 1 |
| `src/hal/CydTouch` | XPT2046 por SPI de software, calibração na NVS, nível do IRQ | hardware | 1 |
| `src/hal/SdFileSystem` | Adaptador `store::FileSystem` sobre `SD` (VSPI) | hardware | 1 |
| `src/hal/NvsStore` | Calibração, guarda de boot, perfil forçado (F3: Wi-Fi) | hardware | 1 |
| `src/hal/PowerHal` | PWM do backlight, ADC do GPIO35, sono profundo e despertar, memória RTC | hardware | 1 |
| `src/hal/HeapProbe` | Leitura de heap livre, mínimo e maior bloco, e registro das sondas | hardware | 1 |
| `src/hal/WifiHal`, `HttpFetcher`, `Downloader` | Wi-Fi, HTTP(S) em streaming, download para `.part` | hardware | 3 |
| `src/ui/*` | Telas, `PageRenderer`, `Strings` (PT-BR centralizado) | hardware | 1 |
| `src/app/App` | Máquina de telas, laço de eventos, composição; serial (`AppConsole.cpp`: bancada `bench`/`heap`) | hardware | 1 |
| `src/app/SerialOta` | Atualização de firmware pela serial (PING/OTA/REBOOT), sem botões | hardware | 1 |

## 3. Regras de dependência

```
lib/core ◄── text ◄── store ◄── font ◄── flow ◄── layout ◄── reader
               ▲         ▲                  ▲                  ▲
               └──── library ──────────────┘ (só text/store)  │
power, diag: dependem só de core                               │
F2: zip ◄ inflate ◄ xml ◄ epub (usa flow, store, text); hyph ◄ layout usa via interface
F3: opds (usa xml, text)                                       │
src/hal ──► lib/* (implementa interfaces) + Arduino/LovyanGFX/ESP-IDF
src/ui  ──► lib/* + src/hal
src/app ──► tudo
```

1. **`lib/` nunca inclui** `Arduino.h`, LovyanGFX, `esp_*`, `freertos/*` nem `SD.h`. O build `native`
   impõe a regra (ADR-0011).
2. **`lib/` nunca depende de `src/`.** As setas apontam só para baixo, sem ciclos. Um módulo de `lib/` só
   inclui os módulos listados à esquerda dele no diagrama.
3. **O tempo entra como argumento** (`uint32_t nowMs`). Nenhum módulo puro lê relógio.
4. **Sem alocação no caminho da virada de página.** Buffers são passados pelo chamador ou alocados no
   boot. `std::vector` e `std::string` só fora desse caminho (biblioteca, configurações), e com limite.
5. **Logs e textos de tela só em `src/`.** O `lib/` devolve `Status`.
6. **A LovyanGFX fica restrita a `src/hal/CydDisplay`, `src/hal/CydTouch` e `src/ui`.**

## 4. Costuras (seams) e testabilidade

| Seam | Interface | Adaptadores | O que permite testar no PC |
|---|---|---|---|
| Arquivos | `store::FileSystem`, `store::File` | `SdFileSystem` · `MemFileSystem` (com injeção de falha) | troca segura, progresso, configurações, listagem, `TxtFlow` |
| Métricas | `font::FontMetrics` | `VlwMetrics` (mesmo VLW na placa e no PC) · `FixedMetrics` | quebra de linha e paginação **com a fonte real** (testes *golden*) |
| Hifenização | `layout::Hyphenator` | `NoHyphenation` (F1) · `LiangHyphenator` (F2) | RF-15 |
| Origem do texto | `flow::FlowSource` | `TxtFlow` (F1) · `EpubFlow` (F2) | o leitor inteiro, independente do formato |
| Saída de glifos | `layout::GlyphSink` | `SpriteSink` (`PageRenderer`, placa) · coletor nos testes | desenho da página por faixa: cache × caminho antigo, passadas pelo fluxo por página (issue #3) |

O que fica fora dos testes nativos e vai para o checklist: desenho na tela, DMA, toque físico, SD real,
sono profundo e ADC.

## 5. Orçamento de RAM

**Princípios:**
- nenhum bloco único maior que ~20 KB (o maior bloco livre medido no CYD é de ~80 KB [F12] e se fragmenta
  com o uso [F35]); **exceção consciente (issue #3):** a cópia da fonte de leitura na RAM (§5.1), alocada
  uma vez no boot, logo depois de montar o cartão, quando o heap ainda não fragmentou;
- buffers de vida longa alocados no boot;
- modo leitura e modo rede nunca coexistem (ADR-0009).

### 5.1 Modo leitura — TXT (Fase 1)

| Item | Bytes | Base |
|---|---|---|
| Faixa de vídeo 1 (estática) | 19.200 | 240×40×2 (cálculo, ADR-0004) |
| Faixa de vídeo 2 (heap, alocada no boot) | 19.200 | idem; liberável |
| **Fonte de leitura inteira na RAM** (heap, bloco único, issue #3) | 50.598 (17 px) / 67.777 (20 px); ~33.000 (13 px) a ~82.000 (22 px) | tamanho dos `.vlw` gerados; 13/22 px estimados por (tamanho/20)² (cálculo) |
| Métricas da fonte de leitura na LovyanGFX | ~2.934 | ~9 B/glifo [F23] × 326 (cálculo) |
| Métricas da fonte de UI na LovyanGFX | ~2.934 | idem |
| `VlwMetrics` do layout | ~1.304 | 4 B × 326 (cálculo) |
| Buffer de leitura do fluxo | 4.096 | parâmetro |
| Página atual (≤ 32 linhas × 16 B) | 512 | cálculo |
| Cache de texto da página (`layout::PageText`, estático) | ~3.300 | 1.024 glifos × 3 B + 32 linhas × 6 B (cálculo) |
| Console serial + OTA (bloco de 2.048 B estático, buffer RX de 4.096 B no heap, linha de 200 B, estatísticas da bancada ~1.300 B estáticos) | ~7.700 | parâmetros (`SerialOta`, `diag::Console`, `AppConsole.cpp`) |
| Histórico de páginas (anel de 256 × 4 B) | 1.024 | parâmetro |
| Arena da listagem de pasta | 8.192 | parâmetro |
| **Subtotal conhecido** | **~59.400** sem a fonte, o cache e a serial; **~137.000** com a fonte de 20 px | cálculo |
| SD/FatFs e arquivo aberto (livro; a fonte na RAM não deixa arquivo aberto), objetos LovyanGFX/toque, pilha do laço | **medir** | sondas H1–H4 |

Meta M-08: heap livre mínimo ≥ 40 KB e maior bloco ≥ 16 KB. Se faltar memória, nesta ordem: usar uma
faixa só (−19.200), reduzir a arena para 4 KB (−4.096).

**Fonte na RAM (issue #3).** Medido na placa antes da mudança, na biblioteca: heap livre 216 KB, maior bloco
110.580 B. Estimativa (cálculo, a confirmar com `heap` na bancada): com a fonte de 20 px, livre ≈ 216 − 68 −
7 (estáticos novos) ≈ **141 KB**; o maior bloco cai para ≈ 110 − 68 ≈ **42 KB** se a fonte sair do maior
bloco (pior caso). Com 22 px: ≈ 127 KB livres, maior bloco ≈ 28 KB — ainda dentro do M-08. Sem bloco
contíguo, o `ReadingFont` volta a ler os glifos do SD (log `fonte: sem bloco...`; a virada fica lenta, mas
funciona). A cópia é liberada em `ReadingFont::unload()` — ao remontar o cartão, antes de dormir e,
**obrigatoriamente, antes de entrar no modo rede** (§5.3, Fase 3) e na preparação de capítulo EPUB se o
pico do §5.2 não couber (Fase 2: medir com a H7).

### 5.2 Modo leitura — preparação de capítulo EPUB (Fase 2)

Durante a conversão de um capítulo, a 2ª faixa é liberada. Os três estilos de fonte ficam carregados.

| Item | Bytes | Base |
|---|---|---|
| Faixa 1 | 19.200 | ADR-0004 |
| Janela de inflate (4 × 8 KB) | 32.768 | [F35][F42] |
| Estado do inflate (uzlib) | ~1.000 | [F35] |
| expat (teto do alocador) | ≤ 16.384 | parâmetro (ADR-0006) |
| Buffer de leitura do ZIP + buffer do `FlowWriter` | 4.096 | parâmetro |
| Métricas: 3 estilos de leitura + UI | ~11.700 | 4 × ~2.934 (cálculo) |
| **Subtotal conhecido** | **~85.100** | cálculo; o maior bloco exigido é de 19.200 |

Esse é o **pico do produto**. Confirmar com a sonda H7 no spike da Fase 2 (M-06/M-08).

### 5.3 Modo rede (Fase 3)

| Item | Bytes | Base |
|---|---|---|
| Faixa 1 (interface) | 19.200 | ADR-0004 |
| Pilha Wi-Fi | **medir**; o Arduino usa 8 buffers RX estáticos de 1,6 KB = 12.800 só de RX estático | [F50][F51] (cálculo) |
| TLS (Mbed TLS) | 22.000–42.000; RX de até ~16.700 contíguos se não houver MFL | [F49][F39] |
| Buffer HTTP → SD | 4.096 | parâmetro |
| expat do OPDS (teto) | ≤ 16.384 | parâmetro |
| Arena de uma página de feed (25 entradas [F55]) | 6.144 | parâmetro |
| Métricas da fonte de UI | ~2.934 | cálculo |

A fonte de leitura (cópia na RAM, §5.1) é descarregada antes de entrar no modo rede.

Meta M-10: heap livre ≥ 60 KB e maior bloco ≥ 20 KB **antes** do handshake (sonda H8).

## 6. Renderização em faixas

1. O `ReaderSession` entrega uma `layout::Page`: uma lista de linhas, cada uma com deslocamento inicial
   e final, `y`, largura, número de espaços e flags.
2. **Cache de texto da página (issue #3).** Logo depois do layout, `layout::buildPageText` faz **uma**
   passada pelo fluxo (`seek` no início da página e `next()` até o fim) e guarda, por linha, os glifos já
   prontos: code point já trocado pelo substituto (U+FFFD ou `?`) e `x` já justificado (8 bits; a tela tem
   240 px). Cabem 1.024 glifos (~3,3 KB estáticos; uma página real com a fonte de 16 px tem até ~300). Se
   não couber (texto patológico), as linhas que sobraram são desenhadas do fluxo — correto, só mais lento.
   O cache é invalidado ao abrir/fechar livro; `redraw()` (voltar do menu) reaproveita o da mesma página.
3. O `PageRenderer`, para cada faixa `k` (`y0 = 40·k`):
   - preenche o sprite da faixa livre com a cor de fundo;
   - para cada linha com `[y, y + lineHeight)` ∩ `[y0, y0 + 40)` ≠ ∅, desenha os glifos do cache em
     `y − y0` (`layout::drawBand`). Uma linha que cruza a borda é desenhada nas duas faixas, a partir da
     memória; o sprite recorta o que passa da borda;
   - desenha o rodapé (percentual; F5: barra de status) na última faixa;
   - espera o DMA anterior terminar e faz `pushImageDMA` da faixa;
   - alterna para a outra faixa.
4. Os bitmaps dos glifos vêm da **cópia da fonte na RAM** (`lgfx::PointerWrapper`): o desenho não toca no
   SD. Antes (fase 1) cada glifo custava dois `seek` + duas leituras no cartão (cabeçalho e bitmap, no
   `VLWfont::drawChar` da LovyanGFX 1.3.1) e cada linha era relida do fluxo em cada faixa — o que
   travava a abertura e a virada. O build `-DCYD_PERF_LEGACY=1` (ambiente `cyd2usb_legacy`) mantém esse
   caminho para comparação na placa (`docs/teste-hardware.md` §14).
5. Com uma faixa só, o fluxo é o mesmo, mas sem sobrepor desenho e envio.
6. São 8 faixas por página em retrato (320/40, cálculo). O diagnóstico registra separadamente
   `t_layout` (inclui montar o cache), `t_desenho` e `t_envio` (M-02); a bancada serial (`bench`) separa
   também o tempo do cache (`text_ms`).

**Desempenho — regressão no PC.** `test_integration` pagina livros inteiros com a fonte real
(`teste-16.vlw`) e desenha cada página dos dois jeitos num coletor falso: o cache faz no máximo 1 `seek`
por página e desenha exatamente os mesmos glifos nas mesmas posições que o caminho antigo (que fazia ~16
`seek` e ~1,5× mais `next()` por página). Com a janela de 4 KB do fluxo, as leituras do arquivo foram as
mesmas nos dois caminhos nesses livros: o custo do reler por faixa era CPU (decodificar e reconstituir o
estado do fluxo), não SD — o SD vinha da fonte.

## 7. microSD, NVS e memória RTC

```
/books/                         livros do usuário (.txt; .epub a partir da F2)
/books/<Coleção>/...            subpasta = coleção (até 4 níveis) — P-06
/books/Downloads/               coleção criada pelo modo rede (F3)
/.cyd/
  VERSION                       versão do layout de /.cyd (para migrações)
  settings.txt                  configurações (§15), troca segura
  catalogs.txt                  catálogos OPDS (F3)
  library.idx                   índice da biblioteca: caminho, BookId, título, autor, formato, tamanho, data (F2)
  fonts/                        literata-*.vlw + OFL.txt (copiados de data/fonts/)
  books/<BookId>/
    meta.txt                    codificação e modo de parágrafo (TXT); título e autor (EPUB)
    progress.txt                posição, percentual, flag de problema — troca segura
    bookmarks.txt               (F5)
    thumb.565                   miniatura da capa em RGB565 (F2)
    zip.idx                     índice das entradas do ZIP (F2)
    flow/<flowVer>/chNNNN.flw   fluxo por capítulo (F2)
    pages/<layoutKey>/chNNNN.pgm  mapa de páginas (F2, opcional)
```

| Onde | O que | Por quê |
|---|---|---|
| **NVS** | calibração do toque, guarda de boot (RNF-08), perfil de painel forçado; F3: até 3 redes Wi-Fi | precisa funcionar sem cartão; senhas fora do SD (RNF-16) |
| **Memória RTC** | livro e posição ao dormir; intenção ao sair do modo rede | sobrevive ao sono profundo e ao `esp_restart` |
| **SD** | todo o resto | RF-42 |

Regras de gravação e `BookId` estão no ADR-0012.

## 8. Partições da flash

`min_spiffs.csv` [A5]:

| Nome | Tipo | Offset | Tamanho | Uso |
|---|---|---|---|---|
| nvs | data/nvs | 0x9000 | 0x5000 (20 KB) | §7 |
| otadata | data/ota | 0xE000 | 0x2000 | reservado (OTA, RF-46) |
| app0 | app/ota_0 | 0x10000 | 0x1E0000 (1.966.080 B) | firmware |
| app1 | app/ota_1 | 0x1F0000 | 0x1E0000 | reservado (OTA) |
| spiffs | data/spiffs | 0x3D0000 | 0x20000 | não usada |
| coredump | data/coredump | 0x3F0000 | 0x10000 | análise de reinícios (RNF-08) |

O tamanho do binário é monitorado a cada build e precisa caber em `app0`, com folga para o bundle de CAs
(~70 KB [F52]) na Fase 3.

## 9. Fluxo de boot

```mermaid
flowchart TD
  A[Reset ou despertar] --> B[Serial, NVS, motivo do reset — H0]
  B --> C{Reset por panic/WDT<br/>com guarda de boot ativa?}
  C -- sim --> C1[Marca o livro como problemático;<br/>não reabre automaticamente — RNF-08]
  C -- não --> D
  C1 --> D[Display: detecção do painel, retrato, fonte de UI na flash;<br/>alocação das faixas — H1]
  D --> E[Toque: carrega a calibração da NVS]
  E --> F{Sem calibração ou<br/>toque mantido no splash?}
  F -- sim --> F1[Tela de calibração — RF-02] --> G
  F -- não --> G[SD no VSPI]
  G --> H{SD montado?}
  H -- não --> H1[Insira o cartão microSD + Tentar de novo — RF-03] --> G
  H -- sim --> I[Garante /.cyd, carrega settings.txt ou padrões;<br/>fonte de leitura do SD — H2]
  I --> J{Despertou do sono com livro na RTC<br/>e sem guarda de problema?}
  J -- sim --> K[Abre o livro na posição — fluxo de leitura]
  J -- não --> L[Biblioteca: lista /books — H3]
  L --> M[Backlight liga só depois do primeiro quadro]
```

## 10. Fluxo de leitura

```mermaid
sequenceDiagram
  actor U as Usuário
  participant UI as LibraryScreen/ReaderScreen
  participant ST as store
  participant FL as TxtFlow
  participant RS as ReaderSession
  participant PR as PageRenderer
  U->>UI: toca num livro
  UI->>ST: lê os primeiros 4 KB uma vez: BookId (bookIdFromPrefix), lê meta.txt e progress.txt
  alt sem meta.txt
    UI->>FL: detectEncoding + detectParagraphMode (amostra de 16 KB; reaproveita os 4 KB já lidos)
    UI->>ST: grava meta.txt (troca segura)
  end
  UI->>ST: grava a guarda de boot na NVS (via src/hal)
  UI->>RS: openAt(offset salvo)
  RS->>FL: blockStartAtOrBefore, depois linhas até conter o offset
  RS-->>UI: Page
  UI->>PR: buildPageText (1 passada) + render(Page) em faixas — H4
  UI->>ST: last.txt (só se mudou; depois da 1ª página)
  loop cada toque
    U->>UI: toque (zona esquerda / centro / direita)
    UI->>RS: next() / prev() / abre o menu
    RS-->>UI: Page
    UI->>PR: render(Page)
    UI->>ST: ProgressSaver.onPageShown(pos, nowMs) → grava até 3 s depois
  end
  U->>UI: Menu → Voltar à biblioteca / Dormir
  UI->>ST: flush do progresso; apaga a guarda de boot
```

## 11. Pipeline de EPUB (Fase 2)

Desenho completo no ADR-0006. Resumo:

1. **Abrir:** `zip.idx` existe? Se não, percorre o diretório central em streaming e indexa só o
   necessário → `container.xml` → OPF (metadados, spine, capa, idioma) → NCX/nav.
2. **Capítulo sem fluxo:** libera a 2ª faixa → inflate segmentado → expat → `XhtmlToFlow` →
   `chNNNN.flw` → realoca a faixa.
3. **Capítulo com fluxo:** `EpubFlow` → o mesmo `ReaderSession` da Fase 1.
4. **Posição:** `(capítulo, deslocamento no fluxo, flowVersion)`. O percentual do livro sai do tamanho
   descomprimido dos capítulos.
5. **Na indexação:** título, autor e miniatura (`thumb.565`) entram no `library.idx` (P-04: capas sim,
   imagens no texto não).

## 12. Modo rede e OPDS (Fase 3)

Desenho completo no ADR-0009. Resumo:

1. Biblioteca → "Catálogos". O firmware fecha o livro, libera os buffers do leitor e liga o Wi-Fi (rede
   salva na NVS ou teclado na tela).
2. `HttpFetcher` (HTTPS com bundle de CAs, ou HTTP para o calibre local) → `lib/opds` em streaming → lista
   paginada (25 itens por página no Gutenberg [F55]).
3. Baixar: a aquisição `.epub.noimages` tem preferência [A8] → `/books/Downloads/<nome saneado>.epub.part`
   → renomeia ao terminar → entra no índice.
4. Sair (ou "Ler agora"): grava a intenção na RTC → `esp_restart` → boot limpo → abre o livro.

## 13. Energia e bateria

Desenho completo no ADR-0010. Resumo:

- **Hardware externo:** célula 1S → módulo carregador com proteção → chave → boost de 5 V (com Schottky)
  → **P1 VIN/GND**. A tensão é lida por um divisor de 100 kΩ/100 kΩ + 100 nF no **GPIO35 (P3)**.
- **Estados:** Ativo → Escurecido → Tela apagada → Sono profundo, com os tempos em `settings.txt`.
- **Despertar:** `ext0` no GPIO36 (toque) + `ext1` no GPIO0 (BOOT). **Validar no hardware.**
- **Na Fase 1:** PWM do backlight, apagar por inatividade, "Dormir" manual com despertar e retomada, e
  tensão da bateria no diagnóstico (`bateria.instalada=1`).

## 14. Telas da interface

```mermaid
stateDiagram-v2
  [*] --> Splash
  Splash --> Calibracao: sem calibração / toque mantido
  Splash --> SemCartao: SD falhou
  SemCartao --> Splash: Tentar de novo
  Calibracao --> Biblioteca
  Splash --> Biblioteca
  Splash --> Leitura: despertar com livro
  Biblioteca --> Biblioteca: entra/sai de coleção, página ±
  Biblioteca --> Leitura: toca num livro
  Biblioteca --> Diagnostico: botão de diagnóstico
  Leitura --> MenuLeitura: toque no centro
  MenuLeitura --> Biblioteca: Voltar à biblioteca
  MenuLeitura --> Dormindo: Dormir
  MenuLeitura --> Diagnostico
  Diagnostico --> TesteToque: Teste de precisão (M-12)
  Diagnostico --> Calibracao: Recalibrar
  Diagnostico --> Leitura: Virada automática (M-09)
  Leitura --> Mensagem: erro previsto (RF-12)
  Mensagem --> Biblioteca
  Dormindo --> [*]
```

- **Zonas de toque na leitura:** terço esquerdo = voltar, terço central = menu, terço direito = avançar
  (RF-07/RF-09).
- **Alvos de interface:** ≥ 40×40 px (RNF-12).
- **Textos:** todos em `src/ui/Strings.h`, em PT-BR (RNF-11).
- **Fase 3** acrescenta: Wi-Fi, Teclado, Catálogos, Feed, Detalhes, Download.
- **Fase 5** acrescenta: Aparência, Sumário, Marcadores, Sobre.

## 15. Configurações

O arquivo `/.cyd/settings.txt` usa o formato `chave=valor`, com `versao=1` na primeira linha. Chaves
desconhecidas são ignoradas e chaves ausentes recebem o padrão. Os valores abaixo são **parâmetros
iniciais**.

| Chave | Padrão | Fase |
|---|---|---|
| `fonte.leitura` | `literata-20.vlw` (gerada por `tools/fontgen`; 17 e 20 disponíveis) | 1 |
| `layout.margem_px` / `layout.entrelinha_pct` / `layout.recuo_px` / `layout.justificar` | 10 / 120 / 16 / 0 | 1 (justificar: 2) |
| `brilho.nivel` | 80 (0–100) | 1 |
| `energia.escurecer_s` / `energia.apagar_s` / `energia.dormir_s` | 60 / 120 / 0 (0 = nunca; F5: 600; máx. 86.400) | 1 / 5 |
| `bateria.instalada` / `bateria.divisor_x1000` | 0 / 2000 | 1 |
| `biblioteca.abrir_ultimo` | 0 | 5 |

- Valores fora da faixa são ignorados (vale o padrão). Os tempos de energia vão até 86.400 s (1 dia), o
  que mantém `s × 1000` dentro do `uint32` de milissegundos.
- `biblioteca.abrir_ultimo` já existe no firmware da Fase 1, **desligado por padrão** (a interface para
  ligá-lo é da Fase 5; até lá, só editando o arquivo). Ligado, abre no boot o livro de `/.cyd/last.txt`,
  **exceto** se o `progress.txt` desse livro tiver `problema=1` (RNF-08) — a mesma regra vale para a
  retomada do sono profundo. Gravar o progresso preserva `problema=1`; abrir o livro pela biblioteca
  continua possível. Mostrar a marca na lista da biblioteca fica para quando houver o índice (F2), pois
  exige o `BookId` de cada arquivo (4 KB lidos por livro).

---

## 16. Especificação da fundação (Fase 1)

### 16.1 Escopo

| Implementa na Fase 1 | Só desenhado (fases seguintes) |
|---|---|
| Projeto PlatformIO (`cyd2usb` + `native`), pinagem num único header | EPUB: `zip`, `inflate`, `xml`, `epub`, `EpubFlow`, cache de fluxo e de páginas (F2) |
| Display com detecção ST7789/ILI9341, retrato, teste de cores, backlight PWM | Hifenização Liang (F2); justificação pode vir na F1 se sobrar tempo, já que o `layout` suporta |
| Toque com calibração na NVS e teste de precisão | Índice persistente `library.idx`, miniaturas de capa (F2) |
| SD no VSPI, "Insira o cartão" com nova tentativa | Wi-Fi, OPDS, download, reinício na saída do modo rede (F3) |
| Biblioteca por pastas (coleções) com TXT, ordenação pt-BR, paginação | Conversor de PC (F4) |
| TXT UTF-8 **e CP1252** (detecção), dois modos de parágrafo, corte forçado | Fontes múltiplas e tamanhos, temas, LDR, barra de status, marcadores (F5) |
| Paginação, avançar e voltar exatos, percentual no rodapé | Sono profundo automático por tempo, indicador de bateria na barra, aviso de bateria fraca (F5) |
| Progresso com troca segura, retomada após desligar | Sonda TLS (opcional na F1; obrigatória no início da F3) |
| Diagnóstico (RF-11) com sondas de heap, tempos e virada automática | OTA (F6, se aprovada) |
| Energia: apagar por inatividade, "Dormir" manual + despertar, tensão da bateria no diagnóstico | |
| Guarda de boot (RNF-08), já que é barata | |
| Fontes: Literata VLW no SD e Noto Sans VLW na flash, com `tools/fontgen` | |

### 16.2 Estrutura de diretórios

```
cyd-ereader/
├── platformio.ini
├── include/
│   └── board_cyd2usb.h            # TODOS os pinos e constantes da placa (único lugar)
├── src/
│   ├── main.cpp                   # setup()/loop(): cria App e chama App::tick()
│   ├── app/App.{h,cpp}            # composição + máquina de telas + laço de eventos
│   ├── hal/CydDisplay.{h,cpp}     # classe LGFX própria, detecção do painel, faixas, backlight
│   ├── hal/CydTouch.{h,cpp}
│   ├── hal/SdFileSystem.{h,cpp}   # implementa store::FileSystem
│   ├── hal/NvsStore.{h,cpp}
│   ├── hal/PowerHal.{h,cpp}
│   ├── hal/HeapProbe.{h,cpp}
│   └── ui/                        # Strings.h, PageRenderer, *Screen.{h,cpp}, UiFont (array VLW na flash)
├── lib/
│   ├── core/src/core/Status.h
│   ├── text/src/text/{Utf8,Cp1252,Encoding,Collation}.{h,cpp}
│   ├── store/src/store/{FileSystem,MemFileSystem,AtomicWrite,KeyValue,BookId,BookFiles,Settings}.{h,cpp}
│   ├── font/src/font/{FontMetrics,VlwMetrics}.{h,cpp}
│   ├── flow/src/flow/{FlowSource,TxtFlow}.{h,cpp}
│   ├── layout/src/layout/{Layout,Hyphenator}.{h,cpp}
│   ├── reader/src/reader/{ReaderSession,ProgressSaver,TapZone}.{h,cpp}
│   ├── library/src/library/FolderListing.{h,cpp}
│   ├── power/src/power/{PowerPolicy,BatteryGauge}.{h,cpp}
│   └── diag/src/diag/TimingStats.{h,cpp}
├── test/
│   ├── test_text/ test_store/ test_font/ test_flow/ test_layout/
│   ├── test_reader/ test_library/ test_power/ test_diag/   # cada um com test_main.cpp (Unity)
│   └── fixtures/                  # TXT de teste, VLW de teste
├── data/fonts/                    # literata-*.vlw, OFL.txt (copiar para /.cyd/fonts/ no SD)
├── tools/
│   ├── fontgen/                   # Python + freetype-py: TTF → VLW com o conjunto do RNF-11
│   └── test-native.ps1            # PATH do MSYS2 + pio test -e native
└── docs/
```

Inclusões no formato `#include "text/Utf8.h"`: cada `lib/<m>/src/` entra no *include path* pelo LDF.

### 16.3 `platformio.ini`

```ini
[platformio]
default_envs = cyd2usb

[env]
test_framework = unity
lib_ldf_mode = chain+

[cyd]
version = 0.2.0                         ; fonte única da versão (docs/versionamento.md)

[env:cyd2usb]
platform = espressif32 @ 8.0.0          ; Arduino-ESP32 3.3.12 — ADR-0001
board = esp32dev
framework = arduino
board_build.partitions = min_spiffs.csv
monitor_speed = 115200
monitor_filters = esp32_exception_decoder
lib_deps =
    lovyan03/LovyanGFX @ 1.3.1          ; recuar para 1.2.36 se não compilar — ADR-0002
extra_scripts = pre:tools/version.py     ; valida o SemVer e gera CYD_FW_BUILD (+g<hash>[.dirty])
build_flags =
    -DCYD_FW_VERSION=\"${cyd.version}\"
    -DCORE_DEBUG_LEVEL=3
    -DCYD_SD_FREQ_HZ=20000000           ; ADR-0003
    ; -DCYD_PANEL_FORCE=ST7789          ; ou ILI9341 — força o perfil

[env:native]
platform = native @ 1.2.1               ; GCC do MSYS2 (C:\msys64\mingw64\bin) no PATH — ADR-0011
build_flags =
    -std=c++17
    -Wall -Wextra
    -DCYD_NATIVE=1
test_build_src = no                     ; compila só lib/ + test/
```

Os testes que leem fixtures montam o caminho a partir de `test/fixtures/` relativo ao diretório do
projeto. Se o diretório de trabalho do `pio test` não for a raiz, troque por uma flag com o caminho
absoluto **(confirmar no primeiro teste)**.

### 16.4 Interfaces públicas (esboço dos headers)

São esboços: os nomes e as assinaturas guiam a implementação, e os detalhes podem mudar se o teste
pedir. Todos os módulos usam o `namespace cyd::<módulo>`.

```cpp
// lib/core/src/core/Status.h
namespace cyd {
enum class Status : uint8_t { Ok, End, Empty, NotFound, IoError, Corrupt, NoMemory, Truncated, Unsupported };
}
```

```cpp
// lib/text — Utf8.h, Cp1252.h, Encoding.h, Collation.h
namespace cyd::text {
constexpr char32_t kReplacement = 0xFFFD;
// Decodifica 1 code point em buf[pos..len); avança pos ≥ 1. Sequência inválida, overlong, surrogate
// ou truncada → kReplacement, avançando 1 byte. Nunca lê além de len.
char32_t decodeUtf8(const uint8_t* buf, size_t len, size_t& pos);
size_t   encodeUtf8(char32_t cp, char out[4]);          // devolve 1..4
char32_t decodeCp1252(uint8_t b);                       // 0x81/0x8D/0x8F/0x90/0x9D → kReplacement
enum class Encoding : uint8_t { Utf8, Cp1252 };
size_t   utf8BomLength(const uint8_t* buf, size_t len); // 3 ou 0
// Regras do ADR-0005 §7. Se atEof = false, ignora sequência incompleta no fim da amostra.
Encoding detectEncoding(const uint8_t* sample, size_t len, bool atEof);
// Colação pt-BR: compara dobrando acentos e caixa (Á→a, ç→c); empate → byte a byte.
int      compareTitles(const char* utf8a, const char* utf8b);
}
```

```cpp
// lib/store — FileSystem.h, AtomicWrite.h, KeyValue.h, BookId.h, BookFiles.h, Settings.h
namespace cyd::store {
enum class OpenMode : uint8_t { Read, WriteTruncate };
class File {
 public:
  virtual ~File() = default;
  virtual int32_t  read(uint8_t* dst, size_t n) = 0;          // < 0 = erro de E/S
  virtual int32_t  write(const uint8_t* src, size_t n) = 0;
  virtual bool     seek(uint32_t pos) = 0;
  virtual uint32_t position() const = 0;
  virtual uint32_t size() const = 0;
  virtual bool     flush() = 0;
};
struct DirEntry { const char* name; bool isDir; uint32_t size; }; // name válido só durante o callback
class FileSystem {
 public:
  virtual ~FileSystem() = default;
  virtual std::unique_ptr<File> open(const char* path, OpenMode mode) = 0;  // nullptr se falhar
  virtual Status list(const char* dir, bool (*onEntry)(const DirEntry&, void* ctx), void* ctx) = 0;
  virtual bool exists(const char* path) = 0;
  virtual bool mkdirs(const char* path) = 0;
  virtual bool rename(const char* from, const char* to) = 0;  // falha se `to` existir (como no FatFs)
  virtual bool remove(const char* path) = 0;
};
class MemFileSystem : public FileSystem { /* + failNextOp(Op) para injetar falhas nos testes */ };

// Protocolo .tmp/.bak do ADR-0012. A leitura recupera do .bak.
Status writeAtomically(FileSystem& fs, const char* path, const uint8_t* data, size_t len);
Status readWithRecovery(FileSystem& fs, const char* path, uint8_t* buf, size_t cap, size_t& outLen);

// Códec chave=valor: o parse chama onPair para cada linha válida; linhas ruins são ignoradas.
Status parseKeyValues(const char* text, size_t len,
                      void (*onPair)(const char* key, const char* value, void* ctx), void* ctx);

using BookId = uint64_t;                                   // FNV-1a 64 (tamanho + primeiros 4.096 B)
Status computeBookId(File& f, BookId& out);
void   bookIdToHex(BookId id, char out[17]);

struct BookMeta     { text::Encoding encoding; uint8_t paragraphMode; };      // meta.txt
struct BookProgress { uint16_t chapter; uint32_t offset; uint16_t permille;
                      uint32_t flowVersion; bool problem; };                   // progress.txt
Status loadMeta(FileSystem&, BookId, BookMeta&);       Status saveMeta(FileSystem&, BookId, const BookMeta&);
Status loadProgress(FileSystem&, BookId, BookProgress&); Status saveProgress(FileSystem&, BookId, const BookProgress&);

struct Settings { /* campos do §15 */ };
Settings defaultSettings();
Status   loadSettings(FileSystem&, Settings& out);     // ausente ou corrompido → padrões + Status informativo
Status   saveSettings(FileSystem&, const Settings&);
}
```

```cpp
// lib/font — FontMetrics.h, VlwMetrics.h
namespace cyd::font {
class FontMetrics {
 public:
  virtual ~FontMetrics() = default;
  virtual uint16_t advance(char32_t cp) const = 0;   // glifo ausente → avanço do substituto
  virtual bool     has(char32_t cp) const = 0;
  virtual uint16_t lineHeight() const = 0;           // ascent + descent
  virtual uint16_t ascent() const = 0;
};
class VlwMetrics : public FontMetrics {               // tabela ordenada {cp, advance}; busca binária
 public:
  Status load(store::File& vlw, uint8_t* table, size_t tableBytes); // memória fornecida pelo chamador
};
class FixedMetrics : public FontMetrics { public: FixedMetrics(uint16_t adv, uint16_t lh, uint16_t asc); };
}
```

```cpp
// lib/flow — FlowSource.h, TxtFlow.h
namespace cyd::flow {
using Offset = uint32_t;
enum class ItemKind : uint8_t { Char, BlockEnd, End };
enum class BlockKind : uint8_t { Paragraph /* F2: H1..H6, Quote, ListItem, Rule, Image */ };
struct Style { bool bold = false, italic = false; };
struct Item { ItemKind kind; char32_t cp; Offset offset; Offset nextOffset; BlockKind block; Style style; };
class FlowSource {
 public:
  virtual ~FlowSource() = default;
  virtual Offset size() const = 0;
  virtual Status seek(Offset pos) = 0;                 // pos precisa ser fronteira de code point
  virtual Item   next() = 0;                           // avança; End no fim; erro de E/S → End + lastError()
  virtual Status lastError() const = 0;
  virtual Offset blockStartAtOrBefore(Offset pos) = 0; // TXT: limite de parágrafo ou corte forçado
};
enum class ParagraphMode : uint8_t { BlankLineSeparated, LinePerParagraph };
ParagraphMode detectParagraphMode(const uint8_t* sample, size_t len);
constexpr uint32_t kForcedCutStride = 4096;           // ADR-0005 §5
class TxtFlow : public FlowSource {
 public:
  TxtFlow(store::File& file, text::Encoding enc, ParagraphMode mode, uint8_t* buf, size_t bufLen);
  // \r\n → \n; BOM pulado; no modo BlankLineSeparated, \n simples vira espaço e espaços repetidos colapsam
};
}
```

```cpp
// lib/layout — Layout.h, Hyphenator.h
namespace cyd::layout {
struct Params {
  uint16_t width, height;                 // área da página em px (240×320 em retrato)
  uint16_t marginL, marginR, marginT, marginB;
  uint16_t footerHeight;                  // rodapé de percentual
  uint8_t  lineSpacingPct;                // 100 = lineHeight da fonte
  uint16_t indentPx, paragraphGapPx;
  bool     justify;
};
struct Line { flow::Offset start, end; uint16_t y, width; uint8_t spaces; bool firstOfBlock, lastOfBlock, hyphenated; };
constexpr uint8_t kMaxLines = 32;
struct Page { flow::Offset start, end; uint8_t count; Line lines[kMaxLines]; bool atStart, atEnd; };
class Hyphenator {
 public:
  virtual ~Hyphenator() = default;
  // Pontos de quebra válidos (índices em word) em ordem crescente; devolve a quantidade.
  virtual uint8_t breaks(const char32_t* word, uint8_t len, uint8_t* out, uint8_t max) const = 0;
};
class NoHyphenation : public Hyphenator { /* sempre 0 */ };
// Quebra gulosa de UMA linha a partir de `start` (início de linha válido). Determinística.
Status nextLine(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                flow::Offset start, bool firstOfBlock, Line& out);
// Página para a frente a partir de `start`.
Status pageForward(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                   flow::Offset start, Page& out);
// Página que termina exatamente em `end` — ADR-0005 §4.
Status pageBackward(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                    flow::Offset end, Page& out);
// Início da linha que contém `pos` (para abrir numa posição salva).
Status lineStartContaining(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                           flow::Offset pos, flow::Offset& lineStart);
}
```

```cpp
// lib/reader — ReaderSession.h, ProgressSaver.h, TapZone.h
namespace cyd::reader {
struct Position { uint16_t chapter = 0; flow::Offset offset = 0; };
class ReaderSession {
 public:
  ReaderSession(flow::FlowSource&, const font::FontMetrics&, const layout::Params&, const layout::Hyphenator&);
  Status openAt(flow::Offset pos);          // ajusta para o início da linha que contém pos; arquivo vazio → Empty
  Status next();                            // End na última página (a página atual não muda)
  Status prev();                            // usa o anel de histórico; sem histórico → pageBackward
  const layout::Page& page() const;
  Position position() const;                // início da página atual
  uint16_t permille() const;                // 0 na 1ª página, 1000 na última (RF-10)
};
class ProgressSaver {                        // RF-08: grava ≤ 3 s depois da virada; flush imediato
 public:
  explicit ProgressSaver(uint32_t delayMs = 2500);  // 2,5 s de prazo + ~0,5 s da troca segura <= 3 s
  void onPageShown(Position p, uint16_t permille, uint32_t nowMs);
  bool due(uint32_t nowMs) const;            // o chamador grava com store::saveProgress
  Position pending() const; void markSaved();
};
enum class TapZone : uint8_t { Prev, Menu, Next };
TapZone classifyTap(int16_t x, int16_t y, uint16_t screenW, uint16_t screenH); // terços horizontais
}
```

```cpp
// lib/library — FolderListing.h
namespace cyd::library {
enum class EntryKind : uint8_t { Collection, Book };
enum class BookFormat : uint8_t { Txt, Epub, Unsupported };
struct Entry { EntryKind kind; BookFormat format; const char* name; uint32_t size; };
BookFormat formatFromName(const char* name);   // sem diferenciar caixa
class FolderListing {
 public:
  FolderListing(char* arena, size_t arenaBytes, Entry* entries, size_t maxEntries);
  // Ordena: coleções primeiro, depois livros, compareTitles. Ignora nomes que começam com "." e
  // formatos não suportados (na F1, .epub aparece como Unsupported e fica oculto).
  // Status::Truncated se a arena ou as entradas acabarem.
  Status load(store::FileSystem& fs, const char* folderPath);
  size_t count() const; const Entry& at(size_t i) const;
};
}
```

```cpp
// lib/power — PowerPolicy.h, BatteryGauge.h
namespace cyd::power {
enum class PowerState : uint8_t { Active, Dimmed, ScreenOff, DeepSleep };
struct PowerConfig { uint32_t dimAfterMs, offAfterMs, sleepAfterMs; };   // 0 = nunca
class PowerPolicy {
 public:
  explicit PowerPolicy(PowerConfig cfg);
  PowerState onActivity(uint32_t nowMs);     // qualquer toque → Active
  PowerState tick(uint32_t nowMs);           // aplica os tempos
  PowerState state() const;
  bool consumeWakeTouch();                   // true se o toque só "acordou" a tela (não vira página)
};
struct BatteryReading { uint16_t cellMv; uint8_t percent; bool low, critical; };
class BatteryGauge {
 public:
  BatteryGauge(uint16_t dividerX1000, uint16_t lowMv, uint16_t criticalMv);
  BatteryReading update(uint16_t adcMv);     // média móvel interna; % por tabela de descarga (ajustar na F5)
};
}
```

```cpp
// lib/diag — TimingStats.h
namespace cyd::diag {
class TimingStats {                          // anel de 64 amostras
 public:
  void add(uint32_t ms); uint32_t last() const; uint32_t max() const; uint32_t p95() const; uint16_t count() const;
};
}
```

**Hardware (`src/hal`), interfaces mínimas:**

```cpp
class CydDisplay {           // LovyanGFX por dentro
 public:
  bool begin();                              // detecta o painel; retrato; backlight 0
  const char* panelName() const; uint8_t panelId() const;
  uint16_t* band(uint8_t i); uint8_t bandCount() const; static constexpr uint16_t kBandH = 40;
  void pushBand(uint16_t y0, uint8_t i);     // DMA; espera o envio anterior
  lgfx::LovyanGFX& gfx();                    // para as telas de interface
  void setBacklight(uint8_t pct); void sleep(); void wake();
  bool releaseSecondBand(); bool reacquireSecondBand();
};
class CydTouch {
 public:
  bool begin(NvsStore&);                     // carrega a calibração
  bool pressed() const;                      // lê o nível do GPIO36 (barato)
  bool read(int16_t& x, int16_t& y);         // coordenadas calibradas
  void calibrate(CydDisplay&, NvsStore&);    // RF-02
  void prepareForDeepSleep();                // XPT2046 em power-down com PENIRQ habilitado (ADR-0010)
};
class PowerHal {
 public:
  uint16_t readBatteryAdcMv();               // GPIO35, 12 dB, analogReadMilliVolts
  [[noreturn]] void deepSleep(const RtcResume& r, bool allowTouchWake); // ext0 GPIO36 + ext1 GPIO0
  WakeCause wakeCause(RtcResume& out);
};
struct HeapSnapshot { uint32_t freeB, minFreeB, largestB, atMs; };
class HeapProbe { public: void mark(const char* id); const HeapSnapshot* get(const char* id) const; };
```

### 16.5 Testes a escrever primeiro (ordem de implementação)

1. **`test_text`:** UTF-8 de 1 a 4 bytes, BOM, truncado, overlong, surrogate → U+FFFD; CP1252 (0x80 → €,
   0x93/0x94 → aspas, 0x96 → en dash, 0x81 → U+FFFD); `detectEncoding` em ASCII, UTF-8, CP1252 e misto,
   e com a amostra cortada no meio de uma sequência; ordem "Alice" < "Álvaro" < "Bruno" e "ç" ≈ "c".
2. **`test_store`:** `MemFileSystem`; `writeAtomically` com falha injetada em cada passo → a leitura
   recupera o `.bak` ou os padrões; códec com linha corrompida e chave desconhecida; `BookId` igual depois
   de renomear e diferente com conteúdo diferente; ida e volta do progresso.
3. **`test_font`:** `VlwMetrics` no VLW de fixture (quantidade de glifos, avanço de `a` e `ç`, ausente
   → substituto); cabeçalho truncado → `Corrupt`.
4. **`test_flow`:** os dois modos de parágrafo; `\r\n`; deslocamentos corretos com multibyte e CP1252;
   `blockStartAtOrBefore` com parágrafo normal e com o corte forçado em múltiplos de 4.096 (arquivo sem
   `\n`); `detectParagraphMode` em amostra estilo Gutenberg e uma linha por parágrafo.
5. **`test_layout`:** nenhuma linha passa da largura (RF-06); palavra maior que a linha é cortada; recuo
   na 1ª linha do bloco; a página respeita a altura; *golden* com o VLW real: inícios de linha de um
   parágrafo conhecido.
6. **`test_reader`:** 0‰ na 1ª página e 1000‰ na última; avançar 10 e voltar 10 dá o mesmo início
   (RF-07), **também depois de `openAt` no meio do arquivo (sem histórico)**; `openAt` fora de início de
   linha ajusta para trás; arquivo de 0 byte → `Empty`; `ProgressSaver` com tempo simulado (prazo 2,5 s);
   `classifyTap`.
7. **`test_library`:** coleções antes de livros, ordem pt-BR, ocultos ignorados, `Truncated` com arena
   pequena, extensão sem diferenciar caixa.
8. **`test_power`:** transições com tempo simulado, atividade zera os tempos, 0 = nunca, o toque de
   despertar não vira página; `BatteryGauge` com razão do divisor e limiares.
9. **`test_diag`:** p95 com menos e com mais de 64 amostras.

**Fixtures:**
- `chars.txt`: todo o conjunto do RNF-11 + sequências inválidas;
- `cp1252.txt`;
- `misto.txt`;
- `gutenberg-estilo.txt`;
- `um-paragrafo-por-linha.txt`;
- `sem-quebras-20k.txt`;
- `vazio.txt`;
- `teste-16.vlw`, gerado pelo `tools/fontgen`.

### 16.6 Sondas de heap e tempos (RF-11, RNF-03)

Cada sonda registra `ESP.getFreeHeap()`, `ESP.getMinFreeHeap()`,
`heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)` e `millis()`. Elas ficam na tela de diagnóstico e no
log serial, em linha fácil de copiar:

```
HEAP <id> free=<B> min=<B> big=<B> t=<ms>
```

| Id | Ponto | Meta relacionada |
|---|---|---|
| H0 | início do `setup()` | referência |
| H1 | display iniciado + faixas alocadas | M-08 |
| H2 | toque + SD + configurações + fonte de leitura carregadas | M-08 |
| H3 | biblioteca desenhada (fim do boot) | M-01, M-08, referência do ADR-0009 |
| H4 | primeira página do livro desenhada | M-05, M-08 |
| H5 | a cada 100 viradas na virada automática; H5-final após 2.000 | M-09 (queda ≤ 2 KB em relação à virada 10) |
| H6 | imediatamente antes do sono profundo | — |
| H7 (F2) | pico da preparação de capítulo EPUB | M-06, M-08 |
| H8/H9 (F3, ou sonda opcional na F1) | antes e depois do handshake TLS | M-10 |

**Tempos (`TimingStats`):**
- boot: do início do `setup()` até H3, mais a medição externa com cronômetro desde a energização, porque
  o `millis()` não conta o bootloader;
- abertura de livro: do toque até a 1ª página;
- virada: do toque solto até a última faixa enviada, com p95 e máximo;
- divisão da virada em `t_layout`, `t_desenho` e `t_envio`.

### 16.7 Tela de diagnóstico (RF-11)

Acesso: botão na biblioteca ou item "Diagnóstico" no menu de leitura. Conteúdo, rolável em páginas:

1. **Sistema:**
   - versão com metadados de build (`CYD_FW_BUILD`, ex.: `0.2.0+g1a2b3c4`);
   - fonte de leitura (`ram <KB>`, `sd` ou `nenhuma`);
   - motivo do último reset;
   - tempo ligado;
   - versão do core Arduino.
2. **Tela:**
   - painel detectado e ID lido (`0x85` ou `0x00` [F14]);
   - perfil forçado (sim/não);
   - rotação;
   - frequência SPI;
   - botão "Teste de cores": vermelho, verde, azul, branco e preto, com legenda (RF-01).
3. **Toque:** calibração presente, botões "Recalibrar" e "Teste de precisão" (20 alvos de 40×40 px →
   acertos/20, M-12).
4. **SD:** tipo, capacidade, espaço livre, frequência.
5. **Heap:** valores atuais e a tabela de sondas H0–H6.
6. **Tempos:** boot, abertura, virada (último, p95, máximo) e a divisão layout/desenho/envio.
7. **Energia:**
   - nível de backlight;
   - estado da `PowerPolicy`;
   - mV no ADC do GPIO35, tensão estimada da célula e % (se `bateria.instalada=1`).
8. **Virada automática:**
   - N páginas (padrão 2.000), uma a cada 300 ms (parâmetro), no livro aberto;
   - ao chegar ao fim do livro, volta ao início;
   - ao terminar, mostra H5-final e a contagem de reinícios (pelo motivo de reset no boot seguinte).

---

## 17. Fontes adicionais

Consultadas em 05/12/2026, além das `[Fn]` da pesquisa.

- [A1] Esquemático do CYD original (ESP32-2432S028, V0.1, 15/07/2022), folha MCU: alimentação (P1 VIN →
  AO3401 → 5 V; USB → 1N5819W), dois AMS1117-3.3, CH340C em 3,3 V, LDR, LED RGB, CN1/P3.
  https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/OriginalDocumentation/5-Schematic/ESP32-2432S028-MCU.jpg
  — **não é o CYD2USB.**
- [A2] Idem, folha LCM (09/07/2022): XPT2046 com `/PENIRQ` → IO36 e pull-up R3 de 10 kΩ; BOOT (IO0) com
  pull-up R2 de 10 kΩ; backlight IO21 → AO3402 com pull-down R10 de 10 kΩ; amplificador SC8002B.
  https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/OriginalDocumentation/5-Schematic/ESP32-2432S028-LCM.jpg
- [A3] Espressif, ESP-IDF v6.1.1, Sleep Modes (ESP32): GPIOs RTC do `ext0`/`ext1`, modos do `ext1` no
  ESP32 (`ALL_LOW`, `ANY_HIGH`), periféricos RTC ligados com `ext0`, despertar por GPIO no *light sleep*.
  https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/sleep_modes.html
- [A4] Espressif, ESP-IDF v4.4.8, ADC (ESP32): 12 dB → 150–2.450 mV; ADC1 canal 6 = GPIO34, canal 7 =
  GPIO35. https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32/api-reference/peripherals/adc.html
- [A5] Espressif, arduino-esp32, `tools/partitions/min_spiffs.csv`.
  https://github.com/espressif/arduino-esp32/blob/master/tools/partitions/min_spiffs.csv
- [A6] SIL, OFL-FAQ 1.1-update8, itens 1.2, 1.10, 1.11, 1.20, 1.21, 2.2. https://openfontlicense.org/ofl-faq/
- [A7] Literata, `OFL.txt` (Copyright 2017 The Literata Project Authors; sem Reserved Font Name).
  https://github.com/googlefonts/literata/blob/main/OFL.txt
- [A8] Project Gutenberg, livros 11 e 55752, variantes `.epub.noimages`, `.epub.images` e `.epub3.images`
  (requisição direta): o `noimages` mantém a capa JPEG e o `<meta name="cover">`. Livro 11: 136.759 B
  (`noimages`) contra 187.953 B (`images`). https://www.gutenberg.org/ebooks/11
- [A9] PlatformIO Registry API: `platformio/native` 1.2.1 (28/05/2022); `platformio/espressif32` 9.0.0 e
  8.0.0; `lovyan03/LovyanGFX` 1.3.1 (29/11/2026), 1.3.0 e 1.2.36.
  https://api.registry.platformio.org/v3/packages/platformio/platform/native
- [A10] JLCPCB, "ESP32 Power Consumption Explained" (**secundária**): AMS1117 com corrente quiescente
  típica de ~5 mA; placas de desenvolvimento consomem mA em sono profundo. Relatos em esp32.com (troca de
  LDO). https://jlcpcb.com/blog/esp32-power-consumption-explained ; https://esp32.com/viewtopic.php?p=149047
- [A11] Elektor Labs, "ESP32 Low consumption power supply for lithium battery" (**secundária**): o
  AMS1117 precisa de ~1,2 V de margem e não serve para uma célula de lítio.
  https://www.elektormagazine.com/labs/esp32-low-consumption-power-supply-for-lithium-battery-solar-recharge
