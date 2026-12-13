# Catálogos OPDS no cyd-ereader

Como o aparelho navega em catálogos OPDS, baixa livros e recebe livros pelo Wi-Fi na **Rede**, o segundo
firmware da placa (Fase 3, 0.7.0). O desenho está no ADR-0009; este documento é o guia de uso e de limites.
Situação dos catálogos verificada em **13/12/2026**.

## 0. Usar no aparelho

1. Na biblioteca, toque em **Menu > Livros por Wi-Fi**.
2. O Leitor guarda onde você estava, mostra "Abrindo a Rede..." e reinicia na **Rede** (o firmware do
   `app1`, sem o leitor de livros, com a memória toda para o Wi-Fi e o TLS), que liga o Wi-Fi. Se a Rede
   faltar ou estiver danificada, o Leitor avisa e continua na biblioteca. Se uma rede salva estiver ao
   alcance, conecta sozinho (a de melhor sinal primeiro); se nenhuma salva aparecer, busca mais duas vezes
   antes de desistir (a primeira busca depois de ligar o rádio às vezes não a vê). Senão, mostra as redes com
   o sinal e um cadeado nas protegidas: toque numa e digite a senha (o botão **Mostrar** exibe o que foi
   digitado). A rede só é salva depois de conectar. Até 3 redes ficam salvas; **Salvas > Esquecer** apaga
   uma. Conectado, o painel **Wi-Fi** mostra a rede, o endereço, o sinal e a hora, com **Catálogos**,
   **Receber livros por Wi-Fi** e **Trocar rede**.
3. **Catálogos**: toque num catálogo, navegue (**<** e **>** passam as páginas; no fim da lista, **>** pede
   a próxima página ao servidor), toque num livro para ver título, autor, formato, tamanho e resumo, e em
   **Baixar**. A barra mostra o progresso; **Cancelar** apaga o parcial. No fim, **Ler agora** abre o livro
   (o aparelho reinicia direto nele) e **Continuar** volta ao catálogo. **Buscar** (no canto direito do rodapé, dentro de qualquer catálogo que tenha busca) abre o teclado.
4. **Rede** (no rodapé dos catálogos) mostra a rede, o endereço, o sinal e a hora, e dá acesso a
   **Receber livros por Wi-Fi**, **Trocar rede** e às redes salvas.
5. **Sair** (ou **Concluir**, no envio) desliga o Wi-Fi e reinicia no Leitor, na mesma coleção, ou no
   livro que estava aberto, na mesma página. O Leitor não tem código de rede: o rádio só liga na Rede.
   Qualquer reinício, falta de energia, sono ou travamento na Rede também volta ao Leitor (a Rede devolve a
   partição de boot ao Leitor logo que inicia).

A hora vem do NTP ao conectar (servidor em `rede.ntp` no `/.cyd/settings.txt`, padrão `pool.ntp.org`),
sempre no horário de Brasília (`core::kTimezone`, UTC−3 fixo), e aparece só no cabeçalho da Rede. O Leitor
não mostra hora: a placa a perde sem energia e ela desvia durante o sono. Depois que o NTP acerta a hora, o
HTTPS também confere as datas do certificado do servidor (vencido ou ainda não válido é recusado); antes
disso, sem hora certa, confere só a cadeia de CAs.

## 1. Catálogos suportados

O aparelho lê **OPDS 1.x (Atom/XML)** e **OPDS 2 (JSON)**; o formato vem do `Content-Type` ou do primeiro caractere
da resposta. Os dois chegam ao mesmo modelo e à mesma tela. No OPDS 2, só entram os livros com aquisição
direta em EPUB ou TXT; se a página só tem empréstimo, PDF ou áudio, a tela diz quantos ficaram de fora.

**Padrões** (o `/.cyd/catalogs.txt` que o aparelho grava; nome na lista entre aspas):

