# Temas

[English](themes.md) | **Português**

Desde a 0.3.0 a interface (biblioteca, menus, configurações) pode usar um de sete temas embutidos. Cada
tema é desenhado inteiramente por código, então funciona sem nada no microSD. Você também pode
personalizar um tema com um arquivo de texto e algumas imagens opcionais no cartão.

A página de leitura nunca usa imagens de tema. Ela só usa as cores de leitura (claro, sépia ou escuro), que
o tema sugere e você pode trocar a qualquer momento. Ao abrir um livro, as imagens do tema que estavam na
memória são liberadas: o desempenho da leitura e a memória livre são os mesmos com qualquer tema.

## Temas embutidos

Escolha em **Ajustes > Aparência**. Toque num tema para ver a página inteira nele e depois toque em
**Aplicar**.

| Pasta (id) | Nome na tela | Estilo | Cores de leitura sugeridas |
|---|---|---|---|
| `classico` | Clássico | O visual da 0.1/0.2: barra de título grafite, botões cinza planos | Claro |
| `aero-ceu` | Aero Céu | Frutiger Aero: barra de céu de vidro com nuvens e uma linha d'água ciano; o fundo fica debaixo d'água, com bolhas, faixas de luz e algas; botões de gel verde-limão | Claro |
| `aero-fruta` | Aero Fruta | Fruit Aero: uma fatia gigante de laranja no canto, bokeh e cintilações; barra de gel lima com gotas; botões de gel laranja | Claro |
| `aqua` | Aqua | Helvetica Aqua Aero: barra listrada com três círculos de gel, botões de gel azul e uma praia ao fundo | Claro |
| `metro` | Metro | Frutiger Metro: peças chapadas de canto reto (barra ciano, botões magenta, cartões com faixa de destaque) sobre faixas vetoriais e anéis | Claro |
| `aero-noite` | Aero Noite | Frutiger Night: vidro azul-noite com estrelas; céu com aurora, lua e uma cidade de janelas acesas | Escuro |
| `natal` | Natal | Vermelho, verde e dourado, neve na barra de título e no fundo | Sépia |

Os temas seguem estéticas conhecidas (cores, barras de título, botões, brilhos, cantos) com nomes
descritivos. Não têm logotipos, marcas nem recursos oficiais, e o firmware não inclui as fontes Frutiger
nem Helvetica.

Temas removidos levam ao substituto mais parecido, no arquivo de configurações e em `base=`: `grafite` e
`macos` → `aqua`; `plano` e `win10` → `metro`; `vidro` e `win7` → `aero-ceu`; `vidro-escuro`, `vista` e
`noturno` → `aero-noite`. Pastas de personalização com esses nomes não são mais lidas: copie os arquivos
para a pasta do tema novo.

## Personalizar um tema

Coloque os arquivos em `/.cyd/themes/<id>/` no microSD, onde `<id>` é o nome da pasta na tabela acima.
Tudo é opcional: arquivo ausente quer dizer "use o visual embutido".

```
/.cyd/themes/aero-ceu/
  theme.txt        cores e estilo (opcional)
  fundo.jpg        fundo, 240 × 320 (opcional)
  cabecalho.bmp    barra de título, 240 × 40 (opcional)
  livro.bmp        ícone de livro, 24 × 24 (opcional)
  colecao.bmp      ícone de coleção, 24 × 24 (opcional)
```

Os arquivos são lidos no boot e ao aplicar um tema. Depois de trocá-los, aplique o tema de novo ou
reinicie o aparelho.

### theme.txt

Texto UTF-8 com um `chave=valor` por linha, no máximo 2.048 bytes. Linhas que começam com `#` são
comentários. Chaves desconhecidas e valores inválidos são ignorados: um erro de digitação nunca quebra o
tema.

```
# Um Aero Céu com praia
base=aero-ceu
nome=Meu Aero
estilo.fundo=praia
cor.fundo=#DDE6F0
cor.titulo_topo=#9DB9D9
cor.titulo_base=#4F7CB0
estilo.cantos=8
leitura.cores=sepia
```

