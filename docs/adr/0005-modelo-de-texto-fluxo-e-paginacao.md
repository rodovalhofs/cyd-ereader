# ADR-0005 — Modelo de texto: fluxo com posições por deslocamento, quebra gulosa e página como janela de linhas

**Status:** Aceita (05/12/2026). Afeta a Fase 1 (TXT) e a Fase 2 (EPUB).

## Contexto

- TXT e EPUB devem compartilhar o mesmo motor de layout e paginação. Não dá para paginar o livro inteiro
  ao abrir: o M-05 pede ≤ 1,5 s até a página salva num TXT de até 10 MB.
- A posição precisa sobreviver a uma repaginação, como uma troca de fonte (RF-18, RF-33). Avançar 10
  páginas e voltar 10 deve mostrar a mesma primeira linha (RF-07).
- Decisões do usuário de 05/12/2026: um TXT em CP1252 é convertido **também no aparelho** (P-05).
- TXT reais vêm em dois estilos. Um quebra as linhas a cada ~70 colunas e separa parágrafos com linha em
  branco (caso do Gutenberg). O outro usa uma linha por parágrafo **(interpretação)**.

## Decisão

1. **Fluxo (`flow::FlowSource`)**: um livro é lido como uma sequência de **blocos** (parágrafo, título
   etc.) de code points. Cada code point tem um **deslocamento** (`Offset`, `uint32_t`) estável no arquivo
   de origem.
   - **TXT:** o próprio arquivo é o fluxo. O deslocamento é o byte no arquivo.
   - **EPUB:** cada capítulo é convertido uma vez num **arquivo de fluxo** (ADR-0006). O deslocamento é o
     byte nesse arquivo, e a posição é `(capítulo, deslocamento)`.
2. **Posição = deslocamento do início da página**, nunca o número da página. O percentual é
   deslocamento ÷ tamanho (RF-10).
3. **Quebra de linha gulosa** (*first-fit*), com hifenização e justificação opcionais. Ela não tem
   memória: a linha que começa num deslocamento depende só do texto dali em diante e de a linha abrir ou
   não o bloco (recuo). Por isso, **os inícios de linha são globais**: partindo do início do bloco, todos
   os caminhos produzem as mesmas linhas.
4. **Página = janela de linhas** que cabem na altura útil:
   - **Avançar:** a próxima página começa na linha seguinte à última exibida.
   - **Voltar:** usa o **histórico da sessão**, um anel com os inícios das páginas vistas. Sem histórico
     (por exemplo, depois de retomar no meio do livro), recua até o início do bloco anterior, refaz as
     linhas até o início atual `e` e escolhe o início `s` mais cedo cujas linhas `[s, e)` caibam. A página
     anterior é exibida como `[s, e)`, mesmo que sobre espaço no rodapé. A continuidade é exata (RF-07).
   - **Abrir em `pos`:** volta ao início do bloco, gera as linhas até a que contém `pos` e começa a página
     nela. Depois de mudar fonte ou margens, a página começa na linha que contém o trecho salvo (RF-33).
5. **Limite de bloco no TXT:** um bloco termina no fim de parágrafo **ou** num **corte forçado** no
   primeiro espaço depois de cada múltiplo absoluto de 4.096 bytes. Assim, um arquivo sem quebras não obriga
   a varrer megabytes para trás, e a busca do início de bloco fica limitada a ~8 KB. Como os múltiplos são
   absolutos, o corte é determinístico.
6. **Modo de parágrafo do TXT**, detectado numa amostra no início do arquivo e guardado com o livro:
   - `SeparadoPorLinhaEmBranco`: quebra simples vira espaço; linha em branco encerra o parágrafo.
   - `LinhaPorParagrafo`: cada `\n` encerra o parágrafo.
   - Regra: se a maioria das linhas não vazias da amostra for curta (≤ 80 colunas) e houver linhas em
     branco, use o primeiro modo; senão, o segundo. O limiar é um parâmetro inicial, a ajustar com o
     corpus.
