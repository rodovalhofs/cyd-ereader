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
  "home.desc": "Firmware livre que transforma a ESP32-2432S028 “Cheap Yellow Display” num leitor de e-books dedicado. Instale pelo navegador e envie livros pela USB.",
  "home.eyebrow": "Firmware livre · ESP32-2432S028",
  "home.h1": "Um leitor de e-books estilo Kindle para a <em>Cheap Yellow Display</em>",
  "home.lead": "Transforme uma placa ESP32 barata, com tela de toque de 2,8\", num aparelho só para leitura. A biblioteca fica no cartão microSD, as páginas viram na hora e o aparelho lembra onde você parou em cada livro.",
  "home.ctaInstall": "Instalar",
  "home.ctaSend": "Enviar livros",
  "home.screensAlt": "Quatro telas do aparelho: uma página de texto nas cores claro, sépia e escuro, e o menu de leitura com brilho, tamanho da fonte e cores",
  "home.wipTitle": "Em desenvolvimento (antes da 1.0).",
  "home.wip": "A leitura de TXT e de EPUB já funciona. Os catálogos e o envio de livros pelo Wi-Fi são novos na 0.7.0.",
  "home.roadmap": "Veja o roteiro",
  "home.featuresEyebrow": "Funcionalidades",
  "home.featuresTitle": "Feito para ler, numa placa que custa menos que um livro",
  "f.fast": "Leitura rápida",
  "f.fast.d": "A página vira em cerca de 20 ms (95% das viradas abaixo de 45 ms, para a frente ou para trás) e um livro abre em cerca de 45 ms, medidos na placa.",
  "f.library": "Sua biblioteca no microSD",
  "f.library.d": "Subpastas viram coleções, e o aparelho retoma cada livro de onde você parou.",
  "f.txt": "TXT em UTF-8 e Windows-1252",
  "f.txt.d": "A codificação é detectada sozinha. EPUB 2 e 3 (sem DRM) são os próximos do roteiro.",
  "f.type": "Tipografia confortável",
  "f.type.d": "Literata para ler, em cinco tamanhos (13 a 22 px), e Noto Sans nos menus. Margens, entrelinha e justificação são ajustáveis, e mudar o tamanho mantém a sua página.",
  "f.colors": "Cores de leitura",
  "f.colors.d": "Claro, sépia ou escuro, a qualquer momento pelo menu de leitura.",
  "f.themes": "Sete temas",
  "f.themes.d": "Clássico, estilos macOS, Windows 10, Windows 7 e Vista, Natal e Noturno, personalizáveis com suas cores e imagens.",
  "f.bright": "Brilho",
  "f.bright.d": "Ajustado à mão ou automaticamente pelo sensor de luz da placa.",
  "f.battery": "Economiza bateria",
  "f.battery.d": "A tela escurece e o aparelho dorme sozinho; um toque acorda na mesma página.",
  "f.usb": "Atualizações e livros pela USB",
  "f.usb.d": "Depois de instalado, atualize o firmware e envie livros do computador sem apertar BOOT nem RST.",
  "home.themesEyebrow": "Temas",
  "home.themesTitle": "Sete visuais para a biblioteca e os menus",
  "home.themesLead": 'Cada tema pode ser personalizado com um <code>theme.txt</code> e imagens suas no cartão microSD. Veja <a href="https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/themes.pt-BR.md">docs/themes.pt-BR.md</a>.',
  "home.themesAlt": "A tela da biblioteca nos sete temas embutidos: Clássico, estilo macOS, estilo Windows 10, estilo Windows 7, estilo Vista, Natal e Noturno",
  "home.themesCaption": "Os estilos são inspirados nesses sistemas; nenhum logotipo ou recurso oficial é usado.",
  "home.needTitle": "Do que você precisa",
  "home.needItem": "Item",
  "home.needNotes": "Observações",
  "home.needBoard": "A versão com duas portas USB (micro-USB e USB-C), tela de 240 × 320 e toque resistivo.",
  "home.needCardName": "Cartão microSD",
  "home.needCard": "FAT32, até 32 GB.",
  "home.needCableName": "Cabo USB com dados",
  "home.needCable": "Cabo USB-C ↔ USB-C não funciona nesta placa; use USB-A ↔ USB-C ou micro-USB.",
  "home.startTitle": "Comece em três passos",
  "home.step1": "Instale o firmware pelo navegador",
  "home.step1d": "Chrome ou Edge num computador, um clique, nada para instalar.",
  "home.step2": "Prepare o cartão microSD",
  "home.step2d": "Crie uma pasta <code>/books/</code>; as subpastas viram coleções.",
  "home.step3": "Envie seus livros",
  "home.step3d": "Copie para o cartão ou envie pela USB por este site.",

  // instalar
  "install.title": "Instale o cyd-ereader pelo navegador",
  "install.desc": "Grave o firmware do cyd-ereader numa placa ESP32-2432S028 pelo Chrome ou Edge, sem instalar nada.",
  "install.eyebrow": "Instalador no navegador",
  "install.h1": "Instalar o firmware",
  "install.lead": "Grave o cyd-ereader na placa direto desta página. Leva cerca de um minuto e não precisa de nenhuma ferramenta.",
  "install.loading": "Procurando a versão mais recente…",
  "install.notes": "Notas da versão",
  "install.button": "Instalar o cyd-ereader",
  "install.unsupportedTitle": "Este navegador não consegue instalar firmware.",
  "install.unsupported": "Abra esta página no Chrome ou no Edge num computador (Windows, macOS, Linux ou ChromeOS).",
  "install.notAllowed": "A instalação precisa de uma página segura (HTTPS).",
  "install.missing": 'Esta cópia do site não tem o firmware publicado. Baixe da <a href="https://github.com/rodovalhofs/cyd-ereader/releases/latest">versão mais recente</a> e grave à mão (abaixo).',
  "install.browser": "<strong>Chrome ou Edge num computador.</strong> Firefox, Safari e celulares não conseguem falar com dispositivos USB a partir de uma página (Web Serial).",
  "install.erase": "<strong>A instalação pode apagar as configurações guardadas na própria placa,</strong> como a calibração do toque: o aparelho vai pedir para calibrar de novo.",
  "install.eraseKeep": "Seus livros, o progresso de leitura e os ajustes no cartão microSD continuam onde estão.",
  "install.stepsTitle": "Passo a passo",
  "install.s1": "Conecte a placa",
  "install.s1d": "Use um cabo USB com dados: USB-A ↔ USB-C ou micro-USB (USB-C ↔ USB-C não funciona nesta placa). Se o computador não reconhecer, instale o driver USB-serial (normalmente CH340).",
  "install.s2": "Clique em Instalar e escolha a porta",
  "install.s2d": "Escolha a porta serial da placa (por exemplo \"USB-SERIAL CH340\", COM3 ou /dev/ttyUSB0) e confirme. Feche outros programas que usem a porta, como um monitor serial.",
  "install.s3": "Não conecta?",
  "install.s3d": "Segure <kbd>BOOT</kbd>, toque em <kbd>RST</kbd>, solte <kbd>BOOT</kbd> e clique em Instalar de novo.",
  "install.s4": "Prepare o cartão microSD",
  "install.s4d": 'Formate em FAT32 (até 32 GB) e crie uma pasta <code>/books/</code>. Subpastas viram coleções. Copie seus livros para lá ou <a href="send.html">envie pela USB</a> depois.',
  "install.s5": "Insira o cartão e ligue",
  "install.s5d": "Na primeira vez, o aparelho pede para calibrar o toque: toque no centro de cada alvo.",
  "install.manualTitle": "Prefere a linha de comando?",
  "install.manual": 'Baixe o <code>cyd-ereader-&lt;versão&gt;.bin</code> da <a href="https://github.com/rodovalhofs/cyd-ereader/releases/latest">versão mais recente</a> e grave no endereço <code>0x0</code> com o esptool:',
  "install.manualPort": "No Linux e no macOS a porta é parecida com /dev/ttyUSB0.",

  // enviar
  "send.title": "Envie livros para o cyd-ereader pela USB",
  "send.desc": "Copie livros TXT e EPUB para o cartão microSD do cyd-ereader pela USB, direto do navegador.",
  "send.eyebrow": "Pela USB, no navegador",
  "send.h1": "Enviar livros para o leitor",
  "send.lead": "Copie arquivos TXT e EPUB para o cartão microSD sem tirá-lo do aparelho. Precisa do firmware 0.3.0 ou mais novo.",
  "send.wifi": "<strong>Prefere o Wi-Fi?</strong> Com o firmware 0.7.0 ou mais novo, abra \"Menu\" › \"Receber livros por Wi-Fi\" no aparelho e visite o endereço que ele mostra, de qualquer navegador na mesma rede (inclusive no celular). É bem mais rápido que a USB e dispensa o cabo.",
  "send.noSerialTitle": "Este navegador não fala com dispositivos USB.",
  "send.noSerial": "Abra esta página no Chrome ou no Edge num computador. Você sempre pode copiar os livros para o microSD com um leitor de cartão.",
  "send.connectTitle": "Conecte o leitor",
  "send.connectHelp": "Ligue a placa neste computador, acorde-a com um toque se a tela estiver apagada e deixe-a na biblioteca ou na tela de leitura.",
  "send.connect": "Conectar",
  "send.disconnect": "Desconectar",
  "send.notConnected": "Não conectado.",
  "send.filesTitle": "Escolha os livros",
  "send.drop": "Solte arquivos .txt ou .epub aqui",
  "send.dropOr": "ou clique para escolher (até 16 MB cada)",
  "send.drm": "<strong>Livros com DRM não abrem</strong> (a maioria dos EPUBs comprados em lojas). Use livros sem DRM, como os do Project Gutenberg ou do Standard Ebooks.",
  "send.listLabel": "Livros a enviar",
  "send.sendTitle": "Escolha a coleção e envie",
  "send.collection": "Coleção (opcional)",
  "send.collectionPh": "Clássicos",
  "send.collectionHelp": "Uma subpasta de /books, criada se precisar. Use / para coleções dentro de coleções (até 4 níveis). Deixe vazio para o nível principal.",
  "send.send": "Enviar",
  "send.cancel": "Cancelar",
  "send.replace": "Um livro com o mesmo nome na mesma coleção é substituído. A transferência é de cerca de 10 KB/s: um livro de 500 KB leva perto de um minuto.",
  "send.reportTitle": "Relatório",
  "send.refresh": "<strong>Para ver os livros novos,</strong> volte à biblioteca no aparelho (ou saia e entre de novo na coleção): a lista é lida outra vez do cartão.",
  "send.log": "Mensagens do aparelho",

  // guia
  "guide.title": "Guia rápido do cyd-ereader",
  "guide.desc": "Como usar o cyd-ereader: virar páginas, abrir o menu, marcadores, ordem da biblioteca, cores de leitura, temas, brilho, dormir e desligar.",
  "guide.eyebrow": "Guia rápido",
  "guide.h1": "Usando o leitor",
  "guide.lead": "Tudo se faz com um toque. Os menus do aparelho estão em português; os nomes entre aspas são os que aparecem na tela.",
  "guide.readTitle": "Durante a leitura",
  "guide.diagram": "A tela é dividida em três faixas verticais: a esquerda volta uma página, o centro abre o menu e a direita avança",
  "guide.zPrev": "Página anterior",
  "guide.zMenu": "Menu",
  "guide.zNext": "Próxima página",
  "guide.r1": "Toque no lado direito para virar a página e no esquerdo para voltar.",
  "guide.r2": "Toque no centro para o menu de leitura: brilho, tamanho da fonte (A− / A+), cores de leitura, marcadores, sumário (EPUB), Biblioteca, Ajustes, Dormir e Desligar. Toque na página acima do menu para fechá-lo.",
  "guide.r4": "O alto do menu mostra quanto do livro você já leu, o capítulo (EPUB) e, quando o relógio estiver acertado, a hora.",
  "guide.r3": "O aparelho lembra a página de cada livro, mesmo depois de desligado.",
  "guide.libTitle": "Biblioteca",
  "guide.lib": "Toque num livro para abrir e numa coleção (pasta) para entrar. \"Subir\" volta um nível e \"Menu\" abre a ordem, os catálogos, o envio pelo Wi-Fi, Ajustes, Diagnóstico, Dormir e Desligar.",
  "guide.libSort": "\"Continuar lendo\", no alto da biblioteca, abre o último livro lido. \"Menu\" › \"Ordem\" ordena os livros por título, pelos lidos mais recentemente (\"Recentes\") ou por autor.",
  "guide.bmTitle": "Marcadores",
  "guide.bm": "No menu de leitura, \"Marcar\" guarda a página atual e \"Desmarcar\" tira o marcador. \"Marcadores\" lista os marcadores com o começo de cada página e onde ela fica no livro; toque num para ir até lá, ou toque em \"Apagar\" e depois nos que quiser remover.",
  "guide.convTitle": "Muitos livros de uma vez",
  "guide.conv": "O conversor no PC prepara de uma vez uma pasta inteira de EPUB, TXT e HTML para o cartão: as subpastas viram coleções, livros quebrados são consertados e TXT em codificações antigas são convertidos. Baixe o <code>cyd-convert</code> na <a href=\"https://github.com/rodovalhofs/cyd-ereader/releases/latest\">versão mais recente</a> e veja o <a href=\"https://github.com/rodovalhofs/cyd-ereader/blob/main/docs/converter.md\">guia do conversor</a> (em inglês).",
  "guide.lookTitle": "Cores e temas",
  "guide.look": "As cores de leitura (claro, sépia, escuro) mudam pelo menu de leitura. O tema da biblioteca fica em \"Ajustes\" › \"Aparência\", com prévia antes de aplicar.",
  "guide.layout": "Margens e entrelinha, com três níveis cada, ficam em \"Ajustes\" › \"Leitura\". Mudar não tira você da página.",
  "guide.brightTitle": "Brilho",
  "guide.bright": "Use a barra do menu de leitura ou ligue o brilho automático em \"Ajustes\" › \"Brilho\".",
  "guide.sleepTitle": "Dormir e desligar",
  "guide.sleep": "\"Dormir\" apaga a tela; um toque acorda na mesma página. O aparelho também escurece e dorme sozinho (tempos em \"Ajustes\" › \"Energia\").",
  "guide.off": "\"Desligar\" dorme até você apertar <kbd>BOOT</kbd> ou <kbd>RST</kbd> na placa; o toque não acorda.",
  "guide.calTitle": "O toque está impreciso?",
  "guide.cal": "Recalibre em \"Ajustes\" › \"Sistema\" › \"Recalibrar o toque\" ou mantenha o dedo na tela ao ligar.",
  "guide.wifiH": "Wi-Fi (firmware 0.7.0)",
  "guide.wifiLead": "O rádio só fica ligado enquanto você usa estas telas. Ao sair, o aparelho reinicia e volta à biblioteca ou à página que você lia.",
  "guide.netTitle": "Conectar",
  "guide.net": "Escolha a sua rede na lista (barras de sinal, cadeado nas protegidas) e digite a senha no teclado da tela (\"Mostrar\" exibe o que foi digitado). Até três redes ficam salvas e conectam sozinhas; \"Salvas\" › \"Esquecer\" apaga uma. Só redes de 2,4 GHz funcionam.",
  "guide.catTitle": "Catálogos",
  "guide.cat": "\"Menu\" › \"Catálogos\" lista o Project Gutenberg (em português e completo) e os catálogos do <code>/.cyd/catalogs.txt</code>. Navegue, busque, abra um livro para ver o resumo e o tamanho e toque em \"Baixar\": ele vai para <code>/books/Downloads</code>. \"Ler agora\" abre na hora.",
  "guide.recvTitle": "Receber livros pelo Wi-Fi",
  "guide.recv": "\"Menu\" › \"Receber livros por Wi-Fi\" mostra um endereço e um QR code. Abra num celular ou computador na mesma rede, solte arquivos <code>.txt</code> ou <code>.epub</code> e escolha a coleção. Toque em \"Concluir\" quando terminar.",
  "guide.privTitle": "Privacidade",
  "guide.priv": "A senha do Wi-Fi fica na memória interna da placa, nunca no cartão. Os catálogos são acessados direto, por HTTPS verificado, e a página de envio só funciona na sua rede local e só grava em <code>/books</code>.",

  // 404
  "nf.title": "Página não encontrada — cyd-ereader",
  "nf.desc": "Esta página não existe.",
  "nf.h1": "Página não encontrada",
  "nf.lead": "A página que você procura não existe ou mudou de lugar.",
  "nf.home": "Ir para o início",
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
    "fw.latest": "Latest firmware: v{version}",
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
    "fw.latest": "Firmware mais recente: v{version}",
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
