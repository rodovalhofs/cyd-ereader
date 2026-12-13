// Leitura de TXT e EPUB (RF-05..RF-10, RF-14..RF-20, RF-48): sessão, zonas de toque, menu, sumário e progresso
// com troca segura. EPUB (fase 2c): um capítulo por vez (ui::EpubBook), virada atravessando capítulos,
// percentual do livro inteiro, hifenização pelo idioma do livro (TXT: português).
#pragma once
#include <stdint.h>

#include <memory>
#include <optional>

#include "core/Status.h"
#include "flow/TxtFlow.h"
#include "hyphen/Liang.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"
#include "reader/ProgressSaver.h"
#include "reader/ReaderSession.h"
#include "reader/ResizeAnchor.h"
#include "reader/TapGate.h"
#include "store/BookId.h"
#include "store/Bookmarks.h"
#include "store/FileSystem.h"
#include "ui/BookmarkView.h"
#include "ui/EpubBook.h"
#include "ui/Illustrations.h"
#include "ui/PageRenderer.h"
#include "ui/TocView.h"
#include "ui/UiContext.h"

namespace cyd::ui {

// Divisão de uma virada (µs): layout (ReaderSession), cache de texto da página, desenho, envio por DMA.
// EPUB: chapter = a virada atravessou capítulos (layoutUs inclui abrir o próximo e, se não estava pronto,
// convertê-lo: convUs).
struct TurnTimes {
  uint32_t layoutUs = 0, textUs = 0, drawUs = 0, sendUs = 0;
  uint32_t convUs = 0;
  bool chapter = false;
  uint32_t totalUs() const { return layoutUs + textUs + drawUs + sendUs; }
};

// Divisão da abertura de um livro (µs) — bancada serial (issue #3).
struct OpenTimes {
  uint32_t idUs = 0;      // abrir o arquivo + ler o começo + BookId
  uint32_t progUs = 0;    // progress.txt + meta.txt
  uint32_t detectUs = 0;  // amostra + codificação/parágrafo + gravar meta.txt (só na 1ª abertura)
  uint32_t guardUs = 0;   // guarda de boot na NVS
  uint32_t indexUs = 0;   // EPUB: ler o book.idx (ou indexar o livro, na 1ª abertura, com a miniatura da capa)
  uint32_t convUs = 0;    // EPUB: converter o capítulo de abertura (0 se já estava no cache)
  TurnTimes first;        // layout (openAt) + cache + desenho + envio da 1ª página
  uint32_t lastUs = 0;    // last.txt (depois da 1ª página; só grava se mudou)
  uint32_t totalUs = 0;
};

class ReaderScreen {
 public:
  static constexpr size_t kPathMax = 160;
  static constexpr size_t kFlowBufBytes = 4096;  // arquitetura §5.1

  // Normal: leitura. Bench: bancada serial — não grava NADA do estado de leitura (progresso, last.txt).
  // Restore: reabre o livro que estava aberto antes da bancada, na mesma posição, sem regravar o progresso
  // (já gravado ao fechar) nem o last.txt.
  enum class OpenMode : uint8_t { Normal, Bench, Restore };

  explicit ReaderScreen(UiContext& ctx);

  // Abre o livro e desenha a 1ª página (na posição salva, ou em `pos` se useOffset; TXT: pos.chapter = 0). Em erro previsto,
  // devolve o Status e a mensagem PT-BR em errMsg (RF-12). Grava a guarda de boot e o último livro.
  // refuseProblem (aberturas automáticas: retomada do sono, último livro): livro com problema=1 no
  // progress.txt não abre (RNF-08) -> Unsupported. Aberto pela biblioteca, abre e mantém a marca.
  // O meta.txt (codificação/parágrafo detectados, cache derivado do arquivo) é gravado em qualquer modo.
  // EPUB: 1ª abertura indexa e converte o capítulo com progresso na tela; DRM/EPUB inválido -> mensagem.
  Status open(const char* path, bool useOffset, reader::Position pos, const char** errMsg,
              bool refuseProblem = false, OpenMode mode = OpenMode::Normal);
  void close();  // grava o progresso pendente (exceto na bancada), apaga a guarda de boot e fecha o arquivo
  bool isOpen() const { return kind_ != Kind::None && session_.has_value(); }
  bool isEpub() const { return kind_ == Kind::Epub; }

  // Redesenha a página atual (fecha o menu). IoError: o App leva à tela de erro. Voltando de outra tela,
  // use applySettings (repagina se o layout mudou nas configurações).
  Status redraw();
  // tapMs = instante em que o toque foi solto (tempo de virada).
  Nav onTap(int16_t x, int16_t y, uint32_t tapMs);
  // Tocar e segurar (issue #45): sobre uma ilustração da página, mostra a imagem em tela cheia (o próximo toque
  // volta à página). true = tratado (a soltura não pode virar a página).
  bool onHold(int16_t x, int16_t y);
  // Grava o progresso quando o ProgressSaver mandar. idle (tela de leitura, sem toque): com a página parada
  // há kBackPrefetchDelayMs, calcula UMA página anterior por chamada (ReaderSession::extendBack) até haver
  // kBackPrefetchPages no histórico — voltar logo depois de abrir o livro não paga o pageBackward.
  void tick(uint32_t nowMs, bool idle = false);
  static constexpr uint32_t kBackPrefetchDelayMs = 300;
  static constexpr uint16_t kBackPrefetchPages = 2;  // voltar 1 ou 2 páginas; repõe 1 por pausa
  void flushProgress();

