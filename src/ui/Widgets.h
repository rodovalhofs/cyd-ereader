// Primitivas de interface com o tema ativo (ADR-0004: só a página de leitura usa faixas; fase 2b: temas).
// Cores e estilo vêm de ui::pal()/activeTheme() (ThemeRuntime). O que tem gradiente (barra de título,
// botões em relevo/brilho) é desenhado num sprite temporário sobre a memória da faixa 2 e copiado para a
// tela: o texto por cima do gradiente sai com antisserrilhado de verdade, sem ler o GRAM do painel.
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "ui/ThemeRuntime.h"

namespace cyd::hal {
class CydDisplay;
}

namespace cyd::ui {

struct Rect {
  int16_t x, y, w, h;
  bool contains(int16_t px, int16_t py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

constexpr int16_t kScreenW = 240;
constexpr int16_t kScreenH = 320;
constexpr int16_t kHeaderH = 36;
constexpr int16_t kFooterH = 44;  // botões de 40 px + margem (RNF-12: alvos >= 40x40)
constexpr int16_t kRowH = 40;

// Chamar uma vez depois do display iniciar (sprite temporário sobre a faixa 2).
void initWidgets(hal::CydDisplay& d);

void useUiFont(lgfx::LovyanGFX& g, uint16_t fg, uint16_t bg);
inline void useUiFont(lgfx::LovyanGFX& g) { useUiFont(g, pal().fg, pal().bg); }
// Preto ou branco, o que se lê sobre `bg` (rótulo de botão escolhido, tecla acesa).
uint16_t contrastOn(uint16_t bg);
void clearScreen(lgfx::LovyanGFX& g);  // cor de fundo do tema
// Fundo decorado (biblioteca, configurações): imagem "fundo" do tema, se houver, senão o fundo desenhado
// por código (theme::Backdrop) ou a cor de fundo. Só na área r.
void drawBackdrop(lgfx::LovyanGFX& g, const Rect& r);
// Fundo de uma lista: cor sólida sob as `usedH` px de cima (as linhas com card) e o decorado só no resto.
void drawListBackdrop(lgfx::LovyanGFX& g, const Rect& r, int16_t usedH);
void drawHeader(lgfx::LovyanGFX& g, const char* title, const char* right = nullptr);
// Barra de título no estilo do tema em qualquer retângulo (janelas, prévia).
void drawTitleBar(lgfx::LovyanGFX& g, const Rect& r, const char* title, const char* right = nullptr);
// drawButton deixa os cantos arredondados transparentes; drawButtonOn pinta-os com `under`.
// selected = item escolhido (destaque). small = fonte pequena já (grupo em que algum rótulo não cabe).
void drawButton(lgfx::LovyanGFX& g, const Rect& r, const char* label, bool enabled = true, bool selected = false,
                bool small = false);
void drawButtonOn(lgfx::LovyanGFX& g, const Rect& r, const char* label, uint16_t under, bool enabled = true,
                  bool selected = false, bool small = false);
// Botões lado a lado com uma fonte só: true se algum dos rótulos não cabe na normal num botão como r.
bool groupNeedsSmallFont(lgfx::LovyanGFX& g, const Rect& r, const char* const labels[], uint8_t n);
// Rodapé com até 4 botões iguais. Devolve os retângulos em out.
void footerRects(uint8_t n, Rect out[]);
// Janela (menu, diálogo): painel com barra de título; devolve o retângulo útil (abaixo da barra).
Rect drawWindow(lgfx::LovyanGFX& g, const Rect& r, const char* title);
// Cartão de lista (biblioteca, configurações). alt = cor alternada. No vidro, os de linha (até 40 px de altura)
// ganham o reflexo; o texto sobre eles deve passar por drawText/drawClipped.
void drawCard(lgfx::LovyanGFX& g, const Rect& r, bool alt = false);
// Controle deslizante 0..100 (o toque em x define o valor: sliderValue).
void drawSlider(lgfx::LovyanGFX& g, const Rect& r, uint8_t pct, uint16_t under);
uint8_t sliderValue(const Rect& r, int16_t x);
// Chave liga/desliga (r de 52x28 recomendado).
void drawToggle(lgfx::LovyanGFX& g, const Rect& r, bool on, uint16_t under);
// Ícones desenhados por código (quando o tema não tem imagem): livro e pasta de 24x24.
void drawBookIcon(lgfx::LovyanGFX& g, int16_t x, int16_t y, uint16_t under);
void drawFolderIcon(lgfx::LovyanGFX& g, int16_t x, int16_t y, uint16_t under);

// Texto quebrado por palavras dentro de [x, x+w); devolve o y após a última linha.
int16_t drawWrapped(lgfx::LovyanGFX& g, const char* utf8, int16_t x, int16_t y, int16_t w, uint8_t datum = 0);
// Com a fonte atual, altura de linha lh e até maxLines linhas (a última corta com "..."); devolve o y depois.
// draw = false só mede (quantas linhas: (retorno - y) / lh).
int16_t drawLines(lgfx::LovyanGFX& g, const char* utf8, int16_t x, int16_t y, int16_t w, uint8_t maxLines,
                  int16_t lh, bool draw = true);
void drawCentered(lgfx::LovyanGFX& g, const char* utf8, int16_t y);
// Como g.drawString; dentro do último cartão de vidro (estilo.painel=vidro), com o fundo do texto na cor do
// cartão, sai com o reflexo atrás das letras. Use-o (ou drawClipped) para texto sobre cartões de lista.
void drawText(lgfx::LovyanGFX& g, const char* utf8, int16_t x, int16_t y);
// Texto cortado com "..." para caber em maxW (via drawText).
void drawClipped(lgfx::LovyanGFX& g, const char* utf8, int16_t x, int16_t y, int16_t maxW);

}  // namespace cyd::ui
