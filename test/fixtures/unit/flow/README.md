# Fixtures de fluxo (test_flow)

Geradas por `python -I gen_flow_fixtures.py` (texto original do projeto, GPL-3.0; determinístico).

| Arquivo | Conteúdo |
|---|---|
| `gutenberg-estilo.txt` | Linhas de até 70 colunas, parágrafos separados por linha em branco (modo `BlankLineSeparated`) |
| `um-paragrafo-por-linha.txt` | Parágrafos longos, um por linha, sem linha em branco (modo `LinePerParagraph`) |
| `sem-quebras-20k.txt` | ~20 KB sem nenhum `\n`, palavras e multibyte UTF-8 (corte forçado a cada 4.096 B) |