  // Virada automática: avança uma página (no fim, volta ao início). IoError se o cartão falhar.
  Status autoTurnStep();
  // Bancada: uma virada sem toque, com a divisão dos tempos. End na 1ª/última página (nada muda). EPUB: atravessa
  // capítulos e deixa a tarefa preparar o seguinte, como na leitura.
  Status benchTurn(bool forward, TurnTimes& out);
  const OpenTimes& lastOpenTimes() const { return openTimes_; }
  // Captura (comando "shot"): desenha a faixa k da página atual (e o menu, se aberto) no buffer da captura.
  void drawCaptureBand(uint8_t k);
  // Repagina a partir da âncora (fase 2b) com a fonte/layout atuais das configurações e redesenha. Usado
  // depois de trocar o tamanho da fonte, as margens, o espaçamento ou a memória da fonte (comando "fonte").
  // maxY: como em PageRenderer::render (menu aberto embaixo). IoError: o App leva à tela de erro.
  Status relayout(uint16_t maxY = 0xFFFF);
  // Volta das configurações: repagina só se algo do layout mudou (tamanho, margens, espaçamento,
  // justificar, recuo ou a fonte carregada); senão só redesenha (as cores podem ter mudado).
  Status applySettings();
  bool menuOpen() const { return menuOpen_; }
  // A/B do desenho de glifos (comando "glifos"): rápido (padrão) ou drawChar da LovyanGFX.
  void setFastGlyphs(bool on) { renderer_.setFastGlyphs(on); }
  bool fastGlyphs() const { return renderer_.fastGlyphs(); }

  // Marcadores (fase 5, issue #21): os mesmos caminhos do menu, para o console (bm add|list|go|del). Fecham o
  // menu/sumário/marcadores e trabalham na página atual. index: posição na lista (0..), na ordem do livro.
  // addBookmark: already = a página já tinha marcador (nada muda); NoMemory = lista cheia.
  Status addBookmark(bool& already);
  Status loadBookmarkList(store::BookmarkList& out);
  Status goToBookmark(uint8_t index);
  Status deleteBookmark(uint8_t index);

  // Fim do livro (issue #25). goToEnd: última página (console "fim"); restart: 1ª página, com o progresso já
  // gravado; markFinished: o livro entra no catálogo como lido (grava o progresso pendente antes).
  Status goToEnd();
  Status restart();
  void markFinished();
  void bookTitle(char* out, size_t cap) const;  // EPUB: título dos metadados; senão o nome do arquivo
  const char* bookAuthor() const;               // EPUB: autor dos metadados; TXT: ""
  bool hasCover();                              // EPUB com cover.jpg no cache

  const char* path() const { return path_; }
  store::BookId bookId() const { return id_; }
  uint32_t offset() const;
  reader::Position position() const;  // capítulo (EPUB) + deslocamento do início da página
  const char* lastError() const { return err_; }

