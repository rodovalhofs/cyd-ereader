#include "ui/BookEndScreen.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "hal/CydDisplay.h"
#include "hal/SdFileSystem.h"
#include "ui/CoverThumb.h"
#include "ui/ReaderScreen.h"
#include "ui/Strings.h"
#include "ui/UiFont.h"
#include "ui/Widgets.h"

namespace cyd::ui {
namespace {

// Disposição (240x320): cabeçalho, cartão do livro e duas fileiras de botões de 108x42 (RNF-12: >= 40x40).
constexpr Rect kCard{8, 44, 224, 172};
constexpr Rect kCover{16, 52, 84, 112};       // capa ajustada (3:4) à esquerda do texto
constexpr int16_t kBarY = 198;                 // barra de progresso cheia, na base do cartão
constexpr int16_t kButtonsY = 220;             // faixa dos botões, sobre o painel
constexpr Rect kBtnRestart{8, 226, 108, 42};
constexpr Rect kBtnNext{124, 226, 108, 42};
constexpr Rect kBtnLibrary{8, 274, 108, 42};
constexpr Rect kBtnBack{124, 274, 108, 42};

// Texto quebrado por palavras em até maxLines linhas; a última corta com "..." o que sobrar. Devolve o y depois.
int16_t drawLines(lgfx::LovyanGFX& g, const char* s, int16_t x, int16_t y, int16_t w, uint8_t maxLines,
                  int16_t lh) {
  char line[96];
  for (uint8_t n = 0; *s && n < maxLines; ++n) {
    const char* end = s;
    if (n + 1 < maxLines) {
      for (const char* p = s; *p;) {  // cresce palavra por palavra enquanto couber
        const char* we = p;
        while (*we == ' ') ++we;
        while (*we && *we != ' ') ++we;
        const size_t len = size_t(we - s);
        if (len >= sizeof line) break;
        memcpy(line, s, len);
        line[len] = '\0';
        if (g.textWidth(line) > w) break;
        end = p = we;
      }
    }
    if (end == s) {  // última linha permitida (ou uma palavra maior que a linha): corta
      drawClipped(g, s, x, y, w);
      return int16_t(y + lh);
    }
    const size_t len = size_t(end - s);
    memcpy(line, s, len);
    line[len] = '\0';
    g.drawString(line, x, y);
    y = int16_t(y + lh);
    s = end;
    while (*s == ' ') ++s;
  }
  return y;
}

}  // namespace

void BookEndScreen::show(bool hasNext) {
  hasNext_ = hasNext;
  hasCover_ = reader_.hasCover();
  draw();
}

void BookEndScreen::draw() {
  auto& g = ctx_.display.gfx();
  const theme::Palette& p = pal();
  drawHeader(g, str::kBookEndTitle);  // sem relógio nem data (o relógio sai do firmware de leitura)
  drawBackdrop(g, Rect{0, kHeaderH, kScreenW, int16_t(kButtonsY - kHeaderH)});
  drawCard(g, kCard);

  g.fillRect(kCover.x, kCover.y, kCover.w, kCover.h, p.rowAlt);
  if (hasCover_) {
    drawCover(g, ctx_.sd, reader_.bookId(), kCover.x, kCover.y, kCover.w, kCover.h);
  } else {
    // Sem capa (TXT ou EPUB sem imagem): capa genérica no mesmo lugar (o ícone de livro da biblioteca e o
    // formato), para o cartão não ficar com um vazio e o layout ser o mesmo para qualquer livro.
    drawBookIcon(g, int16_t(kCover.x + (kCover.w - 24) / 2), int16_t(kCover.y + kCover.h / 2 - 22), p.rowAlt);
    const char* dot = strrchr(reader_.path(), '.');
    char ext[8] = {0};
    for (uint8_t i = 0; dot && dot[i + 1] && i + 1 < sizeof ext; ++i) ext[i] = char(toupper(uint8_t(dot[i + 1])));
    g.setFont(uiFontSmall());
    g.setTextColor(p.muted, p.rowAlt);
    g.setTextDatum(lgfx::textdatum_t::top_center);
    g.drawString(ext, kCover.x + kCover.w / 2, kCover.y + kCover.h / 2 + 8);
    g.setTextDatum(lgfx::textdatum_t::top_left);
  }
  g.drawRect(kCover.x - 1, kCover.y - 1, kCover.w + 2, kCover.h + 2, p.panelBorder);
  const int16_t tx = int16_t(kCover.x + kCover.w + 8);
  const int16_t tw = int16_t(kCard.x + kCard.w - 8 - tx);
  const int16_t lh = int16_t(uiLineHeight() + 2);
  char title[96];
  reader_.bookTitle(title, sizeof title);
  useUiFont(g, p.fg, p.panel);
  int16_t y = drawLines(g, title[0] ? title : str::kUntitled, tx, int16_t(kCard.y + 10), tw, 3, lh);
  const char* author = reader_.bookAuthor();
  if (author[0]) {
    g.setFont(uiFontSmall());
    g.setTextColor(p.muted, p.panel);
    drawLines(g, author, tx, int16_t(y + 2), tw, 2, int16_t(lh - 4));
  }

  // 100%: rótulo à direita e a barra cheia na base do cartão.
  char pct[8];
  snprintf(pct, sizeof pct, str::kPercentFmt, 100u);
  useUiFont(g, p.accent, p.panel);
  g.setTextDatum(lgfx::textdatum_t::top_right);
  g.drawString(pct, kCard.x + kCard.w - 8, kBarY - lh - 2);
  g.setTextDatum(lgfx::textdatum_t::top_left);
  g.fillRoundRect(kCard.x + 8, kBarY, kCard.w - 16, 8, 4, p.accent);

  // Botões sobre o painel (os cantos não ficam sobre a imagem de fundo), como o rodapé da biblioteca.
  g.fillRect(0, kButtonsY, kScreenW, kScreenH - kButtonsY, p.panel);
  g.drawFastHLine(0, kButtonsY, kScreenW, p.panelBorder);
  drawButtonOn(g, kBtnRestart, str::kBookEndRestart, p.panel);
  drawButtonOn(g, kBtnNext, str::kBookEndNext, p.panel, hasNext_);
  drawButtonOn(g, kBtnLibrary, str::kMenuLibraryShort, p.panel);
  drawButtonOn(g, kBtnBack, str::kBack, p.panel);
  useUiFont(g);
}

Nav BookEndScreen::onTap(int16_t x, int16_t y) {
  if (kBtnRestart.contains(x, y)) return Nav::Restart;
  if (kBtnNext.contains(x, y)) return hasNext_ ? Nav::OpenBook : Nav::None;
  if (kBtnLibrary.contains(x, y)) return Nav::Library;
  if (kBtnBack.contains(x, y)) return Nav::Reader;
  return Nav::None;
}

}  // namespace cyd::ui
