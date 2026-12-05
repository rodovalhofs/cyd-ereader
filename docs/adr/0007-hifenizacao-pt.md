# ADR-0007 — Hifenização em português: Liang no aparelho, com padrões hyph-pt compilados

**Status:** Aceita (05/12/2026). A implementação fica na Fase 2. Na Fase 1, o layout recebe um
`Hyphenator` nulo.

## Contexto

- O RF-15 exige justificação com hifenização em português e respeito ao hífen suave (U+00AD), com mínimo
  de 2 letras antes e 3 depois [F37].
- Os padrões `hyph-pt.tex` (BSD-3, 5.487 B de texto) compilados em trie ocupam cerca de 1 KB (typst/hypher:
  1.065 B; CrossPoint: 1.061 B) [F37][F38][F47].
- EPUBs baixados por OPDS não passam pelo conversor de PC. Por isso, a hifenização no aparelho é
  obrigatória [pesquisa §4].

## Decisão

1. Algoritmo de **Liang** em `lib/hyph`, código próprio e testável no PC.
2. Os padrões vêm de `hyph-pt.tex` (hyph-utf8, BSD-3) [F37]. O script `tools/hyphgen/` os compila num
   trie serializado como array `const` na flash (~1 KB), com os créditos BSD-3 em
   `THIRD_PARTY_NOTICES.md`.
3. Regras na hora de quebrar uma palavra:
   - se a palavra tiver U+00AD, só esses pontos valem, e os padrões são ignorados;
   - senão, os padrões de Liang, com `lefthyphenmin = 2` e `righthyphenmin = 3` [F37];
   - palavras com hífen explícito quebram depois do hífen, sem inserir outro;
   - o idioma vem do `dc:language` do OPF. Se não for `pt*`, não hifeniza. Padrões de inglês ficam para
     depois: o trie em inglês tem 26.943 B [F38].
4. A lista de palavras de teste fica em `test/fixtures/hyph-pt.txt`, gerada a partir dos próprios padrões
   e revisada à mão. O arquivo de teste do CrossPoint é usado só como referência se a licença permitir
   [F38].

## Alternativas consideradas

- **Só U+00AD inserido pelo conversor de PC.** Não cobre EPUB do OPDS.
- **Copiar o trie gerado pelo CrossPoint (MIT + BSD-3) [F38].** Possível, mas gerar a partir do `.tex`
  dá rastreabilidade e permite atualizar os padrões.
- **Dicionário LibreOffice `hyph_pt_BR` (LGPL/MPL) [F48].** É 10 vezes maior e só faz sentido no PC.

## Consequências

- Custo de RAM praticamente nulo: o trie fica na flash, e a palavra em análise usa um buffer pequeno.
- O conversor de PC pode inserir U+00AD com Pyphen (ADR-0008). O aparelho respeita, e o resultado fica
  igual nos dois caminhos.
