# Catálogos OPDS no cyd-ereader

Como o aparelho navega em catálogos OPDS e baixa livros no **modo rede** (Fase 3). O desenho está no
ADR-0009; este documento é o guia de uso e de limites. Situação dos catálogos verificada em **05/12/2026**.

## 1. Catálogos suportados

O aparelho lê **OPDS 1.x (Atom/XML)**. OPDS 2 (JSON) não é suportado.

| Catálogo | Endereço | Situação em 05/12/2026 |
|---|---|---|
| Project Gutenberg — português (padrão) | `https://www.gutenberg.org/ebooks/search.opds/?query=l.pt` | Funciona. 25 livros por página, com "próxima" e "anterior" |
| Project Gutenberg — tudo (padrão) | `https://www.gutenberg.org/ebooks.opds/` | Funciona. Raiz com "Popular", "Latest" e "Random" |
| calibre no PC (Content server) | `http://<ip-do-pc>:8080/opds` | Funciona por HTTP na rede local (o único caso em que HTTP faz sentido) |
| Standard Ebooks | `https://standardebooks.org/feeds/opds` | **Não funciona:** responde 401 (só para patrocinadores) |
| Feedbooks, ManyBooks | — | **Não funcionam:** respondem 403 |

Dentro de um livro do Gutenberg, o aparelho escolhe o EPUB **sem imagens** (`.epub.noimages`): é menor e
mantém a capa (ADR-0009 §6). Se o feed não oferecer essa variante, usa `.epub.images` e, depois, qualquer
EPUB. TXT só é escolhido quando não há EPUB.

## 2. Como adicionar um catálogo

Edite o arquivo **`/.cyd/catalogs.txt`** no cartão microSD (no PC). Uma linha por catálogo:

```
Nome | URL do feed | modelo de busca (opcional)
```

Exemplo:

```
# Meus catálogos
Gutenberg — português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}
Gutenberg — tudo | https://www.gutenberg.org/ebooks.opds/ | https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}
Calibre da sala | http://192.168.0.10:8080/opds
```

Regras:

- Linhas que começam com `#` ou `;` são comentários. Linhas vazias são ignoradas.
- A URL precisa começar com `https://` ou `http://`. Use `http://` **só** para um servidor da sua rede
  (calibre). Se a URL tiver o caractere `|`, escreva `%7C` no lugar.
- O **modelo de busca** é opcional. Ele precisa conter `{searchTerms}`, que o aparelho troca pelo que
  você digitar (acentos e espaços são codificados). Sem modelo, o aparelho usa a busca que o próprio
  catálogo anunciar (OpenSearch), se houver.
- Até **12 catálogos**. Nomes com mais de 47 bytes são cortados. Linhas com mais de 511 bytes são
  ignoradas.
- Se o arquivo não existir, não puder ser lido ou não tiver nenhuma linha válida, o aparelho usa os dois
  catálogos padrão do Gutenberg. Para voltar aos padrões, apague o arquivo.

A busca do Gutenberg aceita combinar idioma e termo: `l.pt machado` traz livros de Machado de Assis em
português (verificado em 05/12/2026). O documento OpenSearch que o Gutenberg anuncia
(`/catalog/osd-books.xml`) respondia **404** nessa data, por isso os catálogos padrão já trazem o modelo.

## 3. Onde os livros são gravados

- Destino: `/books/<coleção>/<título>.epub`. A coleção padrão é **`Downloads`** (ADR-0009 §6).
- O nome é saneado para FAT32: `\ / | ` viram `-`, `:` vira ` - `, `"` vira `'`, `* ? < >` saem, pontos
  e espaços nas pontas saem e nomes reservados (`CON`, `NUL`, `COM1`...) ganham `_`. Acentos ficam.
- O caminho inteiro tem no máximo 154 bytes (o título é cortado se precisar). Se o nome já existir, o
  aparelho acrescenta ` (2)`, ` (3)`... até ` (99)`.
- O download grava primeiro `<nome>.epub.part` e só renomeia no fim, depois de conferir o tamanho. Se a
  conexão cair, se você cancelar ou se faltar espaço, o `.part` é apagado. Não há retomada.
- Redirecionamentos são seguidos (até 5), inclusive de `http://` para `https://`. De `https://` para
  `http://` não (seria rebaixar a segurança).
- Uma resposta em HTML no lugar do livro (por exemplo, a página de login de um Wi-Fi público) é recusada,
  assim como um "EPUB" que não começa como arquivo ZIP.

## 4. Limites

