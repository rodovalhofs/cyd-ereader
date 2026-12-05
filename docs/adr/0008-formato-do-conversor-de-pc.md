# ADR-0008 — Saída do conversor de PC: EPUB otimizado e TXT UTF-8, sem formato próprio

**Status:** Aceita (05/12/2026). A implementação fica na Fase 4.

## Contexto

- O aparelho precisa abrir EPUB baixado por OPDS de qualquer jeito (RF-13, RF-25). Um formato próprio
  pré-paginado seria um segundo caminho de leitura, a manter em paralelo.
- O cache de layout depende de fonte, tamanho e margens (ADR-0005/0006). Pré-paginar no PC ficaria
  inválido a cada mudança de preferência.
- P-04: a 1.0 mostra só capas, sem imagens no texto. P-05: o TXT em CP1252 é convertido no aparelho
  **e** no PC.

## Decisão

1. **Ferramenta em Python 3** (multiplataforma; já instalado no ambiente de desenvolvimento), na pasta
   `tools/converter/`, com linha de comando, processamento em lote e testes com `pytest` (RNF-18).
2. **EPUB de entrada → EPUB otimizado** (EPUB 2 ou 3, mantendo a versão de origem):
   - XHTML em UTF-8; remove scripts, fontes embutidas e CSS não suportado (RF-30);
   - **remove as imagens do texto** e mantém a **capa**, reduzida e recodificada como **JPEG baseline**,
     legível pelo decodificador do aparelho (ADR-0006);
   - hífen suave (U+00AD) em português, opcional (Pyphen + `hyph_pt_BR`) [F48];
   - mantém OPF, spine e NCX/nav, corrigindo os erros comuns que o aparelho rejeitaria.
3. **TXT de entrada → TXT UTF-8** sem BOM, com quebras de linha normalizadas para `\n`. Também converte
   CP1252 e ISO-8859-1 (P-05; o aparelho sabe ler os dois, mas o PC faz a normalização definitiva).
4. **Gravação:** em `/books/<subpasta de origem>/`, preservando as subpastas como coleções (P-06), com
   verificação por hash e sem duplicar arquivos ao rodar de novo (RF-31).
5. **Não gera** cache, índice nem miniatura do aparelho. O aparelho gera tudo na primeira vez, e assim o
   formato interno de `/.cyd/` continua privado do firmware.

## Alternativas consideradas

- **Formato próprio pré-paginado.** Rejeitado: segundo leitor para manter, invalidado por qualquer
  preferência e sem ganho real depois do cache por capítulo (ADR-0006).
- **Gerar o arquivo de fluxo (`.flw`) no PC.** Pouparia a primeira conversão no aparelho, mas acoplaria
  a ferramenta ao formato interno. Fica como otimização pós-1.0, se o M-06 for ruim.

## Consequências

- Um só caminho de leitura no firmware. O conversor é "apenas" um EPUB *linter* e *slimmer*.
- Livros convertidos e baixados se comportam igual, e a mesma suíte de testes de EPUB cobre os dois.