| Catálogo | Endereço | Situação |
|---|---|---|
| Project Gutenberg em português ("Gutenberg português") | `https://www.gutenberg.org/ebooks/search.opds/?query=l.pt` | Funciona (05/12/2026). 25 livros por página, com "próxima" e "anterior" |
| Project Gutenberg completo ("Gutenberg completo") | `https://www.gutenberg.org/ebooks.opds/` | Funciona (05/12/2026). Raiz com "Popular", "Latest" e "Random" |
| textos.info, em espanhol ("Livros em espanhol") | `https://www.textos.info/catalogo.atom` | Funciona, com busca (05/12/2026). Servidor na Espanha: o EPUB é gerado na hora e chega devagar |
| Ebooks libres et gratuits, em francês ("Livros em francês") | `https://www.ebooksgratuits.com/opds/` | Funciona, com busca (05/12/2026) |
| Ebooks-BNR, em francês ("Ebooks-BNR") | `https://www.ebooks-bnr.com/opds/index.php` | Funciona, com busca (13/12/2026). A busca anunciada pelo próprio feed (`feed.php?page=8`) cai numa página HTML; por isso a linha traz o modelo `index.php?page=9&query={searchTerms}` |

**Testados, para acrescentar à mão** (copie a linha para o `/.cyd/catalogs.txt`; verificados em 13/12/2026):

```
Biblioteca Anarquista | https://pt.anarchistlibraries.net/opds | https://pt.anarchistlibraries.net/opds/search?query={searchTerms}
Anarquista (espanhol) | https://es.anarchistlibraries.net/opds | https://es.anarchistlibraries.net/opds/search?query={searchTerms}
Unglue.it | https://unglue.it/api/opds/
Gutenberg OPDS 2 (teste) | https://opds-test.pglaf.org/opds/ | https://opds-test.pglaf.org/opds/search?query={searchTerms}
Calibre | http://<ip-do-pc>:8080/opds
```

- **Biblioteca Anarquista** (em português e em espanhol): funciona, com busca e EPUB. O documento OpenSearch
  dela lista primeiro uma busca em HTML; o aparelho escolhe a Atom/OPDS (com o modelo na linha, nem precisa).
- **Unglue.it** (livros de acesso aberto, em inglês): funciona, sem busca, mas é lento: de 3 a 11 s por página.
- **Gutenberg OPDS 2 (teste)**: servidor OPDS 2 (JSON) do Project Gutenberg, ainda marcado como teste; funciona,
  com busca e EPUB. Por ser de teste, não entra no padrão.
- **calibre no PC** (Content server): funciona por HTTP na rede local (o único caso em que HTTP faz sentido).

**Não funcionam** (05/12/2026):

| Catálogo | Endereço | Motivo |
|---|---|---|
| Standard Ebooks | `https://standardebooks.org/feeds/opds` | Responde 401 (só para patrocinadores) |
| Feedbooks | — | Responde 403 |
| ManyBooks | `https://manybooks.net/opds` | Navegar funciona, mas os resultados da busca apontam para páginas HTML, que o aparelho não abre |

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
Gutenberg português | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt | https://www.gutenberg.org/ebooks/search.opds/?query=l.pt%20{searchTerms}
Gutenberg completo | https://www.gutenberg.org/ebooks.opds/ | https://www.gutenberg.org/ebooks/search.opds/?query={searchTerms}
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
- Se o arquivo não existir, não puder ser lido ou não tiver nenhuma linha válida, o aparelho usa os cinco
  catálogos padrão. Para voltar aos padrões, apague o arquivo. Um arquivo padrão antigo (o da 1.0.0-rc.1 ou
  o da 1.0.0) que nunca foi editado é trocado sozinho pelo atual; um arquivo editado fica como está.
- Nomes com mais de uns 20 caracteres aparecem cortados na lista.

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
  conexão cair, se você cancelar ou se faltar espaço, o `.part` é apagado. Não há retomada. Um `.part`
  que sobrou de uma queda de energia é apagado na próxima vez que a Rede abre (só arquivos `.part` dentro
  de `/books`, até 4 níveis de coleção).
- O livro precisa caber no cartão com **256 KB de folga** (a mesma do envio pelo Wi-Fi).
- Sem `Content-Length` nem `chunked`, o fim da resposta é o servidor fechar a conexão; aí o EPUB só é
  aceito se terminar com o fim de um arquivo ZIP (a conexão que cai no meio não vira livro cortado).
- Redirecionamentos são seguidos (até 5), inclusive de `http://` para `https://`. De `https://` para
  `http://` não (seria rebaixar a segurança). Pelo mesmo motivo, um link `http://` dentro de um catálogo
  `https://` (página seguinte, navegação, busca, download) é aberto como `https://` no mesmo servidor, na
  porta padrão.
- Uma resposta em HTML no lugar do livro (por exemplo, a página de login de um Wi-Fi público) é recusada,
  assim como um "EPUB" que não começa como arquivo ZIP.

## 4. Receber livros pelo Wi-Fi