| Item | Limite | O que acontece ao passar |
|---|---|---|
| Entradas por página de feed | 32 (o Gutenberg manda 25) | As excedentes são contadas e descartadas; "próxima" continua funcionando |
| Textos de uma página | 6 KB no total | As entradas que não cabem são descartadas inteiras |
| Título / autor / resumo | 159 / 95 / 479 bytes | Cortados com "…", sem partir caracteres |
| Endereço de um link | 319 bytes | Link descartado (é o caso das miniaturas `data:` do Gutenberg) |
| URL guardada (redirecionamento, catálogo) | 383 bytes | Erro "endereço longo demais" |
| Aninhamento de XML | 64 níveis | Página recusada como inválida (as entradas já lidas ficam) |
| Cabeçalhos HTTP de uma resposta | 16 KB | Resposta recusada |
| Tamanho de um livro | 32 MB (padrão do download) | Download cancelado e parcial apagado |

Codificação: UTF-8; ISO-8859-1 e windows-1252 são convertidos. Bytes inválidos viram `�`. UTF-16 não é
suportado. Entidades declaradas em DTD não são expandidas.

Memória no modo rede (medida nos testes do PC; no ESP32 os ponteiros são menores): página de feed
~7,2 KB, parser OPDS ~0,85 KB, parser HTTP ~0,6 KB, download ~0,4 KB, lista de catálogos ~2,1 KB. Tudo
alocado uma vez, sem heap durante a leitura.

## 5. Privacidade

- As requisições vão **direto do aparelho para o catálogo**. Não há servidor intermediário do projeto,
  nem conta, nem cookies.
- O catálogo vê o seu IP, o User-Agent, as páginas que você abriu, os termos que você buscou e os livros
  que baixou — como em qualquer navegador.
- User-Agent: `cyd-ereader/<versão> (+https://github.com/rodovalhofs/cyd-ereader)` (`net::formatUserAgent`).
  Identifica o aplicativo e aponta para a página do projeto; **não leva e-mail nem dado pessoal**.
- Com `https://`, o conteúdo e os termos de busca vão criptografados (o certificado é conferido com o
  pacote de CAs do firmware, sem modo inseguro). Com `http://` (calibre), quem estiver na mesma rede pode
  ver o que você navega e busca. Por isso o HTTP é só para a rede de casa.
- O acesso é **interativo, de baixo volume e iniciado pelo usuário**: uma requisição por vez, só quando
  você toca em algo, sem pré-busca, varredura ou atualização em segundo plano (RNF-17). Os termos do
  Gutenberg dizem que o site é para uso humano, pedem "a proper user-agent" a aplicativos OPDS e mandam
  aplicações de alto volume usarem o banco do catálogo em vez do site. O aparelho se encaixa no primeiro
  caso; qualquer recurso futuro que faça muitas requisições sozinho deve usar o catálogo offline.
- A senha do Wi-Fi fica na memória interna (NVS), nunca no cartão nem no log (RNF-16).

## 6. Para quem mexe no código

| Módulo | O que faz | Testes |
|---|---|---|
| `lib/net` | `Url` (análise, resolução RFC 3986, percent-encoding), `HttpResponseParser` (HTTP/1.1 em streaming, chunked, redirecionamentos, `NetError` para as mensagens do RF-27), `buildGetRequest`, `DownloadSink` (`.part` + renomeação) | `test/test_net` |
| `lib/opds` | `FeedParser` → `Page` (OPDS 1.x em streaming, tokenizador XML próprio), `FeedSink`, `OpenSearchParser`, `expandSearchTemplate` | `test/test_opds` |
| `lib/catalog` | `loadCatalogs` / `writeDefaultCatalogs` (`/.cyd/catalogs.txt`), `makeDownloadPath` (nome FAT32) | `test/test_catalog` |

As fixtures ficam em `test/fixtures/opds/` e são **todas sintéticas**: `gutenberg_like/` reproduz a
estrutura e as armadilhas dos feeds do Gutenberg (gerada por `gen_gutenberg_like.py`, com IDs, resumos e
host inventados) e `crafted/` traz os feeds hostis. Nada foi copiado de catálogos reais (os metadados
OPDS do Gutenberg não têm licença explícita, e o repositório é público).

Pontos **não verificados** que dependem da placa: consumo real de heap do Wi-Fi + TLS (sonda H8, M-10);
se o FatFs do Arduino-ESP32 está com a API em UTF-8 (necessário para nomes com acento); e o
comportamento de `rename` por cima de arquivo existente (o download nunca renomeia por cima).
