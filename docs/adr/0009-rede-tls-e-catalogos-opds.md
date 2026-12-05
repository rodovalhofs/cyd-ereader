# ADR-0009 — Rede: modo rede exclusivo, HTTPS com bundle de CAs, Gutenberg como padrão e calibre por HTTP

**Status:** Aceita como desenho (05/12/2026). A implementação fica na Fase 3. A saída do modo rede por
reinício é uma **decisão provisória, a validar no hardware** (M-10).

## Contexto

- O TLS consome ~42 KB de heap no padrão e ~22 KB com buffers dinâmicos [F49]. O buffer de recepção
  chega a ~16,7 KB contíguos se o servidor ignorar o *max_fragment_length* [F39]. Cada buffer de Wi-Fi
  tem 1,6 KB fixo [F51]. Ninguém mediu o consumo do Wi-Fi no Arduino.
- O leitor ocupa ~38 KB só de faixas (ADR-0004), mais ~33 KB de janela de inflate na Fase 2 (ADR-0006).
  Pela interpretação da pesquisa (§5.1), tudo isso não cabe junto, e o RNF-04 permite que leitura e
  rede não coexistam.
- Nenhum catálogo público testado serve OPDS por HTTP puro [F55]. O Standard Ebooks exige patrocínio
  (401) [F57]. O calibre local serve OPDS por HTTP [F59].
- P-04 (usuário): preferir uma variante do Gutenberg que ainda traga capa. Em requisição direta de
  05/12/2026 aos livros 11 e 55752, a variante `.epub.noimages` **mantém a capa JPEG** e o
  `<meta name="cover">` no OPF. Só as ilustrações internas são removidas: o livro 11 tem 136.759 B em
  `noimages` contra 187.953 B em `images` [A8].

## Decisão

1. **Modo rede exclusivo.** Entrar na área de rede fecha o livro, libera os buffers do leitor (2ª faixa,
   fluxo, inflate) e só então liga o Wi-Fi. Ler e baixar ao mesmo tempo não é suportado (RNF-04).
2. **Sair do modo rede = reinício controlado** (`esp_restart`), com a intenção gravada na memória RTC
   (abrir o livro baixado ou voltar à biblioteca). Assim, o modo leitura sempre começa num heap limpo e
   desfragmentado. **Validar no hardware:** se `WiFi.mode(WIFI_OFF)` + desinicialização devolverem o heap
   livre e o maior bloco aos valores pós-boot (sonda H3), o reinício pode ser dispensado.
3. **HTTPS** com `NetworkClientSecure` (Mbed TLS do core 3.3.x) e o **bundle de CAs** do core
   (`useBuiltinCACertBundle()`, ~70 KB de flash, que cabem nos 1,9 MB de app) [F52]. Nunca usar modo
   inseguro (RNF-16). Pedir `max_fragment_length` se a API expuser essa opção **(não verificado no
   Arduino)**.
4. **HTTP puro** só para catálogos que o usuário cadastrar com `http://` (calibre local) [F59].
5. **Catálogos padrão** em `/.cyd/catalogs.txt`: "Gutenberg — português" (`search.opds/?query=l.pt`) e
   "Gutenberg — tudo" (`ebooks.opds/`) [F55]. Um exemplo comentado de calibre local (`http://<pc>:8080/opds`)
   [F59]. A Unglue.it fica fora até alguém verificar o acervo em português (P-09).
6. **Download do Gutenberg:** preferir a aquisição **`.epub.noimages`**, que é menor e mantém a capa
   [A8]. Se o feed não oferecer essa variante, usar `.epub.images` e depois qualquer
   `application/epub+zip`. Destino: `/books/Downloads/` (uma coleção), via arquivo `.part`, com renomeação
   no fim, limpeza em caso de falha e redirecionamentos seguidos (RF-25).
7. **Parser OPDS** (`lib/opds`): SAX (expat, alocador limitado, ADR-0006) com **truncamento e descarte**
   de atributos longos, como os URIs `data:` de vários KB do Gutenberg [F55]. Guarda só os campos usados
   (título, autor, resumo truncado, links de navegação e aquisição), numa arena por página de feed.
8. **Conduta (RNF-17):** uma requisição por vez, sem pré-busca nem varredura, e User-Agent genérico
   `cyd-ereader/<versão>` [F56].
9. **Credenciais de Wi-Fi na NVS** (até 3 redes), nunca no SD nem no log (RNF-16).

## Alternativas consideradas

- **Leitura e rede simultâneas.** Rejeitada pelo orçamento de RAM (arquitetura §5).
- **Só HTTP, via proxy no PC.** Sem TLS no aparelho, mas obriga a ter um PC ligado. O calibre já cobre
  esse uso.
- **Fixar só as CAs necessárias** (economiza flash). É frágil a trocas de certificado dos catálogos. A
  flash sobra.
- **`epub3.images` como padrão.** Maior e sem ganho, porque a 1.0 não mostra imagens no texto (P-04).

## Consequências

- Voltar a ler depois de baixar custa um boot (meta M-01 ≤ 3 s).
- A sonda TLS exploratória (M-10) mede o heap antes e depois do handshake com o Gutenberg. É opcional na
  Fase 1 e obrigatória no início da Fase 3.
- Revisar este ADR ao migrar para o Arduino 4.0 (Mbed TLS 4.0 e nova validação de certificados no
  `HTTPClient` [F53]).
