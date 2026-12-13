# Fixtures de teste

Corpus pequeno e com licença limpa para os testes no PC (lógica pura, RNF-13) e para os testes na
placa (cópia para o microSD). Tamanho total: cerca de 0,55 MB.

## Origem e licença

**Todos os arquivos desta pasta foram produzidos pelo próprio projeto** e são distribuídos sob a licença
do repositório (**GPL-3.0**, arquivo `LICENSE` na raiz), exceto as amostras de catálogo baixadas em
`opds2/real/` (origem e ressalvas em `opds2/README.md`):

| Conteúdo | Origem | Licença |
|---|---|---|
| Textos em português (`txt/pt_conto_*`, capítulos dos EPUBs) | Escritos para o projeto; não são transcrição de obra de terceiros | GPL-3.0 |
| Arquivos de teste de caracteres, UTF-8 inválido, palavras longas | Gerados por script | GPL-3.0 |
| Imagens (capas PNG e JPEG) | Geradas por script (gradiente/xadrez), sem foto nem arte de terceiros | GPL-3.0 |
| EPUBs válidos e malformados | Gerados por `tools/fixtures/gen_epub_corpus.py` | GPL-3.0 |

Fora `opds2/real/`, não há nenhum arquivo baixado da internet; nada vem do Project Gutenberg.

### Por que não há trechos do Project Gutenberg

Os textos de Machado de Assis estão em domínio público no Brasil (morte em 1908; prazo de 70 anos
contados de 1º de janeiro do ano seguinte ao falecimento, Lei 9.610/1998, art. 41). O problema não é a
obra, e sim o **arquivo** do Gutenberg: ele vem com a licença e a marca "Project Gutenberg". Pela nossa
leitura da licença (interpretação, não parecer), quem redistribui o arquivo com a marca precisa manter a
licença inteira; quem tira o cabeçalho e o rodapé precisa tirar também toda menção ao Project Gutenberg.
Cortar só um trecho e manter a atribuição fica numa zona cinzenta. Para evitar a dúvida, os textos em
português daqui foram escritos para o projeto. Confira o texto atual em
<https://www.gutenberg.org/policy/license.html> antes de versionar arquivos do Gutenberg.

O corpus de **10 EPUBs reais do Gutenberg** exigido no RF-13 **não fica nesta pasta**. Ele deve ser
baixado à mão, sem automação (RNF-17, política de acesso de robôs [F56]), e versionado sem alterações,
com a licença do Gutenberg intacta dentro de cada arquivo, numa pasta própria (por exemplo,
`test/corpus-gutenberg/`, com o próprio README).

## Como regenerar

```
python -I tools/fixtures/gen_txt_corpus.py
python -I tools/fixtures/gen_epub_corpus.py
```

Os scripts usam só a biblioteca padrão do Python 3.12. São determinísticos (datas fixas, sementes
fixas) e idempotentes: rodar de novo não muda nenhum byte. O gerador de EPUB também apaga `.epub`
antigos que saíram da lista de casos. **Não edite as fixtures à mão:** altere o script e regenere.

Atenção: a saída DEFLATE depende da versão da zlib. Os SHA-256 de `epub/manifest.json` valem para o
ambiente que gerou os arquivos (Python 3.12.0, zlib 1.2.13, Windows 11). Em outra zlib, os bytes
comprimidos podem mudar, mas o conteúdo descomprimido é o mesmo. Por isso, os testes devem comparar o
conteúdo, não o hash do arquivo.

O `.gitattributes` desta pasta desliga a conversão de fim de linha. Sem isso, o Git no Windows poderia
"consertar" os arquivos CRLF/CR e o UTF-8 inválido, e os testes perderiam o sentido.

## `txt/` — TXT (Fase 1: RF-05, RF-06, RF-30, RNF-11)

