// Ilustrações do capítulo corrente na leitura (issue #45): tabela das imagens desenháveis (chNNNN.img), caixas
// para o layout (layout::ImageSizer) e desenho direto na superfície depois da página. A memória de imagem só
// existe durante o desenho (o decodificador da LovyanGFX aloca e libera; o PNG pede releasePngMemory).
// Cada desenho registra uma linha "IMG" no log (formato, tamanhos, tempo de extração e de decodificação, heap).
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "epub/BookCache.h"
#include "flow/FlowSource.h"
#include "layout/Layout.h"
#include "store/BookId.h"
#include "store/FileSystem.h"
#include "theme/Theme.h"

namespace cyd::ui {

class EpubBook;

class Illustrations : public layout::ImageSizer {
 public:
  ~Illustrations() { clear(); }
  // Tabela do capítulo corrente (só JPEG/PNG com tamanho conhecido); vazia com ilustrações desligadas.
  void load(EpubBook& book);
  void clear();
  bool any() const { return n_ > 0; }
  // Tamanho desenhado de cada uma para os Params (largura do texto, altura da página) e linhas da legenda
  // (fonte pequena da interface, até 3 linhas). Chamar depois de load() e a cada mudança dos Params.
  void fit(const layout::Params& p, flow::FlowSource& flow, lgfx::LovyanGFX& g);

  bool boxAt(flow::Offset start, layout::ImageBox& out) const override;
  flow::Offset ownerOf(flow::Offset blockStart) const override;

  // Desenha as linhas de ilustração da página: imagem centrada na largura do texto e a legenda embaixo. Recorte:
  // o que a superfície já tem (faixa da captura) ∩ [0, maxY).
  void draw(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, flow::FlowSource& flow,
            const layout::Page& page, const layout::Params& p, uint16_t maxY, const theme::ReadingPalette& pal);
  // Ilustração sob (x, y) na página (-1: nenhuma) e a mesma em tela cheia (240x320, proporção mantida).
  int hit(const layout::Page& page, const layout::Params& p, int16_t x, int16_t y) const;
  void drawFull(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, int idx,
                const theme::ReadingPalette& pal);
  bool isPng(int idx) const;
  bool pngOn(const layout::Page& page) const;

 private:
  struct Entry {
    epub::ChapterImage im;
    uint16_t w, h;     // tamanho desenhado (0: não cabe nem reduzida; fica o texto "[imagem: alt]")
    uint8_t capLines;      // linhas da legenda
    flow::Offset capEnd;   // im.capEnd, ou 0 se a <figcaption> passa de kMaxCapLines e fica no texto corrido
  };
  int find(flow::Offset start) const;
  uint16_t captionH(const Entry& e) const;
  bool decode(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, const Entry& e, int16_t x, int16_t y,
              int16_t w, int16_t h, bool full);

  Entry* e_ = nullptr;
  uint16_t n_ = 0;
  uint16_t capLh_ = 0;
};

}  // namespace cyd::ui
