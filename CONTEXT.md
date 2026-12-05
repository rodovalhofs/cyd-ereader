# cyd-ereader

Leitor de e-books para a placa CYD (ESP32-2432S028, versão com duas USB), com biblioteca no microSD,
leitura de EPUB e TXT, catálogos OPDS e conversor no PC.

## Language

### Acervo

**Livro**:
Um arquivo `.txt` ou `.epub` dentro de `/books`, identificado pelo seu **BookId**, e não pelo caminho.
_Avoid_: arquivo, documento, ebook (como termo técnico)

**BookId**:
A identidade estável de um livro, que sobrevive a renomear e mover o arquivo.
_Avoid_: hash, chave do livro

**Coleção**:
Uma subpasta de `/books`, exibida na biblioteca como agrupamento de livros e de outras coleções.
_Avoid_: pasta (na interface), categoria, estante

**Biblioteca**:
A tela e o conjunto de livros e coleções disponíveis no microSD.
_Avoid_: lista de arquivos, explorador

**Catálogo**:
Uma fonte OPDS cadastrada (nome + URL), navegável no modo rede.
_Avoid_: feed (o feed é cada página do catálogo), loja

### Leitura

**Fluxo**:
O texto de um livro (TXT) ou de um capítulo (EPUB) visto como uma sequência de blocos e caracteres,
cada caractere com seu deslocamento.
_Avoid_: stream, conteúdo

**Bloco**:
Uma unidade do fluxo que sempre começa numa linha nova: parágrafo, título, citação, item de lista,
imagem substituída.
_Avoid_: parágrafo (quando não for parágrafo)

**Deslocamento**:
A posição de um caractere no arquivo de origem do fluxo, em bytes.
_Avoid_: índice, cursor

**Posição**:
Onde o leitor está: capítulo + deslocamento do início da página. Nunca é um número de página.
_Avoid_: página atual, marcador (marcador é outra coisa)

**Página**:
A janela de linhas que cabe na tela a partir de uma posição. É recalculada, não armazenada.
_Avoid_: tela

**Faixa**:
Uma tira horizontal da tela desenhada num buffer e enviada ao display. Uma página é desenhada em várias
faixas.
_Avoid_: band, tile, framebuffer

**Marcador**:
Uma posição salva pelo usuário para voltar depois.
_Avoid_: bookmark (na interface), favorito

### Aparelho

**Modo leitura**:
O estado em que a memória está dedicada à biblioteca e ao leitor, com o Wi-Fi desligado.

**Modo rede**:
O estado exclusivo em que o Wi-Fi e o TLS estão ativos para navegar em catálogos e baixar livros.
Nenhum livro fica aberto nesse modo.
_Avoid_: modo online, modo Wi-Fi

**Perfil de painel**:
O conjunto de parâmetros do controlador da tela (ST7789 ou ILI9341) usado pelo firmware.
_Avoid_: driver, configuração da tela

**Dormir**:
Entrar em sono profundo, guardando a posição para retomar ao acordar.
_Avoid_: desligar (desligar é pela chave da bateria), suspender
