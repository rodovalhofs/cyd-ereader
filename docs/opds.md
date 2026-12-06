# Catálogos OPDS no cyd-ereader

Como o aparelho navega em catálogos OPDS, baixa livros e recebe livros pelo Wi-Fi no **modo rede**
(Fase 3, firmware 0.7.0). O desenho está no ADR-0009; este documento é o guia de uso e de limites.
Situação dos catálogos verificada em **05/12/2026**.

## 0. Usar no aparelho

1. Na biblioteca, toque em **Menu > Catálogos** (ou **Menu > Receber livros por Wi-Fi**).
2. O aparelho fecha o livro, libera a memória da leitura e liga o Wi-Fi. Se uma rede salva estiver ao
   alcance, conecta sozinho (a de melhor sinal primeiro). Senão, mostra as redes com o sinal e um cadeado
   nas protegidas: toque numa e digite a senha (o botão **Mostrar** exibe o que foi digitado). A rede só é
   salva depois de conectar. Até 3 redes ficam salvas; **Salvas > Esquecer** apaga uma.
3. **Catálogos**: toque num catálogo, navegue (**<** e **>** passam as páginas; no fim da lista, **>** pede
   a próxima página ao servidor), toque num livro para ver título, autor, formato, tamanho e resumo, e em
   **Baixar**. A barra mostra o progresso; **Cancelar** apaga o parcial. No fim, **Ler agora** abre o livro
   (o aparelho reinicia direto nele) e **Continuar** volta ao catálogo. **Buscar** abre o teclado.
4. **Rede** (no rodapé dos catálogos) mostra a rede, o endereço, o sinal e a hora, e dá acesso a
   **Receber livros por Wi-Fi**, **Trocar rede** e às redes salvas.
5. **Sair** (ou **Concluir**, no envio) desliga o Wi-Fi e reinicia o aparelho de volta à biblioteca, na
   mesma coleção, ou ao livro que estava aberto, na mesma página. Fora do modo rede o rádio fica desligado.

A hora vem do NTP ao conectar (servidor em `rede.ntp` no `/.cyd/settings.txt`, padrão `pool.ntp.org`),
sempre no horário de Brasília (`core::kTimezone`, UTC−3 fixo, o mesmo do relógio do menu de leitura). Aparece
no cabeçalho do modo rede e no do menu de leitura. O ESP-IDF guarda a hora no temporizador RTC, que
continua contando no reinício por software da saída; um corte de energia a apaga (a placa não tem RTC com
bateria). **Não verificado na placa.**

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

## 4. Receber livros pelo Wi-Fi

**Menu > Receber livros por Wi-Fi** conecta à rede e sobe um servidor na porta 80. A tela mostra
`http://<ip>/`, `http://cyd-ereader.local/` (mDNS; nem todo celular resolve `.local`) e um QR code do
endereço por IP. Abra o endereço em qualquer navegador **na mesma rede**:

- arraste arquivos `.txt` e `.epub` para a página (ou toque para escolher), escolha a coleção (ou crie uma)
  e eles são enviados um por vez, com progresso por arquivo, direto para o cartão;
- a página lista os livros que já estão na coleção e pula o que já estiver lá com o mesmo nome e tamanho;
- a página é embutida no firmware (gzip, ~4 KB), sem CDN nem internet.

Regras do aparelho (o servidor não confia no navegador):

| Regra | Detalhe |
|---|---|
| Destino | Sempre `/books[/coleção]/<nome>`; a coleção tem até 4 níveis; `..` e barras somem |
| Nome | A mesma regra do envio pela USB (`site/assets/js/lib/fatname.js`), refeita em `lib/recv/FatName` |
| Formato | Só `.txt` e `.epub` (415 nos outros) |
| Tamanho | Até 32 MB por arquivo, `Content-Length` obrigatório (411), e precisa caber no cartão com 256 KB de folga (507) |
| Nome existente | Nunca sobrescreve: ` (2)`, ` (3)`... até ` (99)` |
| Gravação | Em `<nome>.part`, em blocos de 4 KB; renomeia só com o tamanho conferido. Conexão que cai, cartão cheio ou tamanho errado apagam o parcial |
| Origem | Envio por `PUT` (outro site aberto no navegador não consegue enviar: exigiria CORS, que o aparelho não responde) e `Host` conferido (só o IP ou `cyd-ereader.local`, contra DNS rebinding) |

Pela linha de comando: `curl -T livro.epub "http://<ip>/api/upload?col=Contos&name=livro.epub"`.

API (JSON): `GET /api/info` (versão, espaço livre, limite, coleções), `GET /api/list?col=<coleção>`
(livros e subcoleções), `PUT /api/upload?col=<coleção>&name=<arquivo>` (201 com o nome gravado; erro com
`{"error":"<código>"}`: `formato`, `grande_demais`, `sem_espaco`, `escrita`, `incompleto`...).

