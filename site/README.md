# Site do cyd-ereader

Fonte de https://rodovalhofs.github.io/cyd-ereader (issue #17). HTML, CSS e JS puros: **sem build step e
sem dependências em tempo de execução** além do Google Fonts (Noto Sans, Literata, Material Symbols) e do
[ESP Web Tools](https://github.com/esphome/esp-web-tools) 10.5.2 (unpkg, versão fixada).

## Estrutura

```
site/
  index.html  install.html  send.html  guide.html  404.html
  favicon.svg  og.png
  assets/css/tokens.css   cores do Material Design 3 (GERADO por scripts/gen-tokens.mjs)
  assets/css/md3.css      componentes MD3 em CSS próprio (botões, cartões, chips, navegação, campos...)
  assets/css/site.css     layout das páginas
  assets/js/app.js        casca: tema, idioma, barra superior, snackbar
  assets/js/i18n.js       inglês (no HTML) + português (dicionário), data-i18n*
  assets/js/install.js    versão publicada + botão do ESP Web Tools
  assets/js/send.js       página "Enviar livros" (interface)
  assets/js/lib/          módulos puros, testados no Node:
    fatname.js            nomes seguros para FAT32 e caminho em /books (limites do firmware)
    device.js             PING e put (protocolo de tools/ota/serial_ota.py)
    md5.js                MD5 (o firmware confere o arquivo)
    books.js              TXT/EPUB, 16 MiB, sinais de DRM; ponto de extensão da conversão no navegador
    serial.js             Web Serial -> device.js (115200 bps, DTR/RTS baixos)
  scripts/                ferramentas de desenvolvimento (não são publicadas)
  test/                   node --test (não é publicado)
```

O cabeçalho, a navegação e o rodapé se repetem em cada página (sem build step): ao mudar um, mude em
todas. `img/` e `firmware/` são gerados e ficam fora do git: `assemble.py` copia `docs/images/**.png` para
`img/`, mantendo as subpastas. As capturas do aparelho usadas nas páginas ficam em `docs/images/device/`
(240×320, uma tela por arquivo; ver "Capturas do aparelho" abaixo).

## Desenvolver

```sh
python site/scripts/assemble.py site            # copia docs/images para site/img
cd site && python -m http.server 8000           # http://localhost:8000
```

Para testar o instalador com o firmware de verdade, baixe a Release e monte junto:

```sh
gh release download --repo rodovalhofs/cyd-ereader --dir /tmp/fw --pattern 'cyd-ereader-*.bin' --pattern SHA256SUMS.txt
gh release view --repo rodovalhofs/cyd-ereader --json tagName,publishedAt,url > /tmp/fw/release.json
python site/scripts/assemble.py site --firmware /tmp/fw
```

Web Serial e ESP Web Tools exigem Chrome ou Edge no computador e uma origem segura (`localhost` vale).

## Testes e checagens

```sh
cd site
node --test "test/*.test.js"          # nomes FAT32, MD5, protocolo put/PING com uma placa simulada, livros
python scripts/check.py .             # HTML, links locais, ids, alt, chaves de tradução, ícones
python scripts/check.py . --fix-icons # depois de usar um ícone novo: atualiza o icon_names das páginas
```

O workflow `.github/workflows/pages.yml` roda os testes, monta o site em `_site/` com o firmware da última
Release e roda o `check.py` antes de publicar.

## Design: "Tela de verdade" (Material Design 3 em CSS próprio)

O produto é uma tela de 240×320, então o site mostra essa tela pixel por pixel e usa as mesmas fontes e
cores do aparelho. Brief completo da direção visual: issue #23.

- **Por que não `@material/web`:** o projeto está em modo de manutenção ("MWC is in maintenance mode
  pending new maintainers", README e roadmap do repositório). Os componentes são CSS próprio sobre os
  tokens oficiais `--md-sys-*` (camadas de estado 8/10%, foco de 3 px, elevação 0–5, formas até 48 px,
  durações e easings, botões S/M com morph do raio ao pressionar, barra de navegação de 64 px e trilho de
  80/96 px), com valores dos tokens da Compose Material 3 e do material-web.
- **Capturas:** sempre em escala inteira (1× em listas e no celular, 2× no topo do início a partir de
  1240 px), com `image-rendering: pixelated`, `width`/`height` fixos e um bezel preto reto (`.shot`).
  Legendas e `alt` em HTML, traduzidos. No celular, fileiras de telas rolam na horizontal (`.shots--strip`).
- **Cores:** `tokens.css` sai da semente âmbar `#C27C2C` pela biblioteca oficial, variante **Fidelity**
  (a semente vai fiel para primary-container) com as paletas neutras trocadas por **croma 1**: superfícies
  quase cinza, para a tela capturada ser a coisa mais clara da página. Também gera a cor custom
  `warning` (harmonizada com a semente, para avisos de atenção diferentes do âmbar das ações) e os papéis
  *fixed*; os papéis descontinuados (background, surface-variant, surface-tint) saíram. Para regerar:

  ```sh
  cd site
  npm install --no-save @material/material-color-utilities@0.3.0
  node scripts/gen-tokens.mjs "#C27C2C"
  ```

  O script falha se algum par texto/fundo usado no site ficar abaixo do contraste AA (4,5:1). Depois de
  mudar a superfície, atualize o `theme-color` das páginas e os dois valores fixos em `assets/js/app.js`.
- **Cores do aparelho** (`--cyd-*` em `site.css`, fora do arquivo gerado): barra de título, botão, página
  clara/sépia/escura e o amarelo da placa (`--cyd-board`, ajustado no olho, sem foto de referência). Só
  aparecem nas réplicas do aparelho (bezel, botões `.cyd-btn`, menu e diálogo do 404) e uma vez na chapa
  atrás da tela do início.
- **Tipografia:** Noto Sans (a fonte dos menus do aparelho) na interface e nos títulos; Literata (a fonte
  de leitura) só em texto de livro, carregada só no início.
- **Ícones:** Material Symbols Rounded pelo Google Fonts, só com os ícones usados (`icon_names` em ordem
  alfabética; `check.py --fix-icons`), eixos `opsz 20..24` e `GRAD -25..0` (−25 no tema escuro).
- **Imagem de compartilhamento:** `python site/scripts/make_og.py` refaz o `og.png` (1280×640, Pillow).

### Capturas do aparelho

Ficam em `docs/images/device/` com nomes descritivos e são tiradas com o `shot` do console serial
(`tools/ota/shot.py`). Quatro arquivos ainda são **espaços reservados** (só a cor da página e um contorno,
sem texto; a legenda fica no HTML) com o mesmo nome do arquivo final: basta sobrescrever com a captura de
verdade.

| Arquivo | Conteúdo esperado |
|---|---|
| `page-sepia.png` | A mesma página de `page-d-gloria.png` (Dom Casmurro, cap. VII, 15 px) nas cores Sépia |
| `page-dark.png` | A mesma página nas cores Escuro |
| `preparing.png` | A tela "Preparando o livro..." na primeira abertura de um EPUB |
| `page-turn-2.png` | A página seguinte a `page-turn-1.png` (cópia de `page-d-gloria.png`): Dom Casmurro, cap. VII, 15 px, Claro, sem menu. É a segunda tela da demonstração de virar a página no início |

## Idiomas

O inglês fica no HTML; o português, em `assets/js/i18n.js` (`PT` para os textos das páginas, `MSG` para
as mensagens do JS nas duas línguas). O idioma vem do `localStorage` ou do navegador (`pt*` -> PT-BR) e o
botão da barra superior alterna. Toda chave `data-i18n*` precisa existir em `PT` (o `check.py` confere).

## Enviar livros: limites que vêm do firmware

| Limite | Valor | Onde |
|---|---|---|
| Velocidade | 115200 bps, blocos de 2.048 B com ACK | `SerialOta::kChunk` |
| Caminho | até 159 bytes UTF-8 | `diag::Command::kPathMax` |
| Linha `put <caminho> <bytes> <md5>` | até 200 bytes (caminho até 154 com 8 dígitos de tamanho) | `diag::LineReader::kMax` |
| Arquivo | 1 B a 16 MiB | `diag::Command::kPutMax` |
| Coleções | até 4 níveis abaixo de `/books` | `LibraryScreen::kMaxDepth` |

O firmware não tem comando para reindexar a biblioteca: a lista é lida de novo do cartão ao voltar para a
biblioteca ou entrar numa coleção, e é isso que a página orienta. Cancelar um envio para de mandar blocos;
a placa desiste depois de 10 s sem dados (`PUT FAIL timeout`) e apaga o `.part`.

**Conversão no navegador (futuro):** registre conversores em `converters` (`assets/js/lib/books.js`);
`send.js` já chama `convert()` antes de checar cada arquivo.