| Chave | Valor | Significado |
|---|---|---|
| `base` | um id embutido | Parte de outro tema embutido. Só vale como primeira chave. A pasta continua com o seu id. |
| `nome` | texto, até 23 bytes | Nome exibido na tela |
| `cor.fundo` | cor | Fundo da tela |
| `cor.texto` | cor | Texto principal |
| `cor.secundaria` | cor | Texto secundário (dicas, número da página) |
| `cor.destaque` | cor | Destaque (controle deslizante, chaves liga/desliga) |
| `cor.linha` | cor | Linhas separadoras, trilho do controle deslizante |
| `cor.titulo_topo` | cor | Barra de título, topo do gradiente |
| `cor.titulo_base` | cor | Barra de título, base do gradiente |
| `cor.titulo_texto` | cor | Texto da barra de título |
| `cor.botao` | cor | Botão, topo do gradiente |
| `cor.botao_base` | cor | Botão, base do gradiente |
| `cor.botao_texto` | cor | Texto do botão |
| `cor.botao_borda` | cor | Borda do botão (também o filete dourado da barra festiva) |
| `cor.botao_inativo` | cor | Botão desativado |
| `cor.botao_inativo_texto` | cor | Texto do botão desativado |
| `cor.painel` | cor | Painéis, cartões e janelas |
| `cor.painel_borda` | cor | Borda dos painéis |
| `cor.lista_alternada` | cor | Linhas alternadas da biblioteca |
| `cor.selecao` | cor | Item selecionado |
| `cor.colecao` | cor | Nomes de coleção e o ícone de pasta |
| `estilo.titulo` | `plano`, `gradiente`, `vidro`, `listras`, `filete`, `festivo`, `aero` | Estilo da barra de título (`listras`: listras finas e três círculos de gel à esquerda, também aceito como `circulos` e `mac`; `filete`: plana com um filete de destaque embaixo, também `win10`; `aero`: vidro com reflexo forte e um filete na cor de destaque) |
| `estilo.botao` | `plano`, `relevo`, `brilho`, `pilula`, `gel` | Estilo dos botões (`gel`: pílula com brilho) |
| `estilo.enfeite` | `nenhum`, `neve`, `estrelas`, `nuvens`, `gotas` | Enfeite nas partes livres da barra de título (nunca sobre o texto) |
| `estilo.fundo` | `nenhum`, `agua`, `fruta`, `praia`, `vetor`, `cidade`, `neve` | Fundo desenhado por código atrás das listas e menus (a imagem `fundo`, se houver, vem antes) |
| `estilo.cantos` | 0 a 12 | Raio dos cantos, em pixels (0 também põe a faixa de destaque nos cartões, como no Metro) |
| `estilo.painel` | `liso`, `vidro` | Cartões e janelas: `liso` (padrão) é o painel de cor única; `vidro` é o vidro do Frutiger Aero (veja abaixo) |
| `leitura.cores` | `claro`, `sepia`, `escuro` | Cores de leitura sugeridas pelo tema |

As cores são `#RRGGBB` ou `RRGGBB` em hexadecimal. A tela usa cor de 16 bits (RGB565): tons muito
próximos podem sair iguais.

Com `estilo.painel=vidro`, todo cartão e toda janela ganham borda clara e um brilho interno de 1 px. As linhas
das listas (biblioteca, Ajustes, marcadores e sumário) ganham também a metade de cima mais
clara, terminando numa borda nítida no meio: o reflexo do Aero. O reflexo é a `cor.painel` (ou a
`cor.lista_alternada`) clareada só até onde o texto deixa: texto principal, secundário, de coleção e de
destaque continuam com contraste de pelo menos 4,5:1 sobre ele (ou com o que já tinham sobre o painel, se
for menor). A metade de baixo, os cartões grandes e o miolo das janelas ficam na cor do painel, como a área de
conteúdo de uma janela Aero. Num painel branco puro o reflexo não aparece: escolha uma `cor.painel` tingida.
O fundo do tema não aparece através do vidro, e na Rede os cartões ficam só com a borda e o brilho.

As cores de leitura sugeridas valem quando **Ajustes > Leitura > Cores** está em **Tema** (o padrão).
Escolher Claro, Sépia ou Escuro ali, ou no menu de leitura, passa por cima da sugestão.

### Imagens

| Arquivo | Dimensões (máx.) | Tamanho (máx.) | Onde aparece |
|---|---|---|---|
| `fundo` | 240 × 320 | 240 KB | Atrás da lista da biblioteca e do menu de configurações |
| `cabecalho` | 240 × 40 | 32 KB | Barra de título no alto da tela (as 36 linhas de cima aparecem) |
| `livro` | 24 × 24 | 4 KB | Ícone de livro na biblioteca |
| `colecao` | 24 × 24 | 4 KB | Ícone de coleção na biblioteca |

- **Formatos:** `.jpg` (JPEG baseline) ou `.bmp` (1, 4, 8, 16, 24 ou 32 bits por pixel; sem compressão, RLE
  ou bitfields). JPEG progressivo não é suportado. Se existirem os dois, vale o `.jpg`.
- Imagem maior que os limites, em formato não suportado ou danificada é **ignorada** e fica a versão
  desenhada por código. O log da serial diz o motivo (`tema: ... ignorada`).
- A imagem de fundo é desenhada nas coordenadas da tela: a parte sob a barra de título e sob os botões de
  baixo fica escondida. As linhas da biblioteca são desenhadas por cima, como cartões.
- O fundo é decodificado de novo a cada troca de página da biblioteca. Um JPEG pequeno (qualidade perto de
  80) deixa isso rápido; um BMP de 240 KB demora mais para ser lido do cartão.
- Os dois ícones ficam na memória (cerca de 1 KB cada) enquanto a biblioteca está na tela e são liberados
  ao abrir um livro ou trocar de tema.
- A lista e a prévia em **Ajustes > Aparência** já usam o `nome`, as cores e os estilos do `theme.txt`;
  as imagens aparecem depois de tocar em **Aplicar**.

## Onde fica gravado

O tema escolhido fica em `/.cyd/settings.txt` como `tema=<id>`. Um id desconhecido volta ao Clássico.
