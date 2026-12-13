# Fixtures de OPDS (Fase 3)

Usadas por `test/test_opds` e `test/test_net`. **Todas são sintéticas, produzidas pelo projeto (GPL-3.0);
nenhuma foi baixada nem copiada de um catálogo real.** O parser as trata como entrada hostil. O
`.gitattributes` desliga a conversão de fim de linha (há cabeçalhos HTTP com CRLF, um arquivo em
ISO-8859-1 e bytes UTF-8 inválidos).

## `gutenberg_like/` — feeds sintéticos no formato do Gutenberg

**Tudo aqui é sintético; nada foi copiado do Project Gutenberg.** Os arquivos são gerados por
`gen_gutenberg_like.py` (determinístico, só biblioteca padrão; não edite à mão, altere o script e rode
`python -I test/fixtures/opds/gen_gutenberg_like.py`). IDs, resumos, contagens, tamanhos e o host
(`www.example.org`, reservado pela RFC 2606) são inventados. Títulos e autores são de obras em domínio
público. Licença: a do repositório (GPL-3.0).

Os feeds reproduzem a **estrutura** e as **armadilhas** observadas nos feeds públicos do Gutenberg em
05/12/2026 (fase 1, §5.2), sem o conteúdo deles:

| Arquivo | Armadilhas |
|---|---|
| `root.xml` | Raiz de navegação: namespaces Atom/OPDS/dcterms/opensearch, `rel="search"` para um OSD, links `self`/`start`/`alternate`, 3 entradas com miniaturas `data:` base64 de ~1,8 KB em atributo |
| `search_pt_p1.xml` | 25 entradas, links relativos `subsection`, autor só no `<content type="text">`, título com quebra de linha, acentos, `rel="next"` com `&amp;`, título do feed com espaços duplos e no fim |
| `search_pt_p2.xml` | Página 2: `first`, `previous` e `next` |
| `book_90002.xml` | Livro com 2 edições: `.epub.noimages` + Kindle; `.epub3.images`, TXT (`text/plain; charset=utf-8`), `.epub.images` e Kindle; `length`, resumo XHTML longo com `<a>` inline, `<br />` e `&amp;`; links `related` e de imagem |
| `*.headers.txt` | Cabeçalhos HTTP/1.1 com CRLF, `content-type` com `charset=UTF-8` e `content-length` exato |
| `search_pt_p2.chunked.http` | Resposta inteira em `Transfer-Encoding: chunked`: pedaços de 1, 999, 4.096 e 7 bytes (cortam caracteres UTF-8 ao meio), hex em maiúsculas e com zeros à esquerda, extensão de chunk com `;` entre aspas e trailer |

Observações de 05/12/2026 sobre o site real (documentação, não fixtures): o OSD anunciado
(`/catalog/osd-books.xml`) respondia 404; `search.opds/?query=l.pt%20<termo>` combina idioma e termo; o
download `.epub.noimages` responde 302 para `/cache/epub/<id>/pg<id>.epub`.

## `crafted/` — feeds montados para o projeto (GPL-3.0)

| Arquivo | O que testa |
|---|---|
| `calibre_nav.xml` | Feed de navegação no estilo do calibre: link sem `rel`, busca por modelo `{searchTerms}` e por OSD |
| `calibre_acq.xml` | Aquisição: `buy`/`borrow` ignorados, `open-access`, TXT × EPUB, `dc:creator`, resumo em HTML escapado, `length` inválido, entrada sem título |
| `entities_cdata.xml` | BOM, entidades (predefinidas, numéricas, `&nbsp;`, desconhecida, surrogate, `&#0;`), CDATA com `]]`, comentários e PI no meio do texto, aspas simples |
| `doctype_laughs.xml` | DOCTYPE com "billion laughs": as entidades do DTD não são expandidas |
| `latin1.xml` | `<?xml encoding="ISO-8859-1"?>` com bytes Latin-1 |
| `latin1_entities.xml` | ISO-8859-1 com entidades numéricas e `&nbsp;` (no texto e no resumo em HTML escapado) ao lado de bytes Latin-1: a entidade já é UTF-8 e não passa pela conversão |
| `long_summaries.xml` | 25 entradas com resumos de ~470 B (somados, bem mais que a arena de 6 KB) e o `next` depois delas: nenhuma entrada pode ser descartada por causa dos resumos |
| `invalid_utf8.xml` | UTF-8 declarado com bytes inválidos (cada erro vira U+FFFD) |
| `not_opds.html` | Página HTML (portal cativo): `Unsupported` |
| `opds2.json` | OPDS 2 (JSON): recusado |
| `osd_calibre.xml` | Documento OpenSearch com três `<Url>` (HTML, Atom, Atom OPDS) |
| `osd_html_first.xml` | OpenSearch com a `<Url>` HTML primeiro e um `xmlns:atom` antes do `template` na Atom OPDS (o padrão da Biblioteca Anarquista) |

Os casos maiores (atributo de 1 MB, 20.000 níveis de aninhamento, 5.000 entradas, arena esgotada, cortes em
todos os pontos de um feed) são gerados dentro de `test/test_opds/test_main.cpp`.
