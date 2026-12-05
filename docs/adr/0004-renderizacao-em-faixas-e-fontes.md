# ADR-0004 — Renderização em faixas de 16 bpp e fontes VLW (Literata no SD, Noto Sans na flash)

**Status:** Aceita (05/12/2026). A altura da faixa e o uso de duas faixas são **provisórios, a validar
no hardware** (M-02, M-08).

## Contexto

- Um framebuffer de 320×240 a 16 bpp ocupa 153.600 B e não cabe como bloco único. O maior bloco livre
  medido no CYD após o boot é de cerca de 80 KB [F12][F17][F18].
- Um sprite de 4 bpp com paleta (38.400 B) caberia, mas ninguém verificou se o antialiasing funciona
  nele (P-02) [F23][F78].
- Fontes VLW suportam qualquer caractere Unicode de 16 bits, são carregadas do SD e leem os bitmaps sob
  demanda. A LovyanGFX guarda cerca de 9 B de métricas por glifo [F18][F23].
- A interface precisa de uma fonte mesmo **sem cartão**, para mostrar "Insira o cartão microSD" (RF-03).
  Isso obriga a ter uma fonte na flash (P-03).
- Licenças: fontes OFL-1.1 (Literata, Noto) são livres [F74][F32]. A FAQ da OFL diz que fontes OFL
  "can be freely included alongside other software under FLOSS", porque são "aggregated with, not merged
  into" o software (FAQ 1.2). Em firmware, a fonte continua sob a OFL (FAQ 1.21). Converter ou fazer
  subset gera uma *Modified Version*, que não pode usar *Reserved Font Name* (FAQ 2.2) [A6]. A Literata
  não declara RFN [A7].

## Decisão

1. **Página desenhada em faixas** de 240 px de largura × **40 px** de altura, a 16 bpp
   (240 × 40 × 2 = **19.200 B** por faixa, cálculo). São **duas faixas** alocadas no boot (38.400 B), em
   blocos separados, usadas em pingue-pongue: a faixa A vai por DMA para a tela enquanto a B é desenhada.
   Se o heap ficar abaixo do M-08, use uma faixa só (troca configurável).
   - A página é uma **lista de linhas posicionadas** (ADR-0005). Para cada faixa, o renderizador limpa o
     sprite, desenha as linhas que cruzam a faixa (o sprite recorta os glifos na borda) e envia.
   - A faixa não precisa coincidir com as linhas. Uma linha que cruza a borda é decodificada duas vezes,
     o que custa pouco.
   - Telas de interface (biblioteca, menus) podem desenhar direto na tela. Só a página de leitura precisa
     das faixas.
2. **Fontes de leitura em VLW no microSD** (`/.cyd/fonts/`), geradas no PC a partir da **Literata**
   (OFL-1.1, sem RFN [A7]). Conjunto de glifos do RNF-11: ASCII imprimível (95) + U+00A0–U+00FF (96) +
   U+0100–U+017F (128) + 7 sinais tipográficos = **326 glifos** (cálculo). Na Fase 1: 1 tamanho regular.
   Na Fase 2: regular, itálico e negrito. Na Fase 5: 4 tamanhos e uma segunda família (RF-33).
3. **Fonte de interface embutida na flash**: **Noto Sans** (OFL-1.1) [F74], em VLW, como array `const`,
   carregada com `loadFont(const uint8_t*)`, em 1 ou 2 tamanhos. Não usa RAM para bitmaps. Também serve
   de fallback quando falta o cartão. A ausência de RFN no OFL.txt do Noto deve ser conferida antes de
   gerar o subset **(não verificado)**.
4. **Métricas próprias para o layout**: o módulo puro `font::VlwMetrics` lê o cabeçalho e a tabela de
   glifos do mesmo arquivo VLW (formato do `Smooth_font.cpp` [F19], a confirmar na implementação) e guarda
   só código e avanço (4 B/glifo × 326 ≈ 1,3 KB, cálculo). Assim, o layout roda **idêntico no PC e na
   placa** com a fonte real (ADR-0011). Glifo ausente usa o avanço do glifo substituto.
5. **Gerador de fontes** em `tools/fontgen/` (Python + freetype-py), com a lista de glifos e o tamanho
   em arquivo de configuração. Os VLW gerados e o `OFL.txt` ficam versionados em `data/fonts/`.
6. **P-03, compatibilidade com a GPL (interpretação, não parecer jurídico):** a fonte embutida é um
   trabalho agregado. Ela continua sob a OFL (FAQ 1.2 e 1.21 [A6]) e o código continua sob a GPL-3.0.
   Obrigações: manter aviso de copyright e texto da OFL no repositório (`data/fonts/OFL.txt`,
   `THIRD_PARTY_NOTICES.md`) e na tela "Sobre" (RF-45); não usar RFN. As fontes de leitura ficam como
   arquivos separados no SD, o que reduz ainda mais o risco.

## Alternativas consideradas

- **Sprite de página a 4 bpp com paleta (38.400 B).** Rejeitado. Ocupa o mesmo que duas faixas, depende
  de um antialiasing não verificado (P-02) e exige um bloco contíguo maior. Isso fecha a P-02: não é
  preciso testar o 4 bpp.
- **Sprite de 8 bpp da tela inteira (76.800 B).** No limite do heap [F18] e inviável com Wi-Fi.
- **TrueType em tempo real (OpenFontRender/FreeType) [F31].** Custo de RAM e CPU alto demais sem PSRAM.
- **Fonte de leitura embutida na flash.** Seria mais rápida, mas dificulta trocar fonte e tamanho.
  **Plano B** se a leitura de glifos do SD estourar o M-02 (ver consequências).

## Consequências

- Risco principal: ler os bitmaps de glifo do SD a cada página pode dominar o tempo de virada. O
  diagnóstico mede separadamente os tempos de layout, desenho e envio (RF-11). Se o M-02 falhar, aplique
  nesta ordem: (a) cache de bitmaps dos glifos mais frequentes na RAM; (b) fonte de leitura padrão
  copiada para a flash.
- Não há kerning: o VLW não traz kerning. Aceito para a 1.0.
- O orçamento de RAM do modo leitura reserva 38.400 B para as faixas (arquitetura §5).
