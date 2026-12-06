# Temas

[English](themes.md) | **Português**

Desde a 0.3.0 a interface (biblioteca, menus, configurações) pode usar um de sete temas embutidos. Cada
tema é desenhado inteiramente por código, então funciona sem nada no microSD. Você também pode
personalizar um tema com um arquivo de texto e algumas imagens opcionais no cartão.

A página de leitura nunca usa imagens de tema. Ela só usa as cores de leitura (claro, sépia ou escuro), que
o tema sugere e você pode trocar a qualquer momento. Ao abrir um livro, as imagens do tema que estavam na
memória são liberadas: o desempenho da leitura e a memória livre são os mesmos com qualquer tema.

## Temas embutidos

Escolha em **Configurações > Aparência**. Toque num tema para ver a página inteira nele e depois toque em
**Aplicar**.

| Pasta (id) | Nome na tela | Estilo | Cores de leitura sugeridas |
|---|---|---|---|
| `classico` | Clássico | O visual da 0.1/0.2: barra de título grafite, botões cinza planos | Claro |
| `grafite` | Grafite | Janela cinza-clara, barra de título com três círculos, botões em pílula | Claro |
| `plano` | Plano | Cantos retos, barra de título azul | Claro |
| `vidro` | Vidro | Barra de título de vidro azul-claro, botões com brilho | Claro |
| `vidro-escuro` | Vidro Escuro | Vidro escuro: barra de vidro preto com reflexo forte e brilho ciano, cartões grafite, botões arredondados com reflexo e borda ciano | Claro |
| `natal` | Natal | Vermelho, verde e dourado, neve na barra de título | Sépia |
| `noturno` | Noturno | Escuro, destaque âmbar, estrelas na barra de título | Escuro |

Alguns temas se inspiram no visual de sistemas conhecidos (cores, barras de título, botões, gradientes,
cantos). Não têm logotipos, marcas nem recursos oficiais.

Até a 0.7.x quatro temas tinham outros ids: `macos`, `win10`, `win7` e `vista`. Esses ids continuam valendo
no arquivo de configurações e em `base=`, e a pasta de personalização com o nome antigo (por exemplo
`/.cyd/themes/win7/`) continua sendo lida quando não existe a pasta com o id novo.

## Personalizar um tema

Coloque os arquivos em `/.cyd/themes/<id>/` no microSD, onde `<id>` é o nome da pasta na tabela acima.
Tudo é opcional: arquivo ausente quer dizer "use o visual embutido".

```
/.cyd/themes/vidro/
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
# Um Vidro mais escuro
base=vidro
nome=Meu Vidro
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
| `estilo.titulo` | `plano`, `gradiente`, `vidro`, `circulos`, `filete`, `festivo`, `aero` | Estilo da barra de título (`circulos`: três círculos coloridos à esquerda; `filete`: plana com um filete de destaque embaixo; até a 0.7.x eram `mac` e `win10`, que continuam valendo) |
| `estilo.botao` | `plano`, `relevo`, `brilho`, `pilula` | Estilo dos botões |
| `estilo.enfeite` | `nenhum`, `neve`, `estrelas` | Enfeite no fundo e nas partes livres da barra de título (nunca sobre o texto) |
| `estilo.cantos` | 0 a 12 | Raio dos cantos, em pixels |
| `leitura.cores` | `claro`, `sepia`, `escuro` | Cores de leitura sugeridas pelo tema |

As cores são `#RRGGBB` ou `RRGGBB` em hexadecimal. A tela usa cor de 16 bits (RGB565): tons muito
próximos podem sair iguais.

As cores de leitura sugeridas valem quando **Configurações > Leitura > Cores** está em **Tema** (o padrão).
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
- A prévia em **Configurações > Aparência** mostra só o estilo desenhado por código; as imagens aparecem
  depois de tocar em **Aplicar**.

## Onde fica gravado

O tema escolhido fica em `/.cyd/settings.txt` como `tema=<id>`. Um id desconhecido volta ao Clássico.