## 5. Limites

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
~7,2 KB, parser OPDS ~0,85 KB, parser HTTP ~0,6 KB, download ~0,4 KB, lista de catálogos ~2,1 KB, pilha
de URLs ~3 KB; servidor de envio ~13 KB (3 blocos de 4 KB). Tudo alocado ao entrar no modo rede, em blocos
separados; o TLS (mbedTLS, ~40-50 KB no handshake) usa o que a leitura devolveu ao sair: livro, fonte de
leitura, ícones do tema, Workspace do EPUB (~12 KB), 2ª faixa de vídeo (19 KB) e o SD remontado com 3
arquivos abertos em vez de 5 (~9 KB).

## 6. Privacidade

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
- A senha do Wi-Fi fica na memória interna (NVS, namespace próprio `cydwifi`), nunca no cartão nem no log
  (RNF-16). O console não ecoa linhas `wifi` e apaga a linha da memória depois de usá-la.
- O servidor de envio só existe enquanto a tela "Receber livros" está aberta, só na rede local, e só grava
  em `/books`.

## 7. Console serial (testes)

| Comando | Faz |
|---|---|
| `wifi scan` | Entra no modo rede (se preciso) e lista as redes: `WIFI rede i=... rssi=... protegida=... salva=... ssid="..."` |
| `wifi status` | Estado, IP, sinal, hora, redes salvas, tela e servidor |
| `wifi join <ssid> [senha]` | Só para testes: conecta e salva se der certo. SSID com espaço entre aspas; a senha é o resto da linha. Nunca ecoada |
| `wifi forget <ssid>` | Esquece a rede salva |
| `net get <url>` | Baixa sem gravar: `NET status=... http=... bytes=... ms=... heap_antes=... big_antes=... heap_min_tls=... heap_min_global=...` |
| `opds <url> [n]` | Lê o feed e lista as n primeiras entradas (padrão 10, até 32) |
| `recv on` / `recv off` | Servidor de envio / sai do modo rede (reinicia) |

Sondas de heap (comando `heap`): `H7` ao entrar no modo rede (depois de liberar a leitura), `H7c` ao
conectar, `H8` antes do 1º TLS, `H9` com o servidor de envio no ar.

## 8. Para quem mexe no código

| Módulo | O que faz | Testes |
|---|---|---|
| `lib/net` | `Url` (análise, resolução RFC 3986, percent-encoding), `HttpResponseParser` (HTTP/1.1 em streaming, chunked, redirecionamentos, `NetError` para as mensagens do RF-27), `buildGetRequest`, `DownloadSink` (`.part` + renomeação) | `test/test_net` |
| `lib/opds` | `FeedParser` → `Page` (OPDS 1.x em streaming, tokenizador XML próprio), `FeedSink`, `OpenSearchParser`, `expandSearchTemplate` | `test/test_opds` |
| `lib/catalog` | `loadCatalogs` / `writeDefaultCatalogs` (`/.cyd/catalogs.txt`), `makeDownloadPath` (nome FAT32) | `test/test_catalog` |
| `lib/net` (`Fetch`) | Um GET completo sobre `net::Transport` (conexão, pedido, redirecionamentos, cancelamento) | `test/test_netmode` |
| `lib/netmode` | Máquina de estados do Wi-Fi (`Session`), redes salvas (`Credentials`), pilha de URLs, classificação dos erros (RF-27) | `test/test_netmode` |
| `lib/recv` | Servidor de envio: parser do pedido HTTP em streaming, rotas, `Upload` (`.part` em blocos), nomes FAT32, página embutida | `test/test_recv` |
| `lib/keyboard`, `lib/qr` | Teclado na tela (layout e edição UTF-8) e código QR (versões 1 a 6) | `test/test_keyboard`, `test/test_qr` |
| `src/app/NetMode`, `src/net`, `src/hal/WifiHal` | Telas do modo rede, transporte TCP/TLS, servidor sem bloqueio, Wi-Fi/mDNS/NTP | placa (docs internos de teste) |

A página de envio fica em `lib/recv/web/index.html`; depois de editar, rode
`python -I tools/web/embed_recv_page.py` (o teste `test_recv` falha se o `RecvPage.h` estiver
desatualizado).

As fixtures ficam em `test/fixtures/opds/` e são **todas sintéticas**: `gutenberg_like/` reproduz a
estrutura e as armadilhas dos feeds do Gutenberg (gerada por `gen_gutenberg_like.py`, com IDs, resumos e
host inventados) e `crafted/` traz os feeds hostis. Nada foi copiado de catálogos reais (os metadados
OPDS do Gutenberg não têm licença explícita, e o repositório é público).

Pontos **não verificados** que dependem da placa: consumo real de heap do Wi-Fi + TLS (sondas H7/H8,
`net get`, M-10); vazão do envio pelo Wi-Fi (meta ≥ 200 KB/s); e o comportamento de `rename` por cima de
arquivo existente (nem o download nem o envio renomeiam por cima). O FatFs do SDK do Arduino-ESP32 3.3.12
vem com `CONFIG_FATFS_API_ENCODING_UTF_8=y` (conferido no `sdkconfig` do pacote; nomes com acento ainda
precisam ser vistos no cartão).