| Arquivo | O que testa | Comportamento esperado |
|---|---|---|
| `pt_conto_utf8.txt` | Texto-mestre: conto original em PT-BR, UTF-8, LF, aspas e travessões tipográficos | Exibição correta |
| `pt_conto_utf8_bom.txt` | Mesmo texto com BOM UTF-8 (EF BB BF) | BOM ignorado (RF-05); conteúdo igual ao mestre |
| `pt_conto_utf8_crlf.txt` | Mesmo texto com CRLF | Igual ao mestre; nada de linhas em branco extras |
| `pt_conto_utf8_cr.txt` | Mesmo texto com CR sozinho (Mac antigo) | Igual ao mestre (ou, no mínimo, sem travar) |
| `pt_conto_cp1252.txt` | Mesmo texto transcodificado para CP1252 (byte a byte, sem perda) | Depois da conversão (RF-30 / P-05), igual ao mestre |
| `pt_conto_iso8859-1.txt` | Mesmo texto em ISO-8859-1, com a pontuação tipográfica trocada por ASCII (" ' -- ... ), que não existe nesse charset | Depois da conversão, igual ao mestre com pontuação ASCII |
| `vazio.txt` | Arquivo de 0 byte | Mensagem curta ou livro vazio; sem travar |
| `so_espacos.txt` | Só espaços, tabulações, LF, CRLF e linhas em branco | Livro "vazio" (zero ou uma página em branco); sem laço infinito na paginação |
| `utf8_invalido.txt` | Continuação solta, início sem continuação, overlong, surrogate, bytes F5/FE/FF, sequências truncadas (inclusive no fim do arquivo) | Cada erro vira U+FFFD (RF-05); o texto válido em volta continua correto |
| `utf8_invalido.esperado.txt` | Saída esperada do arquivo acima, em UTF-8 válido, pela prática recomendada do Unicode para U+FFFD ("maximal subpart", a mesma do `errors="replace"` do Python) | Oráculo do teste nativo do decodificador |
| `palavras_longas.txt` | Palavra de 5.000 caracteres, URL longa, palavras unidas por U+00A0, 200 travessões seguidos | Só corta a palavra quando ela não cabe na linha (RF-06); nenhuma linha passa da margem |
| `charset_latin1_latinA_tipografia.txt` | Todos os caracteres de U+00A0–U+00FF e U+0100–U+017F, a pontuação tipográfica do RNF-11 (– — ‘ ’ “ ” … « » e U+00AD) e frases de uso real | Todos os glifos aparecem; glifo ausente vira substituto visível (RNF-11) |

A versão CP1252 é gerada a partir do mestre com `encode("cp1252")` estrito: se alguém incluir no mestre
um caractere fora do CP1252, o gerador falha em vez de gravar uma fixture errada.

## `epub/` — EPUB (Fase 2: RNF-06, RF-13 a RF-20, meta M-11)

São 59 casos: 26 para abrir normalmente, 20 para abrir com conteúdo degradado e 13 para recusar com
mensagem amigável. A lista completa, com o que cada caso testa e o comportamento esperado no aparelho,
está em [`epub/MANIFEST.md`](epub/MANIFEST.md). A mesma tabela, com tamanho e SHA-256, está em
`epub/manifest.json`, para os testes automatizados. Em resumo:

- `v*` — EPUB 2/3 válidos e variações legítimas do ZIP: NCX × nav, capas PNG/JPEG, STORED, data
  descriptor, Zip64, comentário de 64 KB no EOCD, nomes acentuados, entradas duplicadas, ofuscação de
  fonte que não é DRM, todos os elementos do RF-14.
- `m*` — defeitos no `mimetype` que o leitor deve tolerar.
- `r*` — defeitos estruturais que levam à recusa: sem `container.xml`, OPF ausente ou quebrado, sem
  spine, ZIP truncado/vazio/corrompido/criptografado, não-ZIP, 0 byte, DRM Adobe.
- `d*` — defeitos que degradam o conteúdo: XHTML mal formado, entidades desconhecidas, codificação
  errada, capítulo vazio, capítulo de 3 MB, zip bomb de 30 MB, aninhamento de 20.000 níveis, atributo de
  64 KB, CRC errado, tamanho declarado mentiroso, método de compressão desconhecido, path traversal,
  sumário quebrado, imagens corrompidas ou com dimensão absurda.

Os casos `d08` (3 MB) e `d12` (30 MB) só ficam grandes depois de descomprimidos. No ZIP, têm cerca de
20 KB e 31 KB. Não descompacte o corpus inteiro em disco ou em memória sem limite de tamanho.

Os casos com `texto_proibido` no `manifest.json` (`v22`, `d14`) trazem um marcador que nunca deve
aparecer na tela: conteúdo de `script`/`style` e itens fora da raiz do container.
