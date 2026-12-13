// Tema ativo na interface (fase 2b): a ThemeSpec (paleta + estilo), as imagens opcionais do SD e o cache dos
// ícones da biblioteca. A página de leitura NUNCA usa nada daqui além das cores de leitura; os recursos
// (ícones em RAM) são liberados ao abrir um livro (releaseThemeResources) e ao trocar de tema.
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "store/FileSystem.h"
#include "store/Settings.h"
#include "theme/Theme.h"

namespace cyd::ui {

constexpr const char* kThemesDir = "/.cyd/themes";

const theme::ThemeSpec& activeTheme();
inline const theme::Palette& pal() { return activeTheme().pal; }
// Destaque como cor de TEXTO (theme::legibleOn, calculado ao trocar o tema; vale para o theme.txt do cartão).
// Preenchimentos (barras, faixas, chaves) continuam com pal().accent.
uint16_t accentText();

// Carrega o tema `id`: o embutido (desconhecido -> clássico), o /.cyd/themes/<id>/theme.txt se houver, e
// verifica as imagens (formato, dimensões e tamanho; inválida = ignorada, log). fs pode ser nullptr (sem
// cartão: só o código). Libera os recursos do tema anterior.
void loadTheme(store::FileSystem* fs, const char* id);
// Prévia (Aparência > Tema): troca só a ThemeSpec ativa por um embutido, sem SD nem imagens. endPreview volta.
void beginPreview(const theme::ThemeSpec& t);
// Tema embutido i com o theme.txt do cartão por cima (nome e cores na lista e na prévia da Aparência).
theme::ThemeSpec cardTheme(size_t i);
void endPreview();

// Imagem do tema disponível (verificada no loadTheme).
bool hasThemeImage(theme::ImageSlot s);
// Desenha a imagem do slot em (x, y) no destino (painel, sprite da faixa ou captura). false se não houver
// ou se a decodificação falhar (o chamador desenha a versão por código).
// maxW/maxH/offX/offY (como no drawJpg da LovyanGFX): desenha só a janela (offX, offY, maxW, maxH) da
// imagem, em (x, y) — sem mexer no recorte do destino (a captura de tela depende dele).
bool drawThemeImage(lgfx::LovyanGFX& g, theme::ImageSlot s, int16_t x, int16_t y, int16_t maxW = 0,
                    int16_t maxH = 0, int16_t offX = 0, int16_t offY = 0);
// Ícone de 24x24 da biblioteca (livro ou coleção) do cache em RAM (carregado na 1ª vez). false se o tema não
// tiver o ícone ou faltar memória.
bool drawThemeIcon(lgfx::LovyanGFX& g, theme::ImageSlot s, int16_t x, int16_t y);
// Libera os ícones em RAM (abrir um livro, trocar de tema). O tema continua ativo.
void releaseThemeResources();
uint32_t themeResourceBytes();  // RAM ocupada pelos ícones (diagnóstico e "heap")

// Cores da página de leitura conforme leitura.cores e a sugestão do tema.
theme::ReadingPalette readingColors(const store::Settings& s);

}  // namespace cyd::ui