**Menu > Livros por Wi-Fi > Receber livros por Wi-Fi** conecta à rede e sobe um servidor na porta 80. A tela mostra
`http://<ip>/?k=<código>`, `http://cyd-ereader.local/?k=<código>` (mDNS; nem todo celular resolve `.local`)
e um QR code do endereço por IP. O **código** tem 4 dígitos e muda cada vez que a tela abre: sem ele, o
aparelho recusa listar e gravar (403), e outra pessoa na mesma rede não manda nem vê nada. Abra o endereço
inteiro (ou leia o QR) em qualquer navegador **na mesma rede**; se abrir sem o código, a página pergunta:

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
| Código | Parâmetro `k` com o código da tela em toda chamada a `/api/*` (403 `codigo` sem ele). São só 4 dígitos: protege contra o vizinho curioso, não contra alguém determinado na mesma rede (por isso o servidor só existe com a tela aberta) |
| Conexões | Uma por vez. Uma conexão que não manda nada em 2 s, ou não termina o cabeçalho em 5 s, é fechada (o navegador abre conexões de reserva que nunca usam); no corpo, 15 s sem dados |

Pela linha de comando: `curl -T livro.epub "http://<ip>/api/upload?k=<código>&col=Contos&name=livro.epub"`.

API (JSON; todas com `k=<código>`):

- `GET /api/info?k=<código>`: versão, espaço livre, limite, coleções;
- `GET /api/list?k=<código>&col=<coleção>`: livros e subcoleções;
- `PUT /api/upload?k=<código>&col=<coleção>&name=<arquivo>`: 201 com o nome gravado.

Erros: `{"error":"<código do erro>"}`, com `codigo`, `formato`, `grande_demais`, `sem_espaco`, `escrita`, `incompleto`,
`colecao_invalida`... Sem `col`, vale a raiz `/books`; uma `col` inválida é recusada (400), não cai na
raiz. Numa recusa com o arquivo ainda chegando, o aparelho responde e descarta o resto por até 2 s (ou
64 KB) antes de fechar, para o navegador conseguir ler o erro.

## 5. Limites

| Item | Limite | O que acontece ao passar |
|---|---|---|
| Entradas por página de feed | 32 (o Gutenberg manda 25) | As excedentes são contadas e descartadas; "próxima" continua funcionando |
| Textos de uma página | 6 KB no total | O resumo só usa o que sobra depois de reservar o essencial (título, autor, links) das entradas seguintes: é cortado com "…" ou fica de fora, e a entrada continua na página. Só uma página com títulos e links enormes ainda descarta entradas inteiras |
| Título / autor / resumo | 159 / 95 / 479 bytes | Cortados com "…", sem partir caracteres |
| Endereço de um link | 319 bytes | Link descartado (é o caso das miniaturas `data:` do Gutenberg) |
| URL guardada (redirecionamento, catálogo) | 383 bytes | Erro "endereço longo demais" |
| Aninhamento de XML | 64 níveis | Página recusada como inválida (as entradas já lidas ficam) |
| Cabeçalhos HTTP de uma resposta | 16 KB | Resposta recusada |
| Tamanho de um livro | 32 MB (padrão do download) | Download cancelado e parcial apagado |
| Corpo de um feed ou documento OpenSearch | 1 MB | A leitura para e fica o que já foi lido |

Codificação: UTF-8; ISO-8859-1 e windows-1252 são convertidos. Bytes inválidos viram `�`. UTF-16 não é
suportado. Entidades declaradas em DTD não são expandidas.

Memória na Rede (medida nos testes do PC; no ESP32 os ponteiros são menores): página de feed ~7,2 KB,
parser OPDS ~0,85 KB, parser HTTP ~0,6 KB, download ~0,4 KB, lista de catálogos ~2,1 KB, pilha de URLs
~3 KB; servidor de envio ~13 KB (3 blocos de 4 KB). Tudo alocado ao abrir a Rede, em blocos separados. O
TLS (mbedTLS, ~40-50 KB no handshake) tem o heap de um firmware sem leitor: sem livro, fonte de leitura nem
Workspace do EPUB; a Rede ainda solta os ícones do tema e a 2ª faixa de vídeo (19 KB) e monta o SD com 3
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

