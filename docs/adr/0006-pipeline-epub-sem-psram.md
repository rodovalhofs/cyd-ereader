# ADR-0006 — Pipeline de EPUB sem PSRAM: ZIP em streaming → inflate segmentado → SAX → arquivo de fluxo no SD

**Status:** Aceita como desenho (05/12/2026). A implementação fica na Fase 2. Os parâmetros numéricos são
**iniciais, a validar com medição** (M-06, M-08, spike no início da Fase 2).

## Contexto

- Não há PSRAM. O inflate em streaming precisa de uma janela de 32 KB [F42]. Num heap fragmentado, o
  maior bloco livre fica abaixo de 32 KB bem antes de a memória total acabar. Por isso o CrossPoint divide
  o anel em 4 segmentos de 8 KB, com estado de ~1 KB no uzlib contra ~11 KB no `tinfl` [F35].
- Um parser DOM (TinyXML2) exige o capítulo inteiro na memória, o que é inviável sem PSRAM [F40]. O
  CrossPoint usa expat (SAX, MIT) e guarda o layout no SD por capítulo [F34][F36].
- Decisão do usuário de 05/12/2026 (P-04): a 1.0 mostra **só a miniatura da capa** na biblioteca. Não
  há imagens no texto, que ficam para depois da 1.0.

## Decisão

1. **Leitor de ZIP próprio** (`lib/zip`): localiza o *End of Central Directory* lendo blocos a partir do
   fim e percorre o diretório central **em streaming**, sem carregá-lo inteiro [F34]. Guarda um índice
   compacto só das entradas necessárias (container, OPF, NCX/nav, itens do spine, capa) em
   `/.cyd/books/<id>/zip.idx`. Suporta os métodos *stored* (0) e *deflate* (8). Qualquer outro gera erro
   amigável.
2. **Inflate** (`lib/inflate`): uzlib (licença zlib [F43]) vendorizado, com um *wrapper* de janela de
   32 KB em **4 segmentos de 8 KB** no estilo do `InflateReader` do CrossPoint (MIT, com aviso preservado
   se houver cópia) [F35]. Limites (RNF-06): tamanho descomprimido por entrada e taxa de compressão
   máximos (parâmetros iniciais: 8 MB e 100:1). CRC-32 conferido no fim da entrada.
3. **XML** (`lib/xml`): expat (MIT [F45]) vendorizado, com **alocador limitado** que devolve
   `XML_ERROR_NO_MEMORY` em vez de travar (teto inicial de 16 KB por parser), além de profundidade máxima
   de tags. Entidades HTML nomeadas (`&nbsp;`, `&mdash;` …) vêm de uma tabela própria via
   *skipped-entity handler*. Se um documento sem DOCTYPE usar entidade não declarada, o caso entra no
   corpus do spike e o tratamento é decidido lá **(risco aberto)**.
4. **Conversão capítulo → arquivo de fluxo** (`lib/epub`, `XhtmlToFlow`): na primeira abertura de cada
   capítulo, `inflate → SAX → FlowWriter` grava `/.cyd/books/<id>/flow/<flowVer>/chNNNN.flw`. O formato
   é UTF-8 com marcadores de controle:
   - `0x1E <tipo>`: início de bloco (P, H1–H6, BLOCKQUOTE, LI, HR, IMAGEM);
   - `0x1F <bits>`: estilo atual (negrito/itálico), zerado a cada bloco;
   - cabeçalho com *magic* `CYDF`, `flowVersion` e tamanho.
   O `EpubFlow` implementa `flow::FlowSource` (ADR-0005) sobre esse arquivo. Daí em diante, o capítulo
   nunca mais passa por inflate ou XML.
5. **Mapa de páginas** opcional, por `layoutKey` (hash de fonte, tamanho, margens, entrelinha,
   justificação, hifenização, dimensões e versão do motor), em `pages/<layoutKey>/chNNNN.pgm`: lista de
   inícios de página. É só uma aceleração (ADR-0005).
6. **Memória na preparação de capítulo:** libera a 2ª faixa de vídeo (19.200 B) enquanto converte e
   mostra "Preparando capítulo…" com a faixa restante. Orçamento na arquitetura §5.
7. **Metadados e capa (P-04):** título e autor do OPF entram no índice da biblioteca. A capa é achada
   por `<meta name="cover">` (EPUB 2) ou `properties="cover-image"` (EPUB 3), decodificada com o
   decodificador JPEG da LovyanGFX com escala 1/2 a 1/8 e gravada como miniatura RGB565 crua em
   `/.cyd/books/<id>/thumb.565`, desenhada em streaming. Capa PNG, JPEG progressivo ou ausente gera uma
   **capa sintética** com título e autor. O suporte a JPEG progressivo no decodificador **não foi
   verificado**.
8. **Imagens no texto:** não são desenhadas. Viram o bloco `IMAGEM`, exibido como "[imagem]" ou
   "[imagem: texto alternativo]".
9. **DRM:** a presença de `META-INF/encryption.xml` cifrando conteúdo gera "Livro protegido por DRM —
   não suportado" (RF-20). Uma `encryption.xml` que só ofusca **fontes** (algoritmos de ofuscação de
   fonte do IDPF e da Adobe) é ignorada, porque o aparelho não usa fontes embutidas.

## Alternativas consideradas

- **miniz/`tinfl` para tudo.** É várias vezes mais rápido [F35], mas tem estado de ~11 KB e janela
  contígua. Fica como opção para entradas pequenas se o spike mostrar que o uzlib estoura o M-06.
- **yxml** (sem alocação) [F46]. É menor, mas sem tratamento de entidades e com licença conferida só num
  espelho. Rejeitado como primeira opção.
- **Layout completo no cache** (palavras posicionadas, como no CrossPoint [F34]). Rejeitado: o cache
  dependeria da fonte, e a troca de fonte (RF-33) refaria tudo. O fluxo independe do layout, e o layout a
  partir dele é barato.
- **Converter o EPUB inteiro ao abrir.** Viola o M-06. A conversão é por capítulo, sob demanda.

## Consequências

- Primeira abertura de capítulo: inflate + SAX + escrita no SD (M-06). Nas seguintes, só o layout (M-07).
- `flowVersion` entra na posição salva. Se o formato mudar, a posição é reaproximada pelo percentual
  dentro do capítulo.
- Estimativa de percentual do livro: pelos tamanhos descomprimidos dos capítulos no `zip.idx` (RF-18).
- Spike no início da Fase 2: medir a velocidade de inflate e o pico de heap com 3 EPUBs reais antes de
  escrever o resto.