 private:
  Status turn(bool forward, uint32_t tapMs);
  Status step(bool forward, TurnTimes& t);  // layout + desenho, sem métricas de toque
  Status renderCurrent(TurnTimes& t);       // cache de texto (se preciso) + desenho; registra as métricas
  void saveLastBook();
  void drawMenu();
  void drawMenuSize();    // linha A-/tamanho/A+/cores do menu
  void drawMenuBright();  // linha do brilho do menu
  Nav menuTap(int16_t x, int16_t y);
  Nav closeMenu();        // redesenha a página inteira e pede para gravar os ajustes, se mudaram
  Status changeFontSize(int dir);
  void noteLayout();      // guarda a assinatura do layout usado (applySettings compara)
  void saveProgressNow();
  void buildParams();
  // EPUB: abre o capítulo ch (ou o próximo disponível na direção dir, pulando os indisponíveis e os vazios) e a
  // sessão nele: no fim (atEnd) ou em off. End: nenhum capítulo disponível nessa direção.
  Status enterChapter(int ch, int dir, bool atEnd, flow::Offset off, uint32_t* convUs);
  Status crossChapter(bool forward, TurnTimes& t);  // virada além do fim/início do capítulo
  Status goToChapter(uint16_t ch, uint32_t fragment);  // salto pelo sumário (fragment: âncora #id, 0 = início)
  // Salto para (capítulo, deslocamento) — sumário e marcadores. TXT: ch ignorado. Desenha a página.
  Status goToPosition(uint16_t ch, uint32_t off);
  Status showJump(Status st);  // depois de um salto: desenha a página nova (ou registra o erro)
  // Marcadores: a página atual tem marcador? / liga-desliga o marcador da página (added: true se marcou).
  // NoMemory: lista cheia (ou sem RAM para carregá-la).
  bool pageMarked();
  Status toggleMark(bool& added);
  Status goToMark(const store::Bookmark& b);
  uint32_t flowVersionNow() const;                  // EPUB: epub::kFlowVersion; TXT: 0
  void chapterLabel(char* out, size_t cap);         // EPUB: entrada do sumário (ou "Cap. N"); TXT: ""
  void pageSnippet(char* out, size_t cap);          // começo do texto da página (lido do fluxo)
  void closeOverlays();                             // fecha menu, sumário e marcadores (sem redesenhar)
  void touchCatalogNow();                           // catálogo da biblioteca: este livro foi lido agora
  void drawMenuTitle();
  void drawMenuMark();
  void drawCoverPage(lgfx::LovyanGFX& g, uint16_t maxY);  // página da capa (fundo de leitura + cover.jpg)
  // Ilustrações (issue #45): tabela do capítulo corrente nos Params, e o desenho por cima da página.
  void loadIllustrations();
  static void onPageOverlay(void* self, const layout::Page& page, uint16_t maxY);
  void drawIllustrations(const layout::Page& page, uint16_t maxY);
  void makeRoomForPng(bool png);
  uint16_t bookPermille() const;                    // percentual do livro (0..1000)
  uint8_t percentShown() const;                     // percentual do livro inteiro (cabeçalho do menu)
  void buildMenuHeader();
  reader::Position curPos() const;
  void pageShown();                                 // registra a página exibida no ProgressSaver
  void drawProgress(const char* label, int pct);
  static void onProgress(void* self, const char* label, int pct);
  void drawNotice();
  Status openTxt(const char* path, bool useOffset, reader::Position pos, bool refuseProblem, OpenMode mode,
                 const char*& msg);
  Status openEpub(const char* path, bool useOffset, reader::Position pos, bool refuseProblem, const char*& msg);

  UiContext& ctx_;
  PageRenderer renderer_;
  layout::Params params_{};
  enum class Kind : uint8_t { None, Txt, Epub };
  Kind kind_ = Kind::None;
  hyphen::LiangHyphenator hyph_{nullptr};  // padrões do idioma do livro (nullptr: só U+00AD e hífen explícito)
  std::unique_ptr<store::File> file_;     // TXT
  std::optional<flow::TxtFlow> flow_;     // TXT
  EpubBook epub_;
  flow::FlowSource* src_ = nullptr;       // fluxo da sessão: o TXT ou o capítulo corrente do EPUB
  TocView toc_;
  bool tocOpen_ = false;
  BookmarkView marks_;
  bool marksOpen_ = false;
  bool menuMarked_ = false;               // a página do menu aberto tem marcador ("Desmarcar")
  bool catalogPending_ = false;           // abrir o livro ainda não entrou no catálogo da biblioteca (Recentes)
  bool coverPage_ = false;                // capítulo corrente é a capa (só imagem): desenhada no lugar do texto
  Illustrations illus_;                   // ilustrações do capítulo corrente (vazia: desligadas ou nenhuma)
  int16_t fullImage_ = -1;                // ilustração em tela cheia (tocar e segurar); -1 = página
  bool overlayDirty_ = false;             // a tela de progresso cobriu a página (redesenhar mesmo sem virar)
  char progLabel_[48] = {0};
  int16_t skipped_ = -1;                  // 1º capítulo pulado na última travessia (aviso)
  bool skippedTooLarge_ = false;
  char notice_[64] = {0};
  uint32_t noticeUntilMs_ = 0;
  std::optional<reader::ReaderSession> session_;
  reader::ProgressSaver saver_;
  store::BookId id_ = 0;
  char path_[kPathMax] = {0};
  bool menuOpen_ = false;
  uint32_t menuOpenedMs_ = 0;  // toque que abriu o menu (os de logo depois são ignorados: kMenuSettleMs)
  char menuHead_[112] = {0};  // cabeçalho do menu: "14% · <entrada do sumário>" (TXT: "14% · <arquivo>")
  uint32_t lastShownMs_ = 0;  // última página desenhada (o pré-cálculo espera a página "parar")
  bool problem_ = false;  // problema=1 no progress.txt: preservado em cada gravação (RNF-08)
  bool bench_ = false;    // sessão aberta pela bancada: nada do estado de leitura é gravado
  reader::ResizeAnchor anchor_;  // repaginação: A+, A+, A- volta à mesma página (esquecida na virada)
  struct LayoutSig {
    uint8_t px = 0, margin = 0, spacing = 0, indent = 0;
    bool justify = false;
    char font[24] = {0};
  } layoutSig_;
  reader::TurnInterval turnGate_;  // >= 120 ms entre duas viradas por toque (repique = virada dupla)
  const char* err_ = nullptr;
  OpenTimes openTimes_{};
};

}  // namespace cyd::ui
