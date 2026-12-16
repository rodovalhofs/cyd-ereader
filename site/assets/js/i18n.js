// Idioma do site: inglês (texto original do HTML) e português do Brasil.
// - data-i18n="chave"            troca o textContent
// - data-i18n-html="chave"       troca o innerHTML (só textos deste arquivo, nunca dados de fora)
// - data-i18n-attr="alt=chave,aria-label=outra"  troca atributos
// O inglês fica no próprio HTML (funciona sem JS e para buscadores); ao voltar para o inglês, o texto
// original guardado na primeira troca é restaurado. Mensagens do JS usam t() com os dois idiomas.

const KEY = "cyd-lang";
export const LANGS = ["en", "pt-BR"];

const PT = {
  // comum
  "a11y.skip": "Pular para o conteúdo",
  "a11y.brandHome": "cyd-ereader, início",
  "a11y.github": "Código-fonte no GitHub",
  "a11y.mainNav": "Principal",
  "nav.home": "Início",
  "nav.install": "Instalar",
  "nav.send": "Enviar livros",
  "nav.guide": "Guia",
  "footer.license": 'O cyd-ereader é software livre sob a <a href="https://github.com/rodovalhofs/cyd-ereader/blob/main/LICENSE">GNU GPL v3.0</a>. Sem relação com a Amazon, o Kindle ou os fabricantes da placa.',
  "footer.releases": "Versões",
  "footer.changelog": "Mudanças",
  "footer.issues": "Relatar um problema",

  // início
  "home.title": "cyd-ereader — um leitor de e-books estilo Kindle para a ESP32 Cheap Yellow Display",
  "home.desc": "Firmware livre que transforma a ESP32-2432S028 “Cheap Yellow Display” num leitor de e-books dedicado. Lê EPUB e TXT. Instale pelo navegador e envie livros pela USB ou pelo Wi-Fi.",
  "home.h1": "Firmware que transforma a Cheap Yellow Display num leitor de e-books",
  "home.lead": "A placa ESP32-2432S028, aquela da tela de toque de 2,8\", vira um aparelho só de leitura: EPUB e TXT do cartão microSD, um toque por página, e cada livro reabre onde você parou. É software livre e instala por esta página, no Chrome ou no Edge.",
  "home.ctaInstall": "Instalar",
  "home.ctaSend": "Enviar livros",
  "home.status": "Antes da 1.0. Lê EPUB e TXT, com marcadores, e a 0.7.0 trouxe Wi-Fi, catálogos OPDS e envio de livros pelo Wi-Fi. <a href=\"https://github.com/rodovalhofs/cyd-ereader#roadmap\">Roteiro</a>",
  "home.wifiTitle": "Wi-Fi, num firmware só dele",
  "home.wifi": "Os recursos de rede são um segundo firmware, a “Rede”, gravado junto com o Leitor. Na biblioteca, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Menu</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Livros por Wi-Fi</span> reinicia a placa nele; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Sair</span> ou <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ler agora</span> voltam ao Leitor, e qualquer reinício, queda de energia ou sono também. O Wi-Fi só existe enquanto você usa essas telas, então a leitura ficou com a mesma memória de antes.",
  "home.wConnT": "Conectar",
  "home.wConn": "Lista de redes com barras de sinal e cadeado nas protegidas, teclado na tela, em que <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Mostrar</span> exibe a senha, e até 3 redes lembradas; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Salvas</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Esquecer</span> apaga uma. Só redes de 2,4 GHz.",
  "home.wCatT": "Catálogos",
  "home.wCat": "Project Gutenberg (em português e completo), livros em espanhol (textos.info) e em francês (Ebooks libres et gratuits e Ebooks-BNR), e os catálogos que você listar em <code>/.cyd/catalogs.txt</code>. Navegue, busque, veja o resumo e o tamanho; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Baixar</span> grava o livro em <code>/books/Downloads</code> e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ler agora</span> abre no Leitor.",
  "home.wRecvT": "Receber livros por Wi-Fi",
  "home.wRecv": "A tela mostra um endereço e um QR code. No celular ou no computador da mesma rede, arraste arquivos <code>.txt</code> ou <code>.epub</code> para a página e escolha a coleção; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Concluir</span> encerra.",
  "home.wPrivT": "Privacidade",
  "home.wPriv": "A senha do Wi-Fi fica na memória interna da placa, nunca no cartão. Os catálogos usam HTTPS verificado. A página de envio só funciona na rede local e só grava em <code>/books</code>.",
  "home.netAlt": "A tela Redes Wi-Fi: quatro redes com barras de sinal, três com cadeado, uma marcada como salva, e os botões Sair, Salvas, próxima página e Buscar",
  "home.netCap": "Redesenhada a partir da Rede do firmware 0.7.0. Os nomes das redes são fictícios.",
  "home.heroAlt": "O capítulo VII de Dom Casmurro, “D. Gloria”, no aparelho, na fonte Literata a 15 px",
  "home.speedTitle": "Um toque vira a página",
  "home.speed": "Toque no terço direito da tela para avançar, no esquerdo para voltar e no meio para o menu. Não há animação: a página seguinte simplesmente aparece.",
  "home.mCaption": "Medido na placa, firmware 0.6.0. “Típico” é a mediana.",
  "home.mTurnTxt": "Virar a página, TXT",
  "home.mTurnTxtV": "~20 ms típico, 95% abaixo de 35 ms",
  "home.mTurnEpub": "Virar a página, EPUB",
  "home.mTurnEpubV": "~20 ms típico, 95% abaixo de 28 ms",
  "home.mChapter": "Passar ao próximo capítulo, EPUB",
  "home.mChapterV": "69 ms no máximo",
  "home.mTxt": "Abrir um livro TXT",
  "home.mEpub": "Abrir um EPUB já preparado",
  "home.mFirst": "Primeira abertura de um EPUB",
  "home.mFirstV": "~1,3 s, uma vez só: o aparelho prepara o livro no cartão",
  "home.turn2Alt": "A página seguinte do capítulo VII de Dom Casmurro no aparelho",
  "home.turnCap": "Toque no terço direito da tela para virar a página, no esquerdo para voltar.",
  "home.epubTitle": "EPUB 2 e 3, sem DRM",
  "home.epub": "Títulos, citações, listas, negrito e itálico, um sumário que salta para o capítulo e o progresso contado sobre o livro inteiro. Na primeira vez que você abre um livro, o aparelho o prepara no cartão, o que leva pouco mais de um segundo; depois disso, abre direto. Os EPUBs já abertos aparecem com capa na biblioteca.",
  "home.epubLimits": "As ilustrações (JPEG e PNG) aparecem no texto com a legenda; segure o dedo numa delas para vê-la em tela cheia. O que ele não faz: imagens GIF e SVG aparecem como “[imagem]”, e livros com DRM não abrem. PDF e MOBI não estão nos planos.",
  "home.epubShots": "Telas do EPUB",
  "home.altLib": "Uma coleção na biblioteca com Dom Casmurro, a capa, o título e o autor",
  "home.altToc": "O sumário de Dom Casmurro, com o capítulo atual marcado",
  "home.altCover": "A página da capa de Dom Casmurro no aparelho",
  "home.capLib": "Biblioteca com capas",
  "home.capToc": "Sumário",
  "home.capCover": "Página da capa",
  "home.pageTitle": "Literata, de 13 a 22 px",
  "home.quoteSrc": "Machado de Assis, <cite>Dom Casmurro</cite>: a primeira frase, na fonte em que o aparelho lê.",
  "home.page": "Cinco tamanhos, três níveis de margem e três de entrelinha, e justificação ligada ou desligada. Mudar qualquer um deles mantém você no mesmo trecho. Hifenização em português para TXT e para EPUBs em português.",
  "home.colors": "Claro, sépia ou escuro, pelo menu de leitura. O brilho é ajustado à mão ou pelo sensor de luz da placa.",
  "home.colorsShots": "Cores de leitura",
  "home.altLight": "Uma página nas cores claras: texto preto sobre branco",
  "home.altSepia": "Uma página nas cores sépia",
  "home.altDark": "Uma página nas cores escuras: texto claro sobre preto",
  "home.capLight": "Claro",
  "home.capSepia": "Sépia",
  "home.capDark": "Escuro",
  "home.altWide": "Um trecho de Dom Casmurro com margens largas, mais entrelinha e texto a 17 px",
  "home.capWide": "Margens largas, mais entrelinha, 17 px",
  "home.bmTitle": "Marcadores, e a biblioteca na sua ordem",
  "home.bm": "Marque uma página pelo menu de leitura, até 40 por livro, em TXT e EPUB. A lista mostra o começo de cada página, o percentual e o capítulo; um toque leva até lá. Na biblioteca, “Continuar lendo”, no alto, abre o último livro lido, e os livros podem ser ordenados por título, pelos lidos mais recentemente ou por autor.",
  "home.altBookmarks": "A lista Marcadores com um marcador: o começo da página, 0% e o capítulo",
  "home.capBookmarks": "Marcadores",
  "home.themesTitle": "Sete visuais para a biblioteca e os menus",
  "home.themesLead": 'A página de leitura continua limpa; o tema muda a biblioteca e os menus. Cada um aceita cores e imagens suas por um <code>theme.txt</code> no cartão: veja <a href="https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/themes.pt-BR.md">docs/themes.pt-BR.md</a>.',
  "home.themesShots": "Os sete temas",
  "home.altTheme": "A biblioteca neste tema",
  "home.tClassic": "Clássico",
  "home.tAeroSky": "Aero Céu",
  "home.tAeroFruit": "Aero Fruta",
  "home.tAqua": "Aqua",
  "home.tMetro": "Metro",
  "home.tAeroNight": "Aero Noite",
  "home.tXmas": "Natal",
  "home.themesCaption": "A maioria dos estilos se inspira no visual brilhante do Frutiger Aero dos anos 2000; nenhum logotipo, marca ou recurso oficial é usado.",
  "home.convTitle": "Muitos livros de uma vez",
  "home.conv": "O <code>cyd-convert</code> roda no computador (Python 3.10 ou mais novo): pega uma pasta de EPUB, TXT e HTML, conserta o que dá, converte TXT de codificações antigas para UTF-8 e grava tudo no cartão, com as subpastas virando coleções. Ele grava EPUB e TXT comuns, então você continua podendo copiar livros à mão. Não mexe em DRM.",
  "home.convNote": 'Baixe o <code>cyd-convert-X.Y.Z.zip</code> da <a href="https://github.com/rodovalhofs/cyd-ereader/releases/latest">versão mais recente</a> e descompacte: o script fica na pasta <code>converter/</code>. O primeiro argumento é a sua pasta de livros; <code>--out</code> é o cartão. Guia completo (em inglês): <a href="https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/converter.md">docs/converter.md</a>.',
  "home.alsoTitle": "Também",
  "home.alsoLib": "Coleções",
  "home.alsoLibD": "Subpastas de <code>/books/</code> viram coleções, até 4 níveis.",
  "home.alsoSleep": "Dormir",
  "home.alsoSleepD": "A tela escurece e o aparelho dorme sozinho; um toque acorda na mesma página. “Desligar” dorme até você apertar BOOT ou RST.",
  "home.alsoUsb": "Atualização pela USB",
  "home.alsoUsbD": "Depois de instalado, firmware novo e livros vão pelo cabo USB, sem BOOT nem RST.",
  "home.alsoSettings": "Ajustes no aparelho",
  "home.alsoSettingsD": "Leitura, aparência, brilho, tempos de energia e informações do sistema.",
  "home.needTitle": "Do que você precisa",
  "home.needItem": "Item",
  "home.needNotes": "Observações",
  "home.needBoard": "A versão com duas portas USB (micro-USB e USB-C), tela de 240 × 320 e toque resistivo.",
  "home.needCardName": "Cartão microSD",
  "home.needCard": "FAT32, até 32 GB.",
  "home.needCableName": "Cabo USB com dados",
  "home.needCable": "Cabo USB-C ↔ USB-C não funciona nesta placa; use USB-A ↔ USB-C ou micro-USB.",
  "home.needWifiName": "Uma rede Wi-Fi de 2,4 GHz",
  "home.needWifi": "Opcional: para os catálogos e para receber livros pelo Wi-Fi. A placa não enxerga redes de 5 GHz.",
  "home.next": "Com isso em mãos, <a href=\"install.html\">instale o firmware</a> (cerca de um minuto), coloque livros numa pasta <code>/books/</code> do cartão, <a href=\"send.html\">envie pela USB</a> ou receba pelo Wi-Fi no aparelho.",

  // instalar
  "install.title": "Instale o cyd-ereader pelo navegador",
  "install.desc": "Grave o firmware do cyd-ereader numa placa ESP32-2432S028 pelo Chrome ou pelo Edge.",
  "install.h1": "Instalar o firmware",
  "install.lead": "Você precisa do Chrome ou do Edge num computador e de um cabo USB com dados. Alguns computadores também pedem o driver USB-serial CH340. A gravação leva cerca de um minuto.",
  "install.loading": "Procurando a versão mais recente…",
  "install.notes": "Notas da versão",
  "install.button": "Instalar o cyd-ereader",
  "install.unsupportedTitle": "Este navegador não consegue instalar firmware.",
  "install.unsupported": "Abra esta página no Chrome ou no Edge num computador (Windows, macOS, Linux ou ChromeOS).",
  "install.notAllowed": "A instalação precisa de uma página segura (HTTPS).",
  "install.missing": 'Esta cópia do site não tem o firmware publicado. Baixe da <a href="https://github.com/rodovalhofs/cyd-ereader/releases/latest">versão mais recente</a> e grave à mão (abaixo).',
  "install.browser": "Firefox, Safari e celulares não conseguem acessar dispositivos USB a partir de uma página (Web Serial), então o botão só funciona no Chrome ou no Edge num computador.",
  "install.both": "O instalador grava os dois firmwares de uma vez, o Leitor e a Rede, porque a imagem completa já contém os dois.",
  "install.erase": "<strong>A instalação pode apagar as configurações guardadas na própria placa,</strong> como a calibração do toque: o aparelho vai pedir para calibrar de novo.",
  "install.eraseKeep": "Seus livros, o progresso de leitura e os ajustes no cartão microSD continuam onde estão.",
  "install.stepsTitle": "Passo a passo",
  "install.s1": "Ligue a placa",
  "install.s1d": "Use USB-A ↔ USB-C ou micro-USB. Cabo USB-C ↔ USB-C não funciona nesta placa.",
  "install.s2": "Clique em Instalar e escolha a porta",
  "install.s2d": "Normalmente aparece como “USB-SERIAL CH340”, COM3 ou /dev/ttyUSB0.",
  "install.s3": "Prepare o cartão microSD",
  "install.s3d": 'FAT32, até 32 GB, com uma pasta <code>/books/</code>. Subpastas viram coleções. Copie os livros para lá ou <a href="send.html">envie pela USB</a> depois.',
  "install.s4": "Insira o cartão e ligue",
  "install.s4d": "Na primeira vez, o aparelho pede para calibrar o toque: toque no centro de cada alvo.",
  "install.troubleTitle": "Se não conectar",
  "install.tPortT": "A porta não aparece",
  "install.tPort": "Troque o cabo (muitos cabos só carregam, sem linhas de dados) ou instale o driver CH340.",
  "install.tBusyT": "A porta está ocupada",
  "install.tBusy": "Feche monitor serial, Arduino IDE ou PlatformIO que estejam usando a porta.",
  "install.tBootT": "Ainda falha",
  "install.tBoot": "Segure <kbd>BOOT</kbd>, toque em <kbd>RST</kbd>, solte <kbd>BOOT</kbd> e clique em Instalar de novo.",
  "install.manualTitle": "Linha de comando",
  "install.manual": "Baixe o <code>cyd-ereader-&lt;versão&gt;.bin</code> da <a href=\"https://github.com/rodovalhofs/cyd-ereader/releases/latest\">versão mais recente</a> e grave no endereço <code>0x0</code> com o esptool. A imagem completa grava os dois firmwares, o Leitor e a Rede:",
  "install.manualPort": "No Linux e no macOS a porta é parecida com /dev/ttyUSB0.",
  "install.otaTitle": "Atualizar pela USB",
  "install.ota": "Com o firmware 0.7.0 ou mais novo na placa, as atualizações vão pela USB, sem BOOT nem RST, com o <code>tools/ota/serial_ota.py</code> do repositório e as duas imagens da versão. A ferramenta grava um firmware de cada vez, sozinha:",

  // enviar
  "send.title": "Envie livros para o cyd-ereader pela USB",
  "send.desc": "Copie livros TXT e EPUB para o cartão microSD do cyd-ereader pela USB, direto do navegador.",
  "send.h1": "Enviar livros pela USB",
  "send.lead": "Copia arquivos TXT e EPUB para o cartão microSD sem tirá-lo do aparelho. O envio precisa do firmware 0.3.0 ou mais novo; a leitura de EPUB, da 0.4.0 ou mais nova.",
  "send.noSerialTitle": "Este navegador não fala com dispositivos USB.",
  "send.noSerial": "Abra esta página no Chrome ou no Edge num computador. Você sempre pode copiar os livros para o microSD com um leitor de cartão.",
  "send.connectTitle": "1. Conectar",
  "send.connectHelp": "Ligue a placa neste computador. Se a tela estiver apagada, toque nela, e deixe-a na biblioteca ou numa página de livro.",
  "send.connect": "Conectar",
  "send.disconnect": "Desconectar",
  "send.notConnected": "Não conectado.",
  "send.filesTitle": "2. Escolher os livros",
  "send.drop": "Solte arquivos .txt ou .epub aqui",
  "send.dropOr": "ou clique para escolher (até 16 MB cada)",
  "send.listLabel": "Livros a enviar",
  "send.sendTitle": "3. Escolher a coleção e enviar",
  "send.collection": "Coleção (opcional)",
  "send.collectionPh": "Clássicos",
  "send.collectionHelp": "Uma subpasta de /books, criada se precisar. Use / para coleções dentro de coleções (até 4 níveis). Deixe vazio para o nível principal.",
  "send.send": "Enviar",
  "send.cancel": "Cancelar",
  "send.replace": "Um livro com o mesmo nome na mesma coleção é substituído.",
  "send.reportTitle": "Relatório",
  "send.refresh": "<strong>Pronto.</strong> Com o firmware 0.4.0 ou mais novo, a biblioteca do aparelho se atualiza sozinha. Na 0.3.0, saia da coleção e entre de novo.",
  "send.helpLabel": "Ajuda",
  "send.drmTitle": "DRM",
  "send.drm": "<strong>Livros com DRM não abrem</strong> (a maioria dos EPUBs comprados em lojas). Use livros sem DRM, como os do Project Gutenberg ou do Standard Ebooks.",
  "send.speedTitle": "Velocidade",
  "send.speed": "A ligação serial é de 115.200 bps, o que limita a transferência a cerca de 11 KB/s: um livro de 500 KB leva perto de um minuto.",
  "send.wifi": "<strong>Prefere Wi-Fi?</strong> Com o firmware 0.7.0 ou mais novo, use <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Livros por Wi-Fi</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Receber livros por Wi-Fi</span> no aparelho: é bem mais rápido que a USB e não precisa de cabo.",
  "send.convTitle": "Dezenas de livros?",
  "send.convHint": 'Pela USB demora. O <code>cyd-convert</code> grava uma pasta inteira no cartão, num leitor de cartão: veja o <a href="https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/converter.md">guia do conversor</a> (em inglês).',
  "send.log": "Mensagens do aparelho",

  // guia
  "guide.title": "Guia rápido do cyd-ereader",
  "guide.desc": "Como usar o cyd-ereader: virar páginas, o menu de leitura, marcadores, a biblioteca e a ordem dela, Wi-Fi e catálogos, os ajustes e o que querem dizer as mensagens do aparelho.",
  "guide.h1": "Usando o leitor",
  "guide.lead": 'Os menus do aparelho estão em português. Os rótulos cinza abaixo, como <span class="cyd-btn" translate="no" lang="pt-BR">Ajustes</span>, são os botões exatamente como aparecem na tela.',
  "guide.readTitle": "Na página",
  "guide.diagram": "A tela é dividida em três faixas verticais: a esquerda volta uma página, o centro abre o menu e a direita avança",
  "guide.zPrev": "Página anterior",
  "guide.zMenu": "Menu",
  "guide.zNext": "Próxima página",
  "guide.r1": "Terço direito: próxima página. Terço esquerdo: página anterior. Meio: menu de leitura.",
  "guide.r3": 'O aparelho guarda o ponto de cada livro, mesmo depois de <span class="cyd-btn" translate="no" lang="pt-BR">Desligar</span>.',
  "guide.r4": 'Na última página, tocar para avançar abre <span class="cyd-title" translate="no" lang="pt-BR">Fim do livro</span>, marca o livro como lido (“Lido” na biblioteca) e oferece <span class="cyd-btn" translate="no" lang="pt-BR">Recomeçar</span>, <span class="cyd-btn" translate="no" lang="pt-BR">Próximo</span> (o livro seguinte da pasta), <span class="cyd-btn" translate="no" lang="pt-BR">Biblioteca</span> e <span class="cyd-btn" translate="no" lang="pt-BR">Voltar</span>.',
  "guide.menuTitle": "No menu de leitura",
  "guide.mHead": "A linha de cima mostra quanto você já leu e onde está: “14% · capítulo” no EPUB, o percentual e o nome do arquivo no TXT.",
  "guide.mBright": '<span class="cyd-btn" translate="no" lang="pt-BR">Brilho</span>: barra de brilho.',
  "guide.mSize": '<span class="cyd-btn" translate="no" lang="pt-BR">A-</span> <span class="cyd-btn" translate="no" lang="pt-BR">A+</span>: tamanho da fonte, de 13 a 22 px. Você continua no mesmo trecho.',
  "guide.mColor": '<span class="cyd-btn" translate="no" lang="pt-BR">Tema</span>: cores de leitura. O botão mostra a atual; toque para passar à próxima (Tema, Claro, Sépia, Escuro).',
  "guide.mToc": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Sumário</span> (só no EPUB) lista os capítulos e salta para o que você tocar.",
  "guide.mRest": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Biblioteca</span> volta à biblioteca, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ajustes</span> abre os ajustes e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Dormir</span> apaga a tela (<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Desligar</span> fica no menu da biblioteca).",
  "guide.menuAlt": "O menu de leitura: uma linha de título com o percentual e o capítulo, a barra de brilho, os botões A−, 15 px, A+ e Tema, depois Marcar e Marcadores, Sumário e Biblioteca, Ajustes e Dormir",
  "guide.menuCap": "Redesenhado a partir da tela do firmware 1.1.0.",
  "guide.libTitle": "Na biblioteca",
  "guide.lib": "Toque num livro para abrir e numa pasta para entrar. <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Subir</span> volta um nível; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">&lt;</span> e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">&gt;</span> mudam a página da lista; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Menu</span> tem Ordem, Livros por Wi-Fi, Ajustes, Dormir, Desligar, Diagnóstico e Fechar. EPUBs já abertos mostram título, autor e capa.",
  "guide.libAlt": "A raiz da biblioteca: Continuar lendo no alto, com o último livro lido, acima das coleções; Subir, anterior, próximo e Menu embaixo",
  "guide.setTitle": "Nos ajustes",
  "guide.lookTitle": "Cores e temas",
  "guide.look": 'As cores de leitura (claro, sépia, escuro) mudam pelo menu de leitura. O tema da biblioteca fica em <span class="cyd-btn" translate="no" lang="pt-BR">Ajustes</span> › <span class="cyd-btn" translate="no" lang="pt-BR">Aparência</span>, com prévia antes de aplicar.',
  "guide.brightTitle": "Brilho",
  "guide.bright": 'Use a barra do menu de leitura. Com o brilho automático ligado (<span class="cyd-btn" translate="no" lang="pt-BR">Ajustes</span> › <span class="cyd-btn" translate="no" lang="pt-BR">Brilho</span>), a barra ensina o aparelho: ele lembra o brilho que você prefere na luz em que está. <span class="cyd-btn" translate="no" lang="pt-BR">Recomeçar ajuste</span> volta à curva de fábrica.',
  "guide.soundTitle": "Sons e vibração",
  "guide.sound": 'Ligar, dormir, o fim de um livro e os erros dão um aviso curto. Em <span class="cyd-btn" translate="no" lang="pt-BR">Ajustes</span> › <span class="cyd-btn" translate="no" lang="pt-BR">Sons e vibração</span> ficam o volume, a força da vibração e se a virada de página (<span class="cyd-btn" translate="no" lang="pt-BR">Páginas</span>) e os toques (<span class="cyd-btn" translate="no" lang="pt-BR">Toques</span>) tocam ou vibram; <span class="cyd-btn" translate="no" lang="pt-BR">Testar</span> experimenta os dois. Precisa de um alto-falante no conector SPEAK e de um motor de vibração no CN1.',
  "guide.sleepTitle": "Dormir e desligar",
  "guide.sleep": '<span class="cyd-btn" translate="no" lang="pt-BR">Dormir</span> apaga a tela; um toque acorda na mesma página. O aparelho também escurece e dorme sozinho (tempos em <span class="cyd-btn" translate="no" lang="pt-BR">Ajustes</span> › <span class="cyd-btn" translate="no" lang="pt-BR">Energia</span>).',
  "guide.off": '<span class="cyd-btn" translate="no" lang="pt-BR">Desligar</span> dorme até você apertar <kbd>BOOT</kbd> ou <kbd>RST</kbd> na placa; o toque não acorda.',
  "guide.calTitle": "O toque está impreciso?",
  "guide.cal": 'Recalibre em <span class="cyd-btn" translate="no" lang="pt-BR">Ajustes</span> › <span class="cyd-btn" translate="no" lang="pt-BR">Sistema</span> › <span class="cyd-btn" translate="no" lang="pt-BR">Recalibrar o toque</span> ou mantenha o dedo na tela ao ligar.',
  "guide.wrongTitle": "Quando o aparelho mostra uma mensagem",
  "guide.firstTitle": '<span class="cyd-title" translate="no" lang="pt-BR">Preparando o livro...</span>',
  "guide.first": "O aparelho está indexando o EPUB e convertendo o primeiro capítulo no cartão. Acontece uma vez por livro e leva pouco mais de um segundo; depois abre rápido.",
  "guide.drmTitle": '<span class="cyd-title" translate="no" lang="pt-BR">Livro protegido por DRM</span>',
  "guide.drm": "EPUBs comprados em lojas costumam ter DRM, e o aparelho não abre. Use livros sem DRM, como os do Project Gutenberg ou do Standard Ebooks.",
  "guide.crashTitle": '<span class="cyd-title" translate="no" lang="pt-BR">Reinício inesperado</span>',
  "guide.crash": "Se o aparelho reiniciou com um livro aberto, ele marca esse livro como problemático e não o reabre sozinho. Abra de novo pela biblioteca ou passe o livro pelo <code>cyd-convert</code>.",
  "guide.msgShots": "Mensagens do aparelho",
  "guide.altPreparing": "Uma janela com o título Preparando o livro..., a dica Só na primeira vez: depois abre na hora. e uma barra de progresso",
  "guide.altDrm": "Um diálogo: Não foi possível abrir. Livro protegido por DRM, não suportado. OK",
  "guide.altCrash": "Um diálogo: Reinício inesperado. O último livro aberto foi marcado como problemático e não foi reaberto. OK",
  "guide.capPreparing": "Primeira abertura (redesenhada a partir do firmware 0.6.0)",
  "guide.capDrm": "Livro com DRM",
  "guide.capCrash": "Depois de um reinício inesperado",
  "guide.convTitle": "Muitos livros de uma vez",
  "guide.conv": "O conversor no PC prepara de uma vez uma pasta inteira de EPUB, TXT e HTML para o cartão: as subpastas viram coleções, livros quebrados são consertados e TXT em codificações antigas são convertidos. Baixe o <code>cyd-convert</code> na <a href=\"https://github.com/rodovalhofs/cyd-ereader/releases/latest\">versão mais recente</a> e veja o <a href=\"https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/converter.md\">guia do conversor</a> (em inglês).",

  "guide.mMark": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Marcar</span> marca a página (<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Desmarcar</span> se ela já tiver marcador); <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Marcadores</span> abre a lista de marcadores.",
  "guide.mClose": "Para fechar o menu, toque na página acima dele ou na linha de cima.",
  "guide.bmTitle": "Marcadores",
  "guide.bm": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Marcadores</span> lista os marcadores do livro aberto, até 40, com o começo de cada página, o percentual e o capítulo. Toque num para ir até lá. Para apagar, toque em <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Apagar</span>, depois nos marcadores que quer remover e então em <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Pronto</span>.",
  "guide.bmAlt": "A lista Marcadores com um marcador, e os botões Voltar e Apagar embaixo",
  "guide.libSort": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Continuar lendo</span>, no alto da biblioteca, abre o último livro lido na página em que você parou. <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Menu</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ordem</span> ordena os livros por título (<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Título</span>), pelos lidos mais recentemente (<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Recentes</span>) ou por autor (<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Autor</span>); as coleções continuam primeiro.",
  "guide.netTitle": "Wi-Fi e catálogos",
  "guide.net": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Livros por Wi-Fi</span>, no <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Menu</span> da biblioteca, reinicia a placa na Rede, um segundo firmware gravado junto com o Leitor. Ela conecta numa rede salva e mostra o painel Wi-Fi com <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Catálogos</span>, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Receber livros por Wi-Fi</span> e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Trocar rede</span>. <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Sair</span>, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Concluir</span> ou <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ler agora</span> reiniciam de volta no Leitor, na mesma coleção ou na mesma página. Qualquer reinício, queda de energia ou sono também volta ao Leitor.",
  "guide.netConnT": "Conectar",
  "guide.netConn": "Se uma rede salva estiver ao alcance, o aparelho conecta sozinho, a de melhor sinal primeiro. Senão, toque numa rede da lista e digite a senha; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Mostrar</span> exibe o que foi digitado. Até 3 redes ficam salvas, e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Salvas</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Esquecer</span> apaga uma. Só aparecem redes de 2,4 GHz.",
  "guide.netCatT": "Catálogos",
  "guide.netCat": "Toque num catálogo, passe as páginas com <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">&lt;</span> e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">&gt;</span> e toque num livro para ver autor, formato, tamanho e resumo; <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Buscar</span> abre o teclado. <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Baixar</span> grava o livro em <code>/books/Downloads</code>; depois, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ler agora</span> abre o livro e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Continuar</span> volta ao catálogo. Catálogos seus (do calibre, por exemplo) vão em <code>/.cyd/catalogs.txt</code>: veja o <a href=\"https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/opds.md\">docs/opds.md</a>.",
  "guide.netRecvT": "Receber livros",
  "guide.netRecv": "A tela mostra um endereço e um QR code. Abra no celular ou no computador da mesma rede, arraste arquivos <code>.txt</code> ou <code>.epub</code> para a página e escolha ou crie uma coleção. <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Concluir</span> desliga o Wi-Fi e volta ao Leitor.",
  "guide.layoutTitle": "Margens e entrelinha",
  "guide.layout": "<span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ajustes</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Leitura</span> tem o tamanho da fonte, as cores de leitura, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Margens</span> e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Entrelinha</span> com três níveis cada, <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Justificar</span> e <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Ilustrações</span> (desligue para ver só o texto). Mudar não tira você da página.",
  "guide.setAlt": "Os ajustes de Leitura: Tamanho 17 px, Cores, Margens Larga, Entrelinha Maior e a chave Justificar",
  // quadrinhos
  "nav.comics": "Quadrinhos",
  "comics.title": "Converter quadrinhos e mangás para o cyd-ereader",
  "comics.desc": "Transforma um CBZ ou as imagens das páginas de um quadrinho, mangá ou manhwa num arquivo que o cyd-ereader lê quadro a quadro. Roda no navegador; nada é enviado.",
  "comics.h1": "Converter quadrinhos e mangás",
  "comics.lead": "Transforma um CBZ, ou as imagens das páginas de um capítulo, num arquivo .cydq que o leitor mostra quadro a quadro, deitado, com os balões grandes o bastante para ler. A conversão roda neste navegador: nada é enviado. Para ler, é preciso o firmware 1.2.0 ou mais novo.",
  "comics.own": "<strong>Use os seus quadrinhos.</strong> O cyd-ereader e este site não trazem nenhum. Use arquivos que você tem o direito de ler, como <a href=\"https://www.peppercarrot.com/\">Pepper&amp;Carrot</a> (CC BY 4.0) ou volumes do seu próprio servidor Komga. Arquivos com DRM não convertem.",
  "comics.pickTitle": "1. Escolha o quadrinho",
  "comics.drop": "Solte aqui arquivos .cbz ou .zip, ou as imagens das páginas",
  "comics.dropOr": "ou clique para escolher. Cada CBZ vira um quadrinho; imagens soltas viram um quadrinho, na ordem dos nomes.",
  "comics.listLabel": "Quadrinhos para converter",
  "comics.convTitle": "2. Sentido de leitura e conversão",
  "comics.dir": "Sentido de leitura",
  "comics.dirAuto": "Automático",
  "comics.dirRtl": "Mangá (da direita para a esquerda)",
  "comics.dirLtr": "HQ, manhua (da esquerda para a direita)",
  "comics.dirVertical": "Manhwa, webtoon (rolagem)",
  "comics.convert": "Converter",
  "comics.keep": "Deixe esta aba aberta durante a conversão: um volume de 200 páginas leva alguns minutos e fica com uns 40 a 80 MB.",
  "comics.toCardTitle": "Levar para o leitor",
  "comics.toCard": "Copie o <code>.cydq</code> para <code>/books</code> no cartão microSD, ou para uma pasta de coleção dentro dela. Ou, no aparelho, abra <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Livros por Wi-Fi</span> › <span class=\"cyd-btn\" translate=\"no\" lang=\"pt-BR\">Receber livros por Wi-Fi</span> e solte o arquivo naquela página.",
  "comics.usbTitle": "Por que não pela USB?",
  "comics.usb": "Um volume convertido tem dezenas de megabytes, e a USB passa uns 11 KB por segundo: mais de uma hora por volume.",
  "comics.readTitle": "Leitura",
  "comics.read": "Os terços laterais da tela viram, o meio abre o menu e tocar e segurar mostra a página inteira. Mangá vai da direita para a esquerda, HQ da esquerda para a direita e manhwa rola como uma tira.",
  // 404
  "nf.title": "Página não encontrada — cyd-ereader",
  "nf.desc": "Esta página não existe.",
  "nf.h1": "Página não encontrada",
  "nf.lead": "Não há nada neste endereço. O link pode ser antigo.",
  "nf.home": "OK, ir para o início",
};

