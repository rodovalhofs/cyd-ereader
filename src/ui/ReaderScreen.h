// Leitura de TXT (RF-05..RF-10, RF-48): sessão, zonas de toque, menu e progresso com troca segura.
#pragma once
#include <stdint.h>

#include <memory>
#include <optional>

#include "core/Status.h"
#include "flow/TxtFlow.h"
#include "layout/Hyphenator.h"
#include "layout/Layout.h"
#include "reader/ProgressSaver.h"
#include "reader/ReaderSession.h"
#include "reader/ResizeAnchor.h"
#include "reader/TapGate.h"
#include "store/BookId.h"
#include "store/FileSystem.h"
#include "ui/PageRenderer.h"
#include "ui/UiContext.h"

namespace cyd::ui {

// Divisão de uma virada (µs): layout (ReaderSession), cache de texto da página, desenho, envio por DMA.
struct TurnTimes {
  uint32_t layoutUs = 0, textUs = 0, drawUs = 0, sendUs = 0;
  uint32_t totalUs() const { return layoutUs + textUs + drawUs + sendUs; }
};

// Divisão da abertura de um livro (µs) — bancada serial (issue #3).
struct OpenTimes {
  uint32_t idUs = 0;      // abrir o arquivo + ler o começo + BookId
  uint32_t progUs = 0;    // progress.txt + meta.txt
  uint32_t detectUs = 0;  // amostra + codificação/parágrafo + gravar meta.txt (só na 1ª abertura)
  uint32_t guardUs = 0;   // guarda de boot na NVS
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

  // Abre o livro e desenha a 1ª página (na posição salva, ou em `offset` se useOffset). Em erro previsto,
  // devolve o Status e a mensagem PT-BR em errMsg (RF-12). Grava a guarda de boot e o último livro.
  // refuseProblem (aberturas automáticas: retomada do sono, último livro): livro com problema=1 no
  // progress.txt não abre (RNF-08) -> Unsupported. Aberto pela biblioteca, abre e mantém a marca.
  // O meta.txt (codificação/parágrafo detectados, cache derivado do arquivo) é gravado em qualquer modo.
  Status open(const char* path, bool useOffset, uint32_t offset, const char** errMsg, bool refuseProblem = false,
              OpenMode mode = OpenMode::Normal);
  void close();  // grava o progresso pendente (exceto na bancada), apaga a guarda de boot e fecha o arquivo
  bool isOpen() const { return session_.has_value(); }

  // Redesenha a página atual (fecha o menu). IoError: o App leva à tela de erro. Voltando de outra tela,
  // use applySettings (repagina se o layout mudou nas configurações).
  Status redraw();
  // tapMs = instante em que o toque foi solto (tempo de virada).
  Nav onTap(int16_t x, int16_t y, uint32_t tapMs);
  // Grava o progresso quando o ProgressSaver mandar. idle (tela de leitura, sem toque): com a página parada
  // há kBackPrefetchDelayMs, calcula UMA página anterior por chamada (ReaderSession::extendBack) até haver
  // kBackPrefetchPages no histórico — voltar logo depois de abrir o livro não paga o pageBackward.
  void tick(uint32_t nowMs, bool idle = false);
  static constexpr uint32_t kBackPrefetchDelayMs = 300;
  static constexpr uint16_t kBackPrefetchPages = 2;  // voltar 1 ou 2 páginas; repõe 1 por pausa
  void flushProgress();

  // Virada automática: avança uma página (no fim, volta ao início). IoError se o cartão falhar.
  Status autoTurnStep();
  // Bancada: uma virada sem toque, com a divisão dos tempos. End na 1ª/última página (nada muda).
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

  const char* path() const { return path_; }
  store::BookId bookId() const { return id_; }
  uint32_t offset() const;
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

  UiContext& ctx_;
  PageRenderer renderer_;
  layout::Params params_{};
  layout::NoHyphenation hyph_;
  std::unique_ptr<store::File> file_;
  std::optional<flow::TxtFlow> flow_;
  std::optional<reader::ReaderSession> session_;
  reader::ProgressSaver saver_;
  store::BookId id_ = 0;
  char path_[kPathMax] = {0};
  bool menuOpen_ = false;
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
