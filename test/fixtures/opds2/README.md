# Fixtures de OPDS 2.0 (JSON)

Usadas por `test/test_opds2` (issue #45). O parser as trata como entrada hostil. Toda fixture daqui entra
na prova exaustiva: o resultado tem de ser o mesmo com pedaços de 1, 2, 3, … N bytes e com 64 cortes
aleatórios (semente fixa). O `.gitattributes` desliga a conversão de fim de linha (há bytes UTF-8 inválidos
e um arquivo cortado no meio de uma string).

## `real/` — estrutura real, textos substituídos

**Exceção à regra de `test/fixtures/README.md`:** a estrutura destes arquivos vem dos catálogos públicos,
baixados em 13/12/2026 (User-Agent `cyd-ereader/1.0`) e cortados para alguns KB: ordem das chaves, tipos,
rels, links, hrefs e `properties` ficam como vieram. Saíram itens repetidos, `images` além da primeira,
`subject` além de dois e `description` além de 100 caracteres. **Os textos foram substituídos:** toda
`description` virou texto neutro escrito para o projeto, com o mesmo número de caracteres e as mesmas tags
(`<br>`, `<p>`); títulos e autores de obras protegidas viraram inventados (também nos `title` de links e em
`properties.edition`). Ficaram só títulos e autores de obras em domínio público (Machado de Assis, Lewis
Carroll, Charles Kingsley etc.) e os nomes de seções dos catálogos.

| Arquivo | Origem | O que cobre |
|---|---|---|
| `ia_root.json` | `https://archive.org/services/opds/` | Raiz: `@context`, busca `{?query}&type=search`, `navigation` com `rel` "collection", `groups` com `self` e publicações só com PDF, áudio (`application/audiobook+json`) e amostra HTML |
| `ia_search_alice.json` | `…/opds/catalog?query=alice&type=search` | Busca: `first`/`previous`/`next`/`last`, `facets`, borrow com e sem `indirectAcquisition`, open-access em PDF, publicação sem `author` e sem `description`, `description` com `<br>` |
| `ia_search_machado.json` | `…/opds/catalog?query=machado%20de%20assis&type=search` | Acentos, áudio, PDF, borrow com `indirectAcquisition` |
| `ol_root.json` | `https://openlibrary.org/opds/` | `navigation` sem `rel`, grupo de navegação com `rel` próprio do OL, grupo de publicações com `rel` em lista, busca `{?query,language,mode,media_type,limit}`, autor como objeto com `links`, `subject` com `links`, links `alternate` com `properties` aninhadas, `publications: []` |
| `ol_publication.json` | `https://openlibrary.org/opds/books/OL37044623M` | Documento de **uma** publicação (`application/opds-publication+json`): não é feed (`Unsupported`). É nele que o OL põe o EPUB (open-access, com `indirectAcquisition` para o mesmo EPUB) |

Contagem nas respostas completas (antes do corte), com o `Opds2Parser`:

| Amostra completa | Publicações | Com EPUB/TXT direto | Por quê |
|---|---|---|---|
| IA raiz (35,9 KB) | 20 (em 2 grupos) | 0 | 10 PDF, 10 áudio; 2 navegações |
| IA eBooks (30,7 KB) | 20 | 0 | 20 borrow com `indirectAcquisition`; 3 navegações |
| IA open-access (39,6 KB) | 25 | 0 | 24 PDF, 1 só com amostra HTML |
| IA busca "alice" (47,3 KB) | 25 | 0 | 18 borrow (13 com `indirectAcquisition`), 7 PDF |
| IA busca "machado de assis" (43,3 KB) | 25 | 0 | 21 borrow (19 com `indirectAcquisition`), 3 áudio, 1 PDF |
| OL raiz (436,9 KB) | 73 (em 3 grupos) | 0 | sem link de aquisição no feed; 43 navegações (32 cabem) |
| OL busca "alice", open access (95,2 KB) | 10 | 0 | sem link de aquisição no feed |

## `spec/` — exemplos da especificação

Copiados de <https://github.com/opds-community/specs/blob/master/opds-2.0.md> (consultada em 13/12/2026).

| Arquivo | Seção |
|---|---|
| `navigation.json` | 2.1 Navigation |
| `publications.json` | 2.2 Publications (rel curto `download`) |
| `groups_navigation.json` | 2.5 Groups, navegação repetida |
| `groups_mixed.json` | 2.5 Groups, navegação e publicações |
| `composed.json` | Montado com trechos de 4 (paginação, `rel` em lista), 3 (busca `{?query,title,author}`), 2.4 (facets), 5.3 (buy, buy com `indirectAcquisition`) e 5.2 (metadata com autor-objeto, tradutor, `belongsTo`) |

## `crafted/` — casos montados para o projeto (GPL-3.0)

| Arquivo | O que testa |
|---|---|
| `acquisition_rules.json` | O que conta como download direto: open-access, acquisition, rels curtos, tipo com parâmetro e maiúsculas, `rel` em lista, `size`, variantes do Gutenberg, `indirectAcquisition` para o mesmo EPUB (aceito) ou via Adobe/LCP (recusado), borrow, sample, preview, buy, subscribe, PDF, áudio, sem tipo, `alternate`, href longo demais; `next` em `rel` de lista e busca `{&query,page}` |
| `missing_fields.json` | Feed sem `metadata` nem `links`; navegação sem título, sem href, sem tipo, em HTML, vazia; publicação sem `metadata`, sem links, com link sem href; grupos vazios |
| `unexpected_types.json` | Número/objeto/lista onde se espera string e vice-versa, `null`/booleanos/números soltos, chaves repetidas, título e nome do autor como mapa de idiomas, autores em lista mista |
| `unicode.json` | BOM UTF-8, escapes (`\"`, `\n`, `\t`, `é`), chave escapada (`title`), pares surrogate e surrogates soltos, CJK e emoji crus, bytes UTF-8 inválidos, `description` com HTML e entidades |
| `huge_strings.json` | Strings bem maiores que os tetos (título, autor, resumo, chave), hrefs de 400 B a 2 KB (descartados), valor de 4 KB numa chave ignorada. Gerado por `gen_crafted.py` |
| `deep_nesting.json` / `too_deep.json` | 32 níveis (o limite) e 33 (Corrupt, com a publicação anterior mantida). Gerados por `gen_crafted.py` |
| `truncated.json` | Cortado no meio do título da 2ª publicação: `Truncated`, a 1ª fica e a 2ª é desfeita |
| `malformed.json` | Vírgula sobrando no fim da lista: `Corrupt`, as publicações completas antes do erro ficam |

Regenerar os gerados: `python -I test/fixtures/opds2/gen_crafted.py`. Os casos de memória (100.000
publicações, strings de 8 MB) são gerados dentro de `test/test_opds2/test_main.cpp`.
