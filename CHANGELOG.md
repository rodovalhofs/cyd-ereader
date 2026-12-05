# Changelog

Mudanças relevantes do firmware do cyd-ereader. O formato segue o [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/)
e as versões seguem o versionamento semântico. A política do projeto está em
[`docs/versionamento.md`](docs/versionamento.md). Datas em dd/mm/aaaa.

## [0.2.0] — versão atual do branch `feat/3-desempenho` (não lançada)

Fase 2a: desempenho (issue #3). Medido na placa com a bancada serial, `cyd2usb_legacy` (caminho da fase 1)
contra `cyd2usb`: **virada p95 de 2.072 ms para 26 ms** e **abertura de 1.828 ms para 57 ms**.

### Adicionado

- Console serial de diagnóstico: `bench <caminho> <n> [deslocamento]`, `benchb`, `heap`, `irq`, `sleep` e
  `help`, com saída em linhas `CHAVE k=v` (docs/teste-hardware.md §14).
- Ambiente `cyd2usb_legacy` (`CYD_PERF_LEGACY=1`) para a comparação A/B com o caminho de desempenho da fase 1.
- Atualização de firmware pela serial, sem os botões BOOT/RST (`PING`, `OTA <bytes> <md5>`, `REBOOT`), com
  o script `tools/ota/serial_ota.py`. O `flash` recusa imagens sem o OTA (`--force` ignora).
- Validação da imagem OTA nova no 1º laço completo: com o rollback do bootloader ligado no Arduino-ESP32
  3.3.12, uma imagem que trava antes disso volta à anterior no próximo reset.
- Versionamento semântico: versão única em `platformio.ini` (`[cyd] version`), `tools/version.py` (valida
  o SemVer e gera `CYD_FW_BUILD` com `+g<hash>[.dirty]`), versão + build no boot, no `PONG` e no
  diagnóstico. Também este CHANGELOG e `docs/versionamento.md`.
- Diagnóstico, página "Sistema": modo da fonte de leitura (`ram <KB>`, `sd` ou `nenhuma`).
- Comandos `irq` (nível do PENIRQ) e `sleep` (o mesmo que "Dormir"), para diagnosticar o sono pela serial.
  Antes de dormir, a serial mostra a linha `SONO irq=… toque_desperta=… ext0=… ext1=…`.

### Alterado

- A fonte de leitura é copiada inteira para a RAM (50–68 KB) e os glifos não são mais lidos do SD a cada
  desenho. Sem bloco contíguo para a cópia, a fonte é lida do SD, como antes.
- Cache de texto da página (`layout::PageText`): a página é decodificada uma vez e as 8 faixas são
  desenhadas desse cache.
- Abertura: o começo do arquivo é lido uma vez e serve ao BookId, à detecção de codificação e à 1ª janela
  do fluxo. O `last.txt` só é gravado se mudou, e só depois da 1ª página.
- Toque: com o dedo na tela, o laço consulta a cada 2 ms. A soltura é confirmada após 10 ms, e duas
  viradas por toque ficam a pelo menos 120 ms uma da outra (`reader::TapGate`/`TurnInterval`).
- Calibração do toque: começa com um toque na tela depois das instruções. Até lá, a serial (PING/OTA)
  continua sendo atendida.
- Remontagem do cartão: a fonte que já está na RAM é mantida, sem ser realocada, e só é recarregada se o
  arquivo mudou.
- Bancada: os percentis passam a cobrir todas as `n` viradas (histograma) e `n` vai até 65.535. Ao
  terminar, a bancada volta à tela e ao livro anteriores.

### Corrigido

- "Dormir" apagava a tela, mas o toque não acordava a placa: os pinos do SPI do toque (CS 33, CLK 25,
  DIN 32) flutuavam no sono profundo e podiam desligar o PENIRQ do XPT2046. Agora eles ficam retidos
  (CS alto, CLK e DIN baixos) e são soltos no boot. O firmware também espera o PENIRQ subir antes de
  decidir se o toque pode acordar a placa. **Validar na placa** (docs/teste-hardware.md §10.5).
- Leitura fora do buffer com um VLW truncado na RAM: o `VlwMetrics` passa a recusar um arquivo menor que
  24 + 28·glifos + Σ(w·h) (Corrupt), e a leitura dos glifos é limitada ao tamanho da cópia.
- A bancada sobrescrevia o progresso real e o `last.txt`. Agora não grava nada do estado de leitura.
- Os percentis da bancada cobriam só as últimas 64 viradas, embora a linha mostrasse `n=N`.
- Risco de virada dupla com a confirmação de soltura de 6 ms (ver "Alterado").
- O OTA ficava inalcançável durante a calibração bloqueante, e a espera pelo toque solto não tinha teto.
- Display em falha: a placa continua atendendo PING/OTA enquanto houver tráfego na serial, antes de
  dormir.
- OTA: o `\n` de um cabeçalho terminado em `\r\n` não vira mais o 1º byte da imagem, e o tempo de
  inatividade recomeça depois de uma tentativa de OTA.
- Fonte na RAM sem memória para as tabelas: a cópia é liberada e o firmware tenta pelo SD.
- Erro de E/S ao redesenhar a página (voltar do menu ou do diagnóstico, ou iniciar a virada automática)
  agora leva à tela de erro do cartão.

## [0.1.0] — 05/12/2026

Fase 1: arquitetura e fundação.

### Adicionado

- Tela (perfis ST7789 e ILI9341) e desenho em faixas. Toque XPT2046 com calibração na NVS e teste de
  precisão.
- microSD em FAT32 e biblioteca por pastas, com coleções (subpastas) de até 4 níveis.
- Leitura de TXT em UTF-8 e CP1252, com paginação, percentual e retomada da posição. O progresso é
  gravado com troca segura.
- Diagnóstico (sistema, tela, toque/SD, heap, tempos, energia), virada automática de 2.000 páginas e
  guarda de boot contra livro problemático.
- Energia: escurecer, apagar, dormir e acordar pelo toque ou pelo BOOT.
- Testes nativos (Unity) da lógica pura, corpus de TXT e EPUB, fontes VLW geradas por
  `tools/fontgen`, ADRs 0001–0012 e o checklist de testes na placa.