// Mensagens geradas pelo JS (as duas línguas).
const MSG = {
  en: {
    "lang.switchTo": "Português (Brasil)",
    "theme.auto": "Theme: automatic (follows the system). Switch to light",
    "theme.light": "Theme: light. Switch to dark",
    "theme.dark": "Theme: dark. Switch to automatic",
    "theme.set.auto": "Automatic theme",
    "theme.set.light": "Light theme",
    "theme.set.dark": "Dark theme",
    "fw.latest": "Version {version} · GPL-3.0",
    "install.version": "Firmware v{version}",
    "install.versionDate": "Firmware v{version} · {date}",
    "install.noVersion": "No firmware published here",
    "send.connecting": "Opening the port…",
    "send.pinging": "Talking to the reader…",
    "send.connected": "Connected: cyd-ereader {build}",
    "send.oldFirmware": "Connected to cyd-ereader {build}, but sending books needs 0.3.0 or newer. Update the firmware on the Install page.",
    "send.noPong": "The board didn't answer. Wake it with a touch (or press RST), make sure cyd-ereader is installed, and connect again.",
    "send.portBusy": "Couldn't open the port. Close other programs that use it (serial monitor, esptool) and try again.",
    "send.portCancelled": "No port selected.",
    "send.disconnected": "Disconnected.",
    "send.lost": "The connection was lost.",
    "send.epubHidden": "EPUB files are saved, but firmware {version} only lists TXT: they show up in the library from 0.4.0.",
    "send.ready": "{n} book(s) ready to send.",
    "send.nothing": "Add at least one .txt or .epub file.",
    "send.needConnect": "Connect the reader to send.",
    "send.sending": "Sending {i} of {n}: {name}",
    "send.cancelling": "Cancelling… the reader discards the partial file in about 10 s.",
    "send.done": "Done: {ok} sent, {fail} failed, {skip} skipped.",
    "send.badCollection": "Collection: at most 4 levels.",
    "file.queued": "Waiting",
    "file.sending": "{pct}% · {speed}/s · {eta} left",
    "file.sendingStart": "Starting…",
    "file.done": "Sent ({size})",
    "file.cancelled": "Cancelled",
    "file.skipped": "Not sent",
    "file.remove": "Remove {name}",
    "file.shortened": "Name shortened to fit the 159-byte path limit.",
    "file.renamed": "Saved as",
    "err.type": "Not a TXT or EPUB file: not added.",
    "err.empty": "Empty file: not added.",
    "err.too-big": "Larger than 16 MB: not added.",
    "err.not-epub": "Not a valid EPUB (it isn't a ZIP file): not added.",
    "err.path-too-long": "The collection name is too long for this file.",
    "warn.drm": "This EPUB has DRM: it won't open on the reader.",
    "warn.maybe-drm": "This EPUB has encrypted parts: it may have DRM and not open.",
    "fail.sem_cartao": "No microSD card in the reader.",
    "fail.livro_aberto": "This book is open on the reader. Go back to the library and try again.",
    "fail.mkdir": "Couldn't create the collection folder.",
    "fail.abrir": "Couldn't create the file on the card.",
    "fail.escrita": "Write error on the card (is it full?).",
    "fail.flush": "Write error on the card (is it full?).",
    "fail.md5": "The file arrived damaged (checksum mismatch). Try again.",
    "fail.timeout": "The transfer stalled.",
    "fail.sem_memoria": "The reader ran out of memory.",
    "fail.remover_antigo": "Couldn't replace the existing book.",
    "fail.renomear": "Couldn't finish saving the book.",
    "fail.busy": "The reader is busy (touch calibration). Finish it and try again.",
    "fail.timeoutNoAnswer": "The reader didn't answer. Is it asleep, or on an old firmware?",
    "fail.unknown-command": "The reader doesn't know the put command: update the firmware to 0.3.0 or newer.",
    "fail.closed": "The connection was lost.",
    "fail.generic": "Failed: {line}",
    "comics.untitled": "Comic",
    "comics.badType": "Not a comic: use .cbz, .zip or page images",
    "comics.noImages": "No page images inside",
    "comics.reading": "Reading the pages…",
    "comics.progress": "Converting page {done} of {total}",
    "comics.progressLeft": "Converting page {done} of {total} · about {min} min left",
    "comics.ready": "Ready · {size} MB",
    "comics.download": "Download .cydq",
    "comics.converting": "Converting {name}…",
    "comics.cancelled": "Cancelled",
    "comics.cancelling": "Cancelling after this page…",
    "comics.done": "{n} converted",
    "report.ok": "{n} sent",
    "report.fail": "{n} failed",
    "report.skip": "{n} not sent",
    "unit.B": "B",
    "unit.KB": "KB",
    "unit.MB": "MB",
  },
  "pt-BR": {
    "lang.switchTo": "English",
    "theme.auto": "Tema: automático (segue o sistema). Mudar para claro",
    "theme.light": "Tema: claro. Mudar para escuro",
    "theme.dark": "Tema: escuro. Mudar para automático",
    "theme.set.auto": "Tema automático",
    "theme.set.light": "Tema claro",
    "theme.set.dark": "Tema escuro",
    "fw.latest": "Versão {version} · GPL-3.0",
    "install.version": "Firmware v{version}",
    "install.versionDate": "Firmware v{version} · {date}",
    "install.noVersion": "Nenhum firmware publicado aqui",
    "send.connecting": "Abrindo a porta…",
    "send.pinging": "Falando com o leitor…",
    "send.connected": "Conectado: cyd-ereader {build}",
    "send.oldFirmware": "Conectado ao cyd-ereader {build}, mas enviar livros exige a 0.3.0 ou mais nova. Atualize o firmware na página Instalar.",
    "send.noPong": "A placa não respondeu. Acorde-a com um toque (ou aperte RST), confira se o cyd-ereader está instalado e conecte de novo.",
    "send.portBusy": "Não foi possível abrir a porta. Feche outros programas que a usem (monitor serial, esptool) e tente de novo.",
    "send.portCancelled": "Nenhuma porta escolhida.",
    "send.disconnected": "Desconectado.",
    "send.lost": "A conexão caiu.",
    "send.epubHidden": "Os EPUBs são gravados, mas o firmware {version} só lista TXT: eles aparecem na biblioteca a partir da 0.4.0.",
    "send.ready": "{n} livro(s) prontos para enviar.",
    "send.nothing": "Adicione pelo menos um arquivo .txt ou .epub.",
    "send.needConnect": "Conecte o leitor para enviar.",
    "send.sending": "Enviando {i} de {n}: {name}",
    "send.cancelling": "Cancelando… o leitor descarta o arquivo parcial em cerca de 10 s.",
    "send.done": "Pronto: {ok} enviados, {fail} com falha, {skip} não enviados.",
    "send.badCollection": "Coleção: no máximo 4 níveis.",
    "file.queued": "Na fila",
    "file.sending": "{pct}% · {speed}/s · faltam {eta}",
    "file.sendingStart": "Começando…",
    "file.done": "Enviado ({size})",
    "file.cancelled": "Cancelado",
    "file.skipped": "Não enviado",
    "file.remove": "Remover {name}",
    "file.shortened": "Nome encurtado para caber no limite de 159 bytes do caminho.",
    "file.renamed": "Gravado como",
    "err.type": "Não é TXT nem EPUB: não foi adicionado.",
    "err.empty": "Arquivo vazio: não foi adicionado.",
    "err.too-big": "Maior que 16 MB: não foi adicionado.",
    "err.not-epub": "Não é um EPUB válido (não é um arquivo ZIP): não foi adicionado.",
    "err.path-too-long": "O nome da coleção é longo demais para este arquivo.",
    "warn.drm": "Este EPUB tem DRM: não vai abrir no leitor.",
    "warn.maybe-drm": "Este EPUB tem partes criptografadas: pode ter DRM e não abrir.",
    "fail.sem_cartao": "Não há cartão microSD no leitor.",
    "fail.livro_aberto": "Este livro está aberto no leitor. Volte à biblioteca e tente de novo.",
    "fail.mkdir": "Não foi possível criar a pasta da coleção.",
    "fail.abrir": "Não foi possível criar o arquivo no cartão.",
    "fail.escrita": "Erro de escrita no cartão (está cheio?).",
    "fail.flush": "Erro de escrita no cartão (está cheio?).",
    "fail.md5": "O arquivo chegou corrompido (soma de verificação diferente). Tente de novo.",
    "fail.timeout": "A transferência travou.",
    "fail.sem_memoria": "Faltou memória no leitor.",
    "fail.remover_antigo": "Não foi possível substituir o livro que já existia.",
    "fail.renomear": "Não foi possível terminar de gravar o livro.",
    "fail.busy": "O leitor está ocupado (calibração do toque). Termine e tente de novo.",
    "fail.timeoutNoAnswer": "O leitor não respondeu. Está dormindo ou com um firmware antigo?",
    "fail.unknown-command": "O leitor não conhece o comando put: atualize o firmware para a 0.3.0 ou mais nova.",
    "fail.closed": "A conexão caiu.",
    "fail.generic": "Falhou: {line}",
    "comics.untitled": "Quadrinho",
    "comics.badType": "Não é um quadrinho: use .cbz, .zip ou as imagens das páginas",
    "comics.noImages": "Nenhuma imagem de página dentro",
    "comics.reading": "Lendo as páginas…",
    "comics.progress": "Convertendo a página {done} de {total}",
    "comics.progressLeft": "Convertendo a página {done} de {total} · faltam uns {min} min",
    "comics.ready": "Pronto · {size} MB",
    "comics.download": "Baixar .cydq",
    "comics.converting": "Convertendo {name}…",
    "comics.cancelled": "Cancelado",
    "comics.cancelling": "Cancelando depois desta página…",
    "comics.done": "{n} convertido(s)",
    "report.ok": "{n} enviados",
    "report.fail": "{n} com falha",
    "report.skip": "{n} não enviados",
    "unit.B": "B",
    "unit.KB": "KB",
    "unit.MB": "MB",
  },
};

