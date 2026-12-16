// Leitura de quadrinhos .cydq (issue #54): tela deitada (320x240, rotação 1 do painel só durante o desenho; o
// toque continua em retrato e é convertido aqui), um pedaço por vez na ordem da obra. Terços da tela seguem o
// sentido (mangá: o esquerdo avança), centro = menu, tocar e segurar = página inteira com o pedaço destacado; nela,
// tocar num quadro pula para ele e as bordas folheiam as páginas. Depois do último pedaço, a tela "Fim do livro".
// Progresso no progress.txt de sempre (offset = índice do pedaço), last.txt e catálogo como no ReaderScreen.
#pragma once
#include <stdint.h>

#include <memory>

#include "comic/ComicFile.h"
#include "core/Status.h"
#include "reader/ProgressSaver.h"
#include "reader/TapGate.h"
#include "store/BookId.h"
#include "store/FileSystem.h"
#include "ui/UiContext.h"

namespace cyd::ui {

class ComicScreen {
 public:
  static constexpr size_t kPathMax = 160;

  explicit ComicScreen(UiContext& ctx) : ctx_(ctx) {}

  // Abre e desenha o pedaço salvo (ou `tile`, se useOffset). refuseProblem: como no ReaderScreen (RNF-08).
  Status open(const char* path, bool useOffset, uint32_t tile, const char** errMsg, bool refuseProblem = false);
  void close();  // grava o progresso pendente, apaga a guarda de boot e libera os buffers
  bool isOpen() const { return file_ != nullptr; }
  Nav onTap(int16_t x, int16_t y, uint32_t tapMs);
  bool onHold();  // página inteira com o pedaço destacado (mapa: ver onTap)
  void tick(uint32_t nowMs);
  Status redraw();
  Status restart();                       // "Recomeçar" do fim: 1º pedaço, progresso gravado já
  void markFinished();                    // fim: progresso e "lido" no catálogo (como o ReaderScreen)
  void title(char* out, size_t cap) const;  // nome do arquivo sem a extensão
  void drawCaptureBand(uint8_t k);  // comando "shot": a tela atual em retrato, faixa k

  const char* path() const { return path_; }
  store::BookId bookId() const { return id_; }
  uint32_t tile() const { return tile_; }

 private:
  Status show(const comic::ScreenRef& s);  // lê (ou acha no buffer) e envia ao painel
  void pushScreen(const uint8_t* data, const comic::Rect* box);
  void prefetchNext();
  void drawMenu();
  void drawHint();
  Nav menuTap(int16_t lx, int16_t ly);
  Nav overviewTap(int16_t lx, int16_t ly);
  Status jumpTo(uint32_t t);
  void saveProgressNow();
  void saveLastBook();
  void pageShown();

  UiContext& ctx_;
  std::unique_ptr<store::File> file_;
  comic::ComicFile comic_;
  uint8_t* buf_[2] = {nullptr, nullptr};
  uint32_t tag_[2] = {0, 0};  // deslocamento da tela em cada buffer (0 = vazio: o cabeçalho fica no 0)
  uint8_t nbuf_ = 0;          // 2 = cinza; 1 = paleta (77 KB) ou pouca RAM
  uint8_t cur_ = 0;           // buffer na tela
  uint32_t tile_ = 0;
  bool overview_ = false;
  uint32_t ovTile_ = 0;  // na página inteira: um pedaço da página mostrada (folhear muda só este)
  comic::ScreenRef shownRef_{};
  comic::ScreenRef nextRef_{};  // registro do pedaço seguinte (lido na pré-leitura: a virada não toca o cartão)
  uint32_t nextTile_ = UINT32_MAX;
  bool menuOpen_ = false;
  uint32_t menuOpenedMs_ = 0;
  bool problem_ = false;
  bool catalogPending_ = false;
  uint32_t lastShownMs_ = 0;
  reader::ProgressSaver saver_;
  reader::TurnInterval turnGate_;
  store::BookId id_ = 0;
  char path_[kPathMax] = {0};
};

}  // namespace cyd::ui
