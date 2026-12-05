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
#include "store/BookId.h"
#include "store/FileSystem.h"
#include "ui/PageRenderer.h"
#include "ui/UiContext.h"

namespace cyd::ui {

class ReaderScreen {
 public:
  static constexpr size_t kPathMax = 160;
  static constexpr size_t kFlowBufBytes = 4096;  // arquitetura §5.1

  explicit ReaderScreen(UiContext& ctx);

  // Abre o livro e desenha a 1ª página (na posição salva, ou em `offset` se useOffset). Em erro previsto,
  // devolve o Status e a mensagem PT-BR em errMsg (RF-12). Grava a guarda de boot e o último livro.
  // refuseProblem (aberturas automáticas: retomada do sono, último livro): livro com problema=1 no
  // progress.txt não abre (RNF-08) -> Unsupported. Aberto pela biblioteca, abre e mantém a marca.
  Status open(const char* path, bool useOffset, uint32_t offset, const char** errMsg, bool refuseProblem = false);
  void close();  // grava o progresso pendente, apaga a guarda de boot e fecha o arquivo
  bool isOpen() const { return session_.has_value(); }

  void redraw();  // redesenha a página atual (ao voltar do diagnóstico ou do menu)
  // tapMs = instante em que o toque foi solto (tempo de virada).
  Nav onTap(int16_t x, int16_t y, uint32_t tapMs);
  void tick(uint32_t nowMs);  // grava o progresso quando o ProgressSaver mandar
  void flushProgress();

  // Virada automática: avança uma página (no fim, volta ao início). IoError se o cartão falhar.
  Status autoTurnStep();

  const char* path() const { return path_; }
  store::BookId bookId() const { return id_; }
  uint32_t offset() const;
  const char* lastError() const { return err_; }

 private:
  Status turn(bool forward, uint32_t tapMs);
  void renderCurrent(uint32_t layoutUs);
  void drawMenu();
  Nav menuTap(int16_t x, int16_t y);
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
  bool problem_ = false;  // problema=1 no progress.txt: preservado em cada gravação (RNF-08)
  const char* err_ = nullptr;
};

}  // namespace cyd::ui
