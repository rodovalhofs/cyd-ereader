// Todos os textos de interface, em PT-BR (RNF-11). Nenhum texto de tela fica fora deste arquivo.
#pragma once

namespace cyd::ui::str {

// Geral
constexpr const char* kAppName = "cyd-ereader";
constexpr const char* kVersion = "Versão";
constexpr const char* kOk = "OK";
constexpr const char* kBack = "Voltar";
constexpr const char* kPrevPage = "<";
constexpr const char* kNextPage = ">";
constexpr const char* kYes = "sim";
constexpr const char* kNo = "não";
constexpr const char* kStarting = "Iniciando...";

// Cartão (RF-03)
constexpr const char* kInsertCard = "Insira o cartão microSD";
constexpr const char* kInsertCardHint = "Cartão ausente ou ilegível (FAT32).";
constexpr const char* kRetry = "Tentar de novo";

// Biblioteca (RF-04)
constexpr const char* kLibrary = "Biblioteca";
constexpr const char* kMenuShort = "Menu";
constexpr const char* kUp = "Subir";
constexpr const char* kEmptyFolder = "Nenhum livro nesta coleção.";
constexpr const char* kNoBooksDir = "Crie a pasta /books no cartão e copie seus livros .txt ou .epub.";
constexpr const char* kListTruncated = "Pasta grande: nem tudo aparece.";
// Item que a biblioteca não abre (aviso na barra de título; cabe nos 174 px do Aqua).
constexpr const char* kTooDeep = "Níveis demais (máx. 4)";
constexpr const char* kPathTooLong = "Nome longo demais";
constexpr const char* kPageFmt = "%u/%u";
// Fase 5 (issue #21): "Continuar lendo" e ordem da biblioteca
constexpr const char* kContinueReading = "Continuar lendo";
constexpr const char* kSortFmt = "Ordem: %s";
constexpr const char* kSortTitle = "Ordenar por";
constexpr const char* kSortByTitle = "Título";
constexpr const char* kSortByRecent = "Recentes";
constexpr const char* kSortByAuthor = "Autor";
constexpr const char* kReadMark = "Lido";  // livro lido até o fim (issue #25), na 2ª linha da biblioteca

// Leitura (RF-07..RF-10, RF-48)
constexpr const char* kMenuTitle = "Menu";
constexpr const char* kMenuDiag = "Diagnóstico";
constexpr const char* kMenuSleep = "Dormir";
constexpr const char* kMenuPowerOff = "Desligar";
constexpr const char* kMenuSettings = "Ajustes";
constexpr const char* kMenuLibraryShort = "Biblioteca";
constexpr const char* kMenuBrightness = "Brilho";
constexpr const char* kFontDown = "A-";
constexpr const char* kFontUp = "A+";
constexpr const char* kFontPxFmt = "%u px";
constexpr const char* kMenuClose = "Fechar";
constexpr const char* kPowerOffTitle = "Desligado";
constexpr const char* kPowerOffText = "Para ligar, aperte o botão BOOT ou o RST da placa.";
constexpr const char* kPercentFmt = "%u%%";
constexpr const char* kOpening = "Abrindo...";

// Fim do livro (issue #25)
constexpr const char* kBookEndTitle = "Fim do livro";
constexpr const char* kBookEndRestart = "Recomeçar";
constexpr const char* kBookEndNext = "Próximo";

// EPUB (fase 2c, issue #12): sumário, preparação do cache e capítulos indisponíveis (RF-17, RF-20)
constexpr const char* kMenuToc = "Sumário";
constexpr const char* kTocTitle = "Sumário";
constexpr const char* kTocEmpty = "Este livro não tem capítulos.";
constexpr const char* kChapterFmt = "Capítulo %u";
constexpr const char* kChapterShortFmt = "Cap. %u";
constexpr const char* kMenuHeadSep = " · ";
constexpr const char* kPreparingBook = "Preparando o livro...";
constexpr const char* kPreparingChapter = "Preparando o capítulo...";
constexpr const char* kPreparingHint = "Só na primeira vez: depois abre na hora.";
constexpr const char* kChapterSkippedFmt = "Capítulo %u indisponível: pulado";
constexpr const char* kChapterTooLargeFmt = "Capítulo %u grande demais: pulado";
constexpr const char* kUntitled = "(sem título)";

// Marcadores (fase 5, issue #21)
constexpr const char* kMenuMark = "Marcar";
constexpr const char* kMenuUnmark = "Desmarcar";
constexpr const char* kMenuBookmarks = "Marcadores";
constexpr const char* kBookmarksTitle = "Marcadores";
constexpr const char* kBookmarksDeleteTitle = "Apagar: toque no x";
constexpr const char* kBookmarksEmpty = "Nenhum marcador. No menu de leitura, toque em Marcar para guardar a página.";
constexpr const char* kBookmarksDelete = "Apagar";
constexpr const char* kBookmarksDone = "Pronto";
constexpr const char* kBookmarksFull = "Limite de marcadores atingido";
constexpr const char* kBookmarkCover = "Capa";
constexpr const char* kBookmarkNoText = "(página sem texto)";

// Configurações (fase 2b). "Ajustes" em toda a interface: "Configurações" não cabe no botão do menu de leitura.
constexpr const char* kSettingsTitle = "Ajustes";
constexpr const char* kSecBrightness = "Brilho";
constexpr const char* kSecReading = "Leitura";
constexpr const char* kSecAppearance = "Aparência";
constexpr const char* kSecPower = "Energia";
constexpr const char* kSecSystemCfg = "Sistema";
constexpr const char* kSecSound = "Sons e vibração";
constexpr const char* kLblSound = "Sons";
constexpr const char* kLblVolume = "Volume";
constexpr const char* kLblVibe = "Vibração";
constexpr const char* kLblStrength = "Força";
constexpr const char* kLblPageCue = "Páginas";
constexpr const char* kLblTapCue = "Toques";
constexpr const char* kStrengthNames[3] = {"Fraca", "Média", "Forte"};
constexpr const char* kReadingCueNames[4] = {"Nada", "Som", "Vibrar", "Os dois"};
constexpr const char* kBtnTest = "Testar";
constexpr const char* kLblLevel = "Nível";
constexpr const char* kLblLevelHere = "Brilho nesta luz";
constexpr const char* kLblVersion = "Versão";
constexpr const char* kLblLdr = "Sensor de luz";
constexpr const char* kLblAuto = "Automático (sensor de luz)";
constexpr const char* kLblSensorNow = "Luz ambiente (sensor): %u";
constexpr const char* kBtnResetAuto = "Recomeçar ajuste";
constexpr const char* kHintAuto = "Ajuste o controle onde estiver: o automático aprende.";
constexpr const char* kLblFontSize = "Tamanho";
constexpr const char* kLblColors = "Cores";
constexpr const char* kLblMargins = "Margens";
constexpr const char* kLblSpacing = "Entrelinha";
constexpr const char* kLblJustify = "Justificar";
constexpr const char* kLblIllustrations = "Ilustrações";
constexpr const char* kImagePlaceholder = "[imagem]";  // ilustração que não pôde ser desenhada
constexpr const char* kMarginNames[3] = {"Estreita", "Média", "Larga"};  // store::kMarginLevels
constexpr const char* kSpacingNames[3] = {"Menor", "Normal", "Maior"};   // store::kSpacingLevels
constexpr const char* kColorTheme = "Tema";
constexpr const char* kColorLight = "Claro";
constexpr const char* kColorSepia = "Sépia";
constexpr const char* kColorDark = "Escuro";
constexpr const char* kLblTheme = "Tema";
constexpr const char* kLblPreview = "Prévia";
constexpr const char* kPreviewItem = "Dom Casmurro";
constexpr const char* kPreviewButton = "Botão";
constexpr const char* kBtnApply = "Aplicar";
constexpr const char* kLblDimAfter = "Escurecer após";
constexpr const char* kLblOffAfter = "Apagar após";
constexpr const char* kLblSleepAfter = "Dormir após";
// Explicação embaixo dos três tempos (o que cada um faz e como voltar).
constexpr const char* kPowerHelp =
    "Sem uso, a tela escurece e depois apaga; um toque acende. Do sono, acorda com toque ou BOOT.";
constexpr const char* kNever = "nunca";
constexpr const char* kSecondsFmt = "%u s";
constexpr const char* kMinutesFmt = "%u min";
constexpr const char* kBtnDiagnostic = "Diagnóstico";
constexpr const char* kBtnRecalibrateTouch = "Recalibrar o toque";
constexpr const char* kLblBattery = "Bateria";
constexpr const char* kBatteryNone = "não detectada";
constexpr const char* kBatteryFmt = "%u,%02u V  %u%%";
constexpr const char* kLblFontSource = "Fonte";
constexpr const char* kMinus = "-";
constexpr const char* kPlus = "+";
constexpr const char* kPctFmt = "%u%%";
constexpr const char* kComicPosFmt = "Página %u de %u · %u%%";  // menu do quadrinho
constexpr const char* kComicNext = "Avança";                       // dica na 1ª tela (zonas de toque)
constexpr const char* kComicPrev = "Volta";
constexpr const char* kComicMenu = "Menu";
constexpr const char* kComicHold = "Segure: página inteira";

// Mensagens de erro previstas (RF-12)
constexpr const char* kErrTitle = "Não foi possível abrir";
constexpr const char* kErrEmptyFile = "O arquivo está vazio.";
constexpr const char* kErrOpenFile = "O arquivo não pôde ser aberto.";
constexpr const char* kErrReadSd = "Falha de leitura do cartão.";
constexpr const char* kErrFontMissing = "Fonte de leitura ausente: copie data/fonts/*.vlw para /.cyd/fonts/.";
constexpr const char* kErrFontBad = "Fonte de leitura inválida ou sem memória.";
constexpr const char* kErrNoMemory = "Memória insuficiente.";
constexpr const char* kErrUnsupported = "Formato não suportado nesta versão.";
constexpr const char* kErrDrm = "Livro protegido por DRM: não é possível abrir.";
constexpr const char* kErrEpubInvalid = "EPUB inválido ou corrompido.";
constexpr const char* kErrNoChapters = "Nenhum capítulo deste livro pôde ser lido.";
constexpr const char* kProblemTitle = "Reinício inesperado";
constexpr const char* kProblemText = "O último livro aberto foi marcado como problemático e não foi reaberto.";

// Calibração (RF-02)
constexpr const char* kCalTitle = "Calibração do toque";
constexpr const char* kCalHint = "Toque com precisão no centro de cada alvo, nos quatro cantos.";
constexpr const char* kCalStart = "Toque na tela para começar.";
constexpr const char* kCalHoldHint = "Mantenha o toque na tela ao ligar para recalibrar.";

// Diagnóstico (RF-11, §16.7)
constexpr const char* kDiagTitle = "Diagnóstico";
constexpr const char* kSecSystem = "Sistema";
constexpr const char* kSecDisplay = "Tela";
constexpr const char* kSecTouch = "Toque";
constexpr const char* kSecSd = "Cartão SD";
constexpr const char* kSecHeap = "Heap";
constexpr const char* kSecTimes = "Tempos";
constexpr const char* kSecEnergy = "Energia";
constexpr const char* kSecAutoTurn = "Virada automática";

constexpr const char* kLblFirmware = "Firmware";
constexpr const char* kLblReadingFont = "Fonte de leitura";
constexpr const char* kFontNone = "nenhuma";
constexpr const char* kLblReset = "Último reset";
constexpr const char* kLblUptime = "Ligado há";
constexpr const char* kLblCore = "Core Arduino";
constexpr const char* kLblPanel = "Painel";
constexpr const char* kLblPanelId = "ID lido";
constexpr const char* kLblForced = "Perfil forçado";
constexpr const char* kLblRotation = "Rotação";
constexpr const char* kLblSpi = "SPI";
constexpr const char* kLblBands = "Faixas";
constexpr const char* kLblCalibrated = "Calibração";
constexpr const char* kLblCardType = "Tipo";
constexpr const char* kLblCapacity = "Capacidade";
constexpr const char* kLblFree = "Livre";
constexpr const char* kLblFreq = "Frequência";
constexpr const char* kLblHeapNow = "Agora";
constexpr const char* kLblBoot = "Boot";
constexpr const char* kLblOpen = "Abertura";
constexpr const char* kLblTurn = "Virada";
constexpr const char* kLblLayout = "Layout";
constexpr const char* kLblDraw = "Desenho";
constexpr const char* kLblSend = "Envio";
constexpr const char* kLblStatsHdr = "ms: últ / p95 / máx";
constexpr const char* kLblBacklight = "Backlight";
constexpr const char* kLblPowerState = "Estado";
constexpr const char* kLblAdc = "ADC GPIO35";
constexpr const char* kLblCell = "Célula";
constexpr const char* kLblBatteryOff = "bateria.instalada=0";
constexpr const char* kLblRestarts = "Reinícios anormais";
constexpr const char* kLblTurns = "Viradas";

constexpr const char* kStateActive = "ativo";
constexpr const char* kStateDimmed = "escurecido";
constexpr const char* kStateOff = "tela apagada";
constexpr const char* kStateSleep = "sono profundo";

constexpr const char* kBtnColorTest = "Teste de cores";
constexpr const char* kBtnRecalibrate = "Recalibrar";
constexpr const char* kBtnPrecision = "Testar precisão";  // "Teste de precisão" não cabe na metade do gel
constexpr const char* kPrecisionTitle = "Teste de precisão";
constexpr const char* kBtnAutoTurn = "Virada automática";
constexpr const char* kNeedOpenBook = "Abra um livro e entre por Ajustes > Sistema > Diagnóstico.";
constexpr const char* kMoreLabel = "…";
constexpr const char* kMoreHeapFmt = "+%u (comando heap)";
constexpr const char* kAutoTurnRunning = "Virada automática: toque para parar";

constexpr const char* kColorRed = "Vermelho";
constexpr const char* kColorGreen = "Verde";
constexpr const char* kColorBlue = "Azul";
constexpr const char* kColorWhite = "Branco";
constexpr const char* kColorBlack = "Preto";
constexpr const char* kTapToContinue = "Toque para continuar";

constexpr const char* kPrecisionHint = "Toque no centro do alvo";
constexpr const char* kPrecisionResultFmt = "Acertos: %u/%u (meta: 19/20)";

// Modo rede (fase 3, ADR-0009): Wi-Fi, catálogos OPDS e envio de livros pelo Wi-Fi (RF-22..RF-27)
constexpr const char* kMenuCatalogs = "Catálogos";
constexpr const char* kMenuReceive = "Receber livros por Wi-Fi";
constexpr const char* kMenuWifiBooks = "Livros por Wi-Fi";  // menu da biblioteca: abre a Rede no painel Wi-Fi
constexpr const char* kNetTitle = "Rede";
constexpr const char* kNetPreparing = "Preparando a rede...";
constexpr const char* kNetScanning = "Procurando redes Wi-Fi...";
constexpr const char* kNetConnectingFmt = "Conectando a %s...";
constexpr const char* kNetWifiTitle = "Redes Wi-Fi";
constexpr const char* kNetNoNetworks = "Nenhuma rede encontrada. Toque em Buscar.";
constexpr const char* kNetSavedMark = "salva";
constexpr const char* kNetSavedTitle = "Redes salvas";
constexpr const char* kNetNoSaved = "Nenhuma rede salva.";
constexpr const char* kNetForget = "Esquecer";
constexpr const char* kNetScan = "Buscar";
constexpr const char* kNetSaved = "Salvas";
constexpr const char* kNetExit = "Sair";
constexpr const char* kNetCancel = "Cancelar";
constexpr const char* kNetPasswordFmt = "Senha de %s";
constexpr const char* kNetShow = "Mostrar";
constexpr const char* kNetHide = "Ocultar";
constexpr const char* kNetFailWrongPass = "Senha incorreta para %s.";
constexpr const char* kNetFailNotFound = "A rede %s não foi encontrada.";
constexpr const char* kNetFailTimeout = "A rede %s não respondeu.";
constexpr const char* kNetFailOther = "Não foi possível conectar a %s.";
constexpr const char* kNetLost = "A conexão Wi-Fi caiu. Reconectando...";
constexpr const char* kNetInfoTitle = "Wi-Fi";
constexpr const char* kNetChange = "Trocar rede";
constexpr const char* kNetClockFmt = "Hora: %s";
constexpr const char* kNetLeaving = "Voltando ao Leitor...";
// Troca de firmware (0.7.0): o Leitor e a Rede são dois apps na mesma placa.
constexpr const char* kNetOpening = "Abrindo a Rede...";
constexpr const char* kNetNeedCalibration = "O toque não está calibrado. Voltando ao Leitor para calibrar...";
constexpr const char* kNetNeedCard = "Sem cartão microSD: a Rede grava os livros nele. Voltando ao Leitor...";
constexpr const char* kNetAppTitle = "Rede";
constexpr const char* kNetAppMissing =
    "O firmware Rede não está instalado nesta placa. Grave a versão completa (Leitor e Rede) pelo site ou pela "
    "USB.";
constexpr const char* kNetAppInvalid =
    "O firmware Rede está com defeito (gravação interrompida?). Grave a Rede de novo pela serial ou pela USB.";
constexpr const char* kReaderMissing =
    "O Leitor não está disponível nesta placa (ausente ou com defeito). Grave o Leitor pela serial ou pela USB; "
    "toque na tela para tentar de novo.";
constexpr const char* kNetNoMemory = "Memória insuficiente para a rede.";
constexpr const char* kNetWifiFail = "O Wi-Fi não iniciou.";

constexpr const char* kCatTitle = "Catálogos";
constexpr const char* kCatEmpty = "Nenhum catálogo. Edite /.cyd/catalogs.txt no cartão.";
constexpr const char* kCatLoading = "Carregando...";
constexpr const char* kCatEmptyFeed = "Nada nesta página do catálogo.";
// OPDS 2: publicações só por empréstimo, PDF, áudio ou DRM não entram na lista.
constexpr const char* kCatNoDownloadPage = "Nada para baixar aqui: os livros desta página não têm .epub nem .txt direto.";
constexpr const char* kCatSearch = "Buscar";
constexpr const char* kCatSearchFmt = "Buscar em %s";
constexpr const char* kCatMore = "Mais";
constexpr const char* kCatNav = "Rede";
constexpr const char* kCatBook = "Livro";
constexpr const char* kCatDownload = "Baixar";
constexpr const char* kCatSizeFmt = "%s · %s";
constexpr const char* kCatNoDownload = "Sem arquivo para baixar (só .epub ou .txt).";
constexpr const char* kCatDownloading = "Baixando";
constexpr const char* kCatDoneTitle = "Livro baixado";
constexpr const char* kCatDoneFmt = "Salvo em %s";
constexpr const char* kCatReadNow = "Ler agora";
constexpr const char* kCatContinue = "Continuar";
constexpr const char* kCatOfFmt = "%s de %s";
constexpr const char* kCatErrTitle = "Ocorreu um erro";
constexpr const char* kCatRetry = "Tentar de novo";

// Erros de rede (RF-27): netmode::ErrorKind
constexpr const char* kErrNetNoWifi = "Sem conexão Wi-Fi.";
constexpr const char* kErrNetDns = "Endereço não encontrado (DNS). Confira a URL do catálogo.";
constexpr const char* kErrNetConnect = "O servidor não respondeu ou recusou a conexão.";
constexpr const char* kErrNetTls = "A conexão segura (TLS) falhou: certificado inválido ou memória insuficiente.";
constexpr const char* kErrNetTimeout = "O servidor demorou demais para responder.";
constexpr const char* kErrNetNotFound = "Página não encontrada no servidor (HTTP 404).";
constexpr const char* kErrNetDenied = "O catálogo exige login (HTTP 401/403).";
constexpr const char* kErrNetClient = "O servidor recusou o pedido (HTTP 4xx).";
constexpr const char* kErrNetServer = "Erro no servidor do catálogo (HTTP 5xx). Tente mais tarde.";
constexpr const char* kErrNetBadUrl = "Endereço inválido ou não suportado.";
constexpr const char* kErrNetRedirect = "Redirecionamento inválido ou inseguro.";
constexpr const char* kErrNetContent = "Resposta inesperada (não é um catálogo OPDS ou um EPUB).";
constexpr const char* kErrNetTooLarge = "Arquivo grande demais.";
constexpr const char* kErrNetCardFull = "Cartão cheio ou falha de escrita.";
constexpr const char* kErrNetIncomplete = "A conexão caiu no meio. Tente de novo.";
constexpr const char* kErrNetCancelled = "Cancelado.";

constexpr const char* kRecvTitle = "Receber livros";
constexpr const char* kRecvWaiting = "Aguardando arquivos...";
constexpr const char* kRecvReceivingFmt = "Recebendo %s";
constexpr const char* kRecvCountFmt = "Recebidos: %u";
constexpr const char* kRecvFailFmt = "%s: falhou (%s)";
constexpr const char* kRecvDone = "Concluir";
constexpr const char* kRecvServerFail = "O servidor de envio não iniciou.";

// Rede: mensagens (revisão #41)
constexpr const char* kRecvHintShort = "Abra no navegador, na mesma rede:";  // cabe nos 232 px (a fonte pequena)
// Motivo da falha de um envio (recv::UploadError), no "%s: falhou (%s)".
constexpr const char* kRecvErrRequest = "pedido inválido";
constexpr const char* kRecvErrEmpty = "arquivo vazio";
constexpr const char* kRecvErrName = "nome inválido";
constexpr const char* kRecvErrFormat = "só .txt ou .epub";
constexpr const char* kRecvErrCollection = "coleção inválida";
constexpr const char* kRecvErrNameTaken = "nome já usado";
constexpr const char* kRecvErrTooLarge = "grande demais";
constexpr const char* kRecvErrCardFull = "cartão cheio";
constexpr const char* kRecvErrCard = "erro no cartão";
constexpr const char* kRecvErrIncomplete = "envio interrompido";
constexpr const char* kRecvErrBusy = "aparelho ocupado";

}  // namespace cyd::ui::str
