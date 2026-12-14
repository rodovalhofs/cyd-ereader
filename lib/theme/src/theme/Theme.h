// Temas da interface (fase 2b): paleta + estilo da moldura desenhada por código, os 7 temas embutidos, o
// parser do theme.txt e as regras das imagens opcionais do SD (/.cyd/themes/<tema>/). Puro (sem Arduino):
// o desenho fica em src/ui (Widgets/Theme). Formato documentado em docs/themes.md.
//
// Regras: a página de leitura NUNCA usa imagem de tema (só as cores de leitura); os temas seguem estéticas
// conhecidas (Frutiger Aero e variantes) com nomes descritivos, sem logotipos nem marcas.
#pragma once
#include <cstddef>
#include <cstdint>

#include "core/Status.h"
#include "store/FileSystem.h"
#include "store/Settings.h"

namespace cyd::theme {

// Barra de título: plano (cor única), gradiente vertical, vidro (gradiente + faixa de brilho na metade de
// cima), círculos (claro com três círculos coloridos à esquerda), filete (plano com filete de destaque embaixo),
// festivo (gradiente + enfeite). Mac: listras finas + três círculos em gel (Aqua).
// Aero: vidro com reflexo forte na metade de cima e um filete de brilho (cor de destaque) embaixo.
enum class TitleStyle : uint8_t { Flat, Gradient, Glass, Mac, Win10, Festive, Aero };
// Botões: plano (retângulo + borda), relevo (gradiente leve + borda), brilho (vidro: metade de cima mais
// clara), pílula (cantos totalmente redondos), gel (pílula com brilho).
enum class ButtonStyle : uint8_t { Flat, Raised, Glossy, Pill, Gel };
// Enfeite das partes livres da barra de título (nunca sobre o texto).
enum class Ornament : uint8_t { None, Snow, Stars, Clouds, Drops };
// Fundo desenhado por código atrás das listas e menus (theme/Backdrop.h).
enum class Backdrop : uint8_t { None, Snow, Water, Citrus, Vector, Beach, City };
// Cartões e janelas (issue #52): liso (cor única) ou vidro (reflexo com borda nítida na metade de cima dos
// cartões de linha, borda clara e brilho interno).
enum class PanelStyle : uint8_t { Flat, Glass };

struct Palette {
  uint16_t bg, fg, muted, accent, line;
  uint16_t headerTop, headerBottom, headerFg;  // barra de título (gradiente vertical de cima para baixo)
  uint16_t button, buttonBottom, buttonFg, buttonBorder;
  uint16_t buttonOff, buttonOffFg;  // botão desabilitado
  uint16_t panel, panelBorder;      // janelas, menus e cartões da lista
  uint16_t rowAlt;                  // 2ª cor dos cartões (linhas alternadas)
  uint16_t selection;               // item escolhido (tema atual, segmento ativo)
  uint16_t collection;              // nome de coleção na biblioteca
};

constexpr size_t kNameMax = 24;  // nome exibido (UTF-8, terminado em NUL)
constexpr size_t kIdMax = 16;    // identificador = nome da pasta ([a-z0-9_-], até 15)

struct ThemeSpec {
  char id[kIdMax];
  char name[kNameMax];
  Palette pal;
  TitleStyle title;
  ButtonStyle button;
  Ornament ornament;
  Backdrop backdrop;
  uint8_t radius;                 // raio dos cantos (0..12; 0 = cartões com faixa de destaque, estilo Metro)
  store::ReadingColors reading;   // cores de leitura sugeridas (Light, Sepia ou Dark; nunca Theme)
  PanelStyle panel;               // estilo.painel (os embutidos são todos lisos)
};

// Cores fixas da página de leitura (bg, texto, rodapé).
struct ReadingPalette {
  uint16_t bg, fg, muted;
};
// Cores de leitura efetivas: a escolha do usuário, ou a sugestão do tema se ela for ReadingColors::Theme.
ReadingPalette readingPalette(store::ReadingColors choice, const ThemeSpec& t);
// Cores de leitura que valem (Light/Sepia/Dark), resolvendo "Theme".
store::ReadingColors effectiveReading(store::ReadingColors choice, const ThemeSpec& t);

// Temas embutidos, na ordem da tela Aparência > Tema. O 1º (clássico) é o padrão.
size_t builtinCount();
const ThemeSpec& builtin(size_t i);
int findBuiltin(const char* id);  // índice, ou -1; ids de temas removidos levam ao substituto (issue #34)
const ThemeSpec& builtinOrDefault(const char* id);

// RGB888 (0xRRGGBB) -> RGB565.
constexpr uint16_t rgb565(uint32_t rgb) {
  return uint16_t(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}
// "#RRGGBB" ou "RRGGBB" (hex, maiúsculas ou minúsculas) -> RGB565. false se inválido.
bool parseColor(const char* s, uint16_t& out);
// Mistura linear de duas cores RGB565 (t em 0..255: 0 = a, 255 = b).
uint16_t mix565(uint16_t a, uint16_t b, uint8_t t);
// Razão de contraste WCAG 2.x entre duas cores RGB565 (1 a 21; texto normal pede >= 4,5).
float contrast565(uint16_t a, uint16_t b);
// `c` como cor de TEXTO: escurecida (ou clareada, em tema escuro) só o necessário para 4,5:1 contra bg, panel
// e rowAlt. Para o destaque usado em texto; o destaque em si continua nos preenchimentos.
uint16_t legibleOn(uint16_t c, const Palette& p);
// Reflexo do painel de vidro sobre `fill` (panel ou rowAlt): `fill` clareado o máximo (até ~38% de branco) que
// ainda deixa fg, muted, collection e o destaque como texto com 4,5:1 (ou o contraste que já tinham, se menor).
uint16_t glassShine(uint16_t fill, const Palette& p);

// Aplica um theme.txt (chave=valor, ver docs/themes.md) sobre `io`. Chaves desconhecidas e valores inválidos
// são ignorados (vale o que já estava). "base=<id>" (se vier, recomeça de um tema embutido) precisa ser a
// 1ª chave com efeito. Devolve Ok, ou Corrupt se nada no texto foi reconhecido.
Status applyThemeTxt(const char* text, size_t len, ThemeSpec& io);

// ---- Imagens opcionais do tema ---------------------------------------------------------------------
// Arquivos em /.cyd/themes/<id>/<base>.jpg ou <base>.bmp. Maior que o limite (dimensões ou bytes), num
// formato não suportado ou ilegível: a imagem é ignorada e o tema segue só com o código.
enum class ImageSlot : uint8_t { Background, Header, BookIcon, CollectionIcon };
constexpr size_t kSlotCount = 4;
enum class ImageFormat : uint8_t { None, Bmp, Jpeg };

struct SlotLimits {
  const char* base;  // nome do arquivo sem extensão
  uint16_t maxW, maxH;
  uint32_t maxBytes;
};
const SlotLimits& slotLimits(ImageSlot s);

// Lê largura e altura do arquivo (BMP: cabeçalho; JPEG: marcadores até o SOF0). Recusa JPEG progressivo
// (o decodificador da LovyanGFX só faz baseline) e BMP com compressão/profundidade que ela não desenha.
// Corrupt se não reconhecer, Unsupported se o formato não for desenhável, IoError na leitura.
Status imageInfo(store::File& f, ImageFormat fmt, uint16_t& w, uint16_t& h);
bool imageFits(ImageSlot s, uint16_t w, uint16_t h, uint32_t bytes);

}  // namespace cyd::theme
