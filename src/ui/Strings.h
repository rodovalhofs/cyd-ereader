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
constexpr const char* kDiagShort = "Diag.";
constexpr const char* kUp = "Subir";
constexpr const char* kEmptyFolder = "Nenhum livro nesta coleção.";
constexpr const char* kNoBooksDir = "Crie a pasta /books no cartão e copie seus livros .txt.";
constexpr const char* kListTruncated = "Pasta grande: nem todos os itens couberam.";
constexpr const char* kCollectionMark = "[+] ";
constexpr const char* kPageFmt = "%u/%u";

// Leitura (RF-07..RF-10, RF-48)
constexpr const char* kMenuTitle = "Menu";
constexpr const char* kMenuContinue = "Continuar lendo";
constexpr const char* kMenuLibrary = "Voltar à biblioteca";
constexpr const char* kMenuDiag = "Diagnóstico";
constexpr const char* kMenuSleep = "Dormir";
constexpr const char* kPercentFmt = "%u%%";
constexpr const char* kOpening = "Abrindo...";

// Mensagens de erro previstas (RF-12)
constexpr const char* kErrTitle = "Não foi possível abrir";
constexpr const char* kErrEmptyFile = "O arquivo está vazio.";
constexpr const char* kErrOpenFile = "O arquivo não pôde ser aberto.";
constexpr const char* kErrReadSd = "Falha de leitura do cartão.";
constexpr const char* kErrFontMissing = "Fonte de leitura ausente: copie data/fonts/*.vlw para /.cyd/fonts/.";
constexpr const char* kErrFontBad = "Fonte de leitura inválida ou sem memória.";
constexpr const char* kErrNoMemory = "Memória insuficiente.";
constexpr const char* kErrUnsupported = "Formato não suportado nesta versão.";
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
constexpr const char* kSecTimes = "Tempos (ms)";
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
constexpr const char* kLblStatsHdr = "últ / p95 / máx";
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
constexpr const char* kBtnPrecision = "Teste de precisão";
constexpr const char* kBtnAutoTurn = "Virada automática";
constexpr const char* kNeedOpenBook = "Abra um livro antes (menu de leitura > Diagnóstico).";
constexpr const char* kAutoTurnRunning = "Virada automática: toque para parar";

constexpr const char* kColorRed = "Vermelho";
constexpr const char* kColorGreen = "Verde";
constexpr const char* kColorBlue = "Azul";
constexpr const char* kColorWhite = "Branco";
constexpr const char* kColorBlack = "Preto";
constexpr const char* kTapToContinue = "Toque para continuar";

constexpr const char* kPrecisionHint = "Toque no centro do alvo";
constexpr const char* kPrecisionResultFmt = "Acertos: %u/%u (meta: 19/20)";

}  // namespace cyd::ui::str