Os comandos de rede rodam na Rede; no Leitor eles respondem `ERRO comando da Rede`. `PING` mostra o firmware
em execução (`PONG cyd-ereader <versão> app=leitor|rede slot=app0|app1 outro=...`) e `APP rede` / `APP leitor`
troca de firmware (`tools/ota/serial_ota.py --port <PORTA> app rede` faz o mesmo e espera o outro responder).

| Comando | Faz |
|---|---|
| `wifi scan` | Lista as redes: `WIFI rede i=... rssi=... protegida=... salva=... ssid="..."` |
| `wifi status` | Estado, IP, sinal, hora, redes salvas, tela e servidor |
| `wifi join <ssid> [senha]` | Só para testes: conecta e salva se der certo. SSID com espaço entre aspas; a senha é o resto da linha. Nunca ecoada |
| `wifi forget <ssid>` | Esquece a rede salva |
| `net get <url>` | Baixa sem gravar: `NET status=... http=... bytes=... ms=... heap_antes=... big_antes=... heap_min_tls=... heap_min_global=... tls_erro=... pilha_min=...` (`pilha_min`: o menor espaço livre que a pilha do laço já teve, em bytes) |
| `opds <url> [n]` | Lê o feed e lista as n primeiras entradas (padrão 10, até 32) |
| `recv on` / `recv off` | Servidor de envio (`RECV ok url=http://<ip>/?k=<código>`) / volta ao Leitor (reinicia) |
| `hora [<epoch>]` | Mostra (`HORA ok valida=... agora=HH:MM epoch=... ntp=0|1`; `ntp=1`: hora do NTP, o TLS confere as datas do certificado) ou acerta a hora do sistema |

Sondas de heap (comando `heap`, na Rede): `H0` no boot, `H7` com a Rede pronta (Wi-Fi ainda desligado),
`H7c` ao conectar, `H8` antes do 1º TLS, `H9` com o servidor de envio no ar. A linha `HEAP agora` também
traz `pilha_min` (bytes livres mínimos da pilha do laço).

## 8. Para quem mexe no código

| Módulo | O que faz | Testes |
|---|---|---|
| `lib/net` | `Url` (análise, resolução RFC 3986, percent-encoding), `HttpResponseParser` (HTTP/1.1 em streaming, chunked, redirecionamentos, `NetError` para as mensagens do RF-27), `buildGetRequest`, `DownloadSink` (`.part` + renomeação) | `test/test_net` |
| `lib/opds` | `FeedParser` → `Page` (OPDS 1.x em streaming, tokenizador XML próprio), `Opds2Parser` (OPDS 2 em streaming sobre `JsonScanner`, memória fixa), `FeedSink`, `OpenSearchParser`, `expandSearchTemplate` | `test/test_opds`, `test/test_opds2` |
| `lib/catalog` | `loadCatalogs` / `writeDefaultCatalogs` (`/.cyd/catalogs.txt`), `makeDownloadPath` (nome FAT32) | `test/test_catalog` |
| `lib/net` (`Fetch`) | Um GET completo sobre `net::Transport` (conexão, pedido, redirecionamentos, cancelamento) | `test/test_netmode` |
| `lib/netmode` | Máquina de estados do Wi-Fi (`Session`), redes salvas (`Credentials`), pilha de URLs, classificação dos erros (RF-27) | `test/test_netmode` |
| `lib/recv` | Servidor de envio: parser do pedido HTTP em streaming, rotas, `Upload` (`.part` em blocos), nomes FAT32, página embutida | `test/test_recv` |
| `lib/keyboard`, `lib/qr` | Teclado na tela (layout e edição UTF-8) e código QR (versões 1 a 6) | `test/test_keyboard`, `test/test_qr` |
| `src/app/NetApp`, `src/main_rede.cpp` | O firmware Rede (env `cyd2usb_net`, `app1`): boot, volta ao Leitor, console | placa (docs internos de teste) |
| `lib/handoff` | Intenção da troca Leitor <-> Rede: formato com versão e soma, descarte da velha ou corrompida | `test/test_handoff` |
| `src/hal/AppSlots`, `src/hal/NvsStore` | Troca entre Leitor e Rede (`esp_ota_set_boot_partition`), marcador do papel na imagem, intenção na NVS; `tools/rtc-layout.sh` (CI) confere que a RTC dos dois apps tem os mesmos endereços | placa |
| `src/app/NetMode`, `src/net`, `src/hal/WifiHal` | Telas da Rede, transporte TCP/TLS, servidor sem bloqueio, Wi-Fi/mDNS/NTP | placa (docs internos de teste) |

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