7. **Codificação do TXT** (P-05), detectada numa amostra de até 16 KB do início e guardada com o livro:
   - Se houver BOM UTF-8, é UTF-8, e o BOM é ignorado.
   - Se não houver nenhuma sequência UTF-8 inválida (ASCII puro incluído), é UTF-8.
   - Se houver sequências inválidas, decide a **proporção**: é UTF-8 se as sequências multibyte válidas
     forem pelo menos 1/4 das inválidas (`válidas × 4 ≥ inválidas`, isto é, ao menos 1/5 das sequências
     não-ASCII são válidas), e cada byte inválido vira U+FFFD (RF-05). Senão, é **CP1252**, transcodificado
     para Unicode na leitura, byte a byte. Os bytes 0xA0–0xFF coincidem com o ISO-8859-1, que fica coberto
     **(interpretação: o ISO-8859-1 difere só em 0x80–0x9F, onde tem controles C1)**.
   - *Revisão de 05/12/2026 (revisão de código da Fase 1):* a regra anterior ("qualquer sequência
     multibyte válida → UTF-8") errava em CP1252 real: uma maiúscula acentuada colada a uma pontuação
     tipográfica forma um par UTF-8 válido por acaso ("IRMÃ”" = C3 94, "CAFÉ”" = C9 94), e um único par
     desses decidia o arquivo inteiro. A proporção 1:4, e não 1:1, mantém como UTF-8 um arquivo UTF-8 muito
     estragado (o fixture `utf8_invalido.txt`, feito só de defeitos, tem ~30% de sequências válidas); em
     CP1252 real os pares acidentais são raros diante das letras acentuadas soltas. O limiar é um parâmetro
     inicial, a ajustar com o corpus. Livros já abertos guardam a codificação no `meta.txt` e não mudam.
   - No CP1252, o deslocamento continua sendo o byte do arquivo (1 byte por caractere). Nada muda no
     modelo de posição.

## Alternativas consideradas

- **Paginar o livro inteiro ao abrir e guardar os números de página.** Viola o M-05 em TXT grande e se
  perde a cada mudança de fonte.
- **Quebra ótima (Knuth-Plass).** Dá justificação melhor, mas a linha passa a depender do parágrafo
  inteiro, o que quebra o recuo barato e a retomada no meio do parágrafo. Pode ser reavaliada na Fase 5
  apenas *dentro* de um parágrafo já carregado.
- **Converter CP1252 só no PC** (proposta anterior da P-05). Rejeitada pelo usuário: o aparelho também
  converte.
- **Tratar todo `\n` do TXT como parágrafo.** Deixaria os TXT do Gutenberg em "escada" de linhas curtas.

## Consequências

- O motor de layout não sabe se a origem é TXT ou EPUB. A Fase 2 só acrescenta uma nova implementação de
  `FlowSource`.
- O cache de paginação da Fase 2 é só uma aceleração: a lista de inícios de página por `layoutKey`. A
  ausência ou a corrupção do cache nunca muda o que é exibido.
- No modo `SeparadoPorLinhaEmBranco`, a busca do início de bloco procura `\n\n` (ou `\r\n\r\n`) ou o corte
  forçado.
- Testes nativos obrigatórios: determinismo (avançar N e voltar N), retomada, os dois modos de parágrafo,
  CP1252 × UTF-8 × misto, corte forçado.

## Pendências

- **Fase 2 — corte forçado em texto sem nenhum espaço.** O corte do item 5 cai no primeiro espaço/quebra
  depois de cada múltiplo de 4.096 bytes. Um TXT sem nenhum espaço nem quebra (ex.: um bloco base64 ou um
  texto CJK sem espaços) não tem corte: o bloco vai até o fim do arquivo, e `blockStartAtOrBefore` volta
  ao começo, varrendo o arquivo inteiro. Registrado na revisão de código da Fase 1 (05/12/2026); não
  tratado na Fase 1. Caminho provável: cortar também no próprio múltiplo de 4.096 quando não houver espaço
  em uma janela limitada, tomando o cuidado de não partir um code point UTF-8.
