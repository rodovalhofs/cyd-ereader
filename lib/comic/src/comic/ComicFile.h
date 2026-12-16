#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "reader/TapZone.h"
#include "store/FileSystem.h"

// Formato do QUADRINHO convertido (issue #54), versão 1 — `.cydq`. Gerado pelo conversor (celular ou site) com
// os pixels prontos para a tela deitada (320x240): virar um pedaço é ler uma tela do cartão e enviá-la.
//
// Cabeçalho (32 bytes, little-endian):
//   0  'C' 'Y' 'D' 'Q'   magic
//   4  u8  versão        = kVersion
//   5  u8  cor           Color: 0 = gray4, 1 = pal8
//   6  u8  sentido       Direction: 0 = rtl (mangá), 1 = ltr (HQ, manhua), 2 = vertical (manhwa)
//   7  u8  reservado     0
//   8  u16 largura       = kScreenW (320)
//   10 u16 altura        = kScreenH (240)
//   12 u32 pedaços       tileCount, 1..kMaxTiles
//   16 u16 páginas       pageCount, >= 1
//   18 u16 reservado     0
//   20 u32 tabela de pedaços  (tileCount registros de 16 B, NA ORDEM DE LEITURA)
//   24 u32 tabela de páginas  (pageCount registros de 4 B)
//   28 u32 miniatura     0 = sem; senão um bloco no formato do thumb.565 (src/ui/CoverThumb.h):
//                        "T565" + largura u16 + altura u16 + largura*altura pixels RGB565 na ordem do painel
//
// Pedaço (16 B): u32 dados da tela | u16 página (0..pageCount-1) | u16 reservado |
//                u16 x, y, w, h do realce: o pedaço na tela da página inteira (dentro de 320x240)
// Página (4 B):  u32 dados da tela da página inteira (visão geral do "tocar e segurar")
//
// Dados de uma tela (screenBytes()):
//   gray4: 38.400 B, 2 px por byte (nibble alto = pixel da esquerda), 16 tons: nível i = cinza i*17;
//   pal8:  512 B de paleta (256 x RGB565 u16 LE) + 76.800 B de índices, 1 por pixel.
// Linhas de cima para baixo, pixels da esquerda para a direita.
//
// O arquivo vem da rede ou do celular: tudo é conferido antes do uso. open() confere o cabeçalho e as tabelas
// (inteiras dentro do arquivo); tile()/overview() conferem o registro lido (tela dentro do arquivo, página
// existente, realce dentro da tela). Assim a memória fica O(1) e abrir não lê as tabelas inteiras.
// Corrupt: magic, tamanhos, contagens ou deslocamentos errados. Unsupported: versão, cor, sentido ou tela que
// esta versão do firmware não conhece (o arquivo pode estar certo, mas é de outra versão).
//
// Progresso: a posição é o índice do pedaço. Reaproveita o progress.txt dos livros (store::BookProgress) e o
// reader::ProgressSaver sem mudar o formato: chapter = 0, offset = índice do pedaço, flowVersion = 0,
// permille = tilePermille().
namespace cyd::comic {

constexpr uint8_t kVersion = 1;
constexpr uint16_t kScreenW = 320;
constexpr uint16_t kScreenH = 240;
constexpr uint32_t kGray4Bytes = uint32_t(kScreenW) * kScreenH / 2;   // 38.400
constexpr uint32_t kPaletteBytes = 256 * 2;
constexpr uint32_t kPal8Bytes = kPaletteBytes + uint32_t(kScreenW) * kScreenH;  // 77.312
// Teto de pedaços (trava contra contagem absurda): um volume de ~200 páginas dá ~1.500; 65.535 sobra.
constexpr uint32_t kMaxTiles = 65535;

enum class Color : uint8_t { Gray4 = 0, Pal8 = 1 };
enum class Direction : uint8_t { Rtl = 0, Ltr = 1, Vertical = 2 };

struct Rect {
  uint16_t x, y, w, h;
};
// Uma tela no arquivo: o pedaço ampliado (tile) ou a página inteira (overview), com o realce do pedaço.
struct ScreenRef {
  uint32_t data;  // deslocamento dos dados da tela (já conferido: cabe no arquivo)
  uint16_t page;
  Rect highlight;
};

class ComicFile {
 public:
  // O arquivo precisa sobreviver ao ComicFile. Corrupt/Unsupported (acima) ou IoError.
  Status open(store::File& f);
  Color color() const { return color_; }
  Direction direction() const { return direction_; }
  uint32_t tileCount() const { return tileCount_; }
  uint16_t pageCount() const { return pageCount_; }
  uint32_t screenBytes() const { return color_ == Color::Gray4 ? kGray4Bytes : kPal8Bytes; }

  // Pedaço i (ordem de leitura). NotFound se i >= tileCount(); Corrupt se o registro não confere.
  Status tile(uint32_t i, ScreenRef& out);
  // Página inteira que contém o pedaço i, com o pedaço realçado (tocar e segurar). Erros como tile().
  Status overview(uint32_t i, ScreenRef& out);
  // Página inteira como mapa (issue #56). pageStep: i vira o 1º pedaço da página seguinte (ou da anterior); End
  // nas pontas (i não muda). tileAt: o pedaço da página de i cujo realce contém (x, y) na tela da página inteira;
  // o de menor área se vários; NotFound se nenhum. As páginas vêm em ordem nos pedaços (o conversor garante).
  Status pageStep(uint32_t& i, bool forward);
  Status tileAt(uint32_t i, uint16_t x, uint16_t y, uint32_t& out);
  // Lê os screenBytes() da tela em buf.
  Status readScreen(const ScreenRef& s, uint8_t* buf);
  // Miniatura da capa em buf (maxW*maxH u16, pixels na ordem do painel, como ui::loadCoverThumb).
  // NotFound se o arquivo não tem; Corrupt se o bloco não confere ou passa de maxW x maxH.
  Status readThumb(uint16_t* buf, uint16_t maxW, uint16_t maxH, uint16_t& w, uint16_t& h);

 private:
  bool readAt(uint32_t pos, uint8_t* dst, size_t n);
  bool fits(uint32_t pos, uint64_t n) const;

  store::File* f_ = nullptr;
  Color color_ = Color::Gray4;
  Direction direction_ = Direction::Ltr;
  uint32_t tileCount_ = 0;
  uint16_t pageCount_ = 0;
  uint32_t tilesAt_ = 0;
  uint32_t pagesAt_ = 0;
  uint32_t thumbAt_ = 0;
};

// Linha y (0..kScreenH-1) de uma tela lida por readScreen em out, como RGB565 NA ORDEM DO PAINEL (byte alto
// primeiro na memória, = lgfx::swap565_t e o buffer do sprite de 16 bits): vai direto para pushImage/a faixa.
// Supõe CPU little-endian (ESP32 e o PC dos testes).
void screenRow(Color c, const uint8_t* screen, uint16_t y, uint16_t out[kScreenW]);

// Terço tocado (reader::classifyTap) -> ação de leitura (Prev = voltar, Next = avançar, Menu). No mangá (rtl)
// o terço esquerdo avança e o direito volta; nos outros sentidos, como no livro.
reader::TapZone tapAction(Direction d, reader::TapZone zone);

// Anda um pedaço. End nas pontas (tile não muda), como ReaderSession::next/prev.
Status stepTile(uint32_t& tile, bool forward, uint32_t tileCount);

// Percentual do progresso: 0 no 1º pedaço, 1000 só no último (como ReaderSession::permille).
uint16_t tilePermille(uint32_t tile, uint32_t tileCount);

}  // namespace cyd::comic