let current = "en";
const originals = new WeakMap(); // elemento -> { text?, html?, attrs: {} } em inglês

export function detectLang() {
  try {
    const saved = localStorage.getItem(KEY);
    if (LANGS.includes(saved)) return saved;
  } catch { /* armazenamento bloqueado */ }
  const prefs = navigator.languages?.length ? navigator.languages : [navigator.language || "en"];
  for (const l of prefs) {
    const lower = String(l).toLowerCase();
    if (lower.startsWith("pt")) return "pt-BR";
    if (lower.startsWith("en")) return "en";
  }
  return "en";
}

export const lang = () => current;

/** Texto traduzido; {nome} é trocado por vars.nome. */
export function t(key, vars = {}) {
  const s = MSG[current]?.[key] ?? MSG.en[key] ?? (current === "pt-BR" ? PT[key] : undefined) ?? key;
  return s.replace(/\{(\w+)\}/g, (_, k) => (k in vars ? String(vars[k]) : `{${k}}`));
}

function remember(el) {
  let o = originals.get(el);
  if (!o) {
    o = { attrs: {} };
    originals.set(el, o);
  }
  return o;
}

/** Aplica o idioma atual a `root` (documento inteiro por padrão). */
export function applyI18n(root = document) {
  const pt = current === "pt-BR";
  for (const el of root.querySelectorAll("[data-i18n]")) {
    const o = remember(el);
    if (o.text === undefined) o.text = el.textContent;
    const v = PT[el.dataset.i18n];
    el.textContent = pt && v !== undefined ? v : o.text;
  }
  for (const el of root.querySelectorAll("[data-i18n-html]")) {
    const o = remember(el);
    if (o.html === undefined) o.html = el.innerHTML;
    const v = PT[el.dataset.i18nHtml];
    el.innerHTML = pt && v !== undefined ? v : o.html;
  }
  for (const el of root.querySelectorAll("[data-i18n-attr]")) {
    const o = remember(el);
    for (const pair of el.dataset.i18nAttr.split(",")) {
      const [attr, key] = pair.split("=").map((s) => s.trim());
      if (!(attr in o.attrs)) o.attrs[attr] = el.getAttribute(attr);
      const v = PT[key];
      el.setAttribute(attr, pt && v !== undefined ? v : o.attrs[attr] ?? "");
    }
  }
  document.documentElement.lang = pt ? "pt-BR" : "en";
  // título e descrição do Open Graph acompanham o idioma (para quem compartilha a partir da página)
  const title = document.querySelector("title");
  const desc = document.querySelector('meta[name="description"]');
  for (const m of document.querySelectorAll('meta[property="og:title"], meta[name="twitter:title"]')) m.content = title.textContent;
  for (const m of document.querySelectorAll('meta[property="og:description"], meta[name="twitter:description"]')) m.content = desc?.content ?? "";
}

export function setLang(next, { persist = true } = {}) {
  current = LANGS.includes(next) ? next : "en";
  if (persist) {
    try { localStorage.setItem(KEY, current); } catch { /* ignora */ }
  }
  applyI18n();
  document.dispatchEvent(new CustomEvent("langchange", { detail: { lang: current } }));
}

/** Para os testes: conferir que toda chave usada no HTML existe em PT. */
export const _dictionaries = { PT, MSG };
