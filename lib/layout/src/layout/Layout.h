#pragma once
#include <cstdint>
#include "core/Status.h"
#include "flow/FlowSource.h"
#include "font/FontMetrics.h"
#include "layout/Hyphenator.h"

namespace cyd::layout {
// Ilustração no texto (issue #45): o bloco de imagem desenhável vira UMA linha da altura da imagem + legenda.
struct ImageBox {
  uint16_t w, h;        // tamanho desenhado da unidade (h já inclui a legenda)
  flow::Offset capEnd;  // fim da <figcaption> absorvida pela unidade (marcador do bloco seguinte) ou 0
};
class ImageSizer {
 public:
  virtual ~ImageSizer() = default;
  // Unidade cujo bloco de imagem tem o 1º caractere em `start`; false = fica o texto "[imagem: alt]".
  virtual bool boxAt(flow::Offset start, ImageBox& out) const = 0;
  // Início de bloco dentro de uma legenda absorvida -> início da imagem dona; fora delas, o próprio.
  virtual flow::Offset ownerOf(flow::Offset blockStart) const = 0;
};
// Tamanho desenhado: a largura do texto (maxW), sem passar de 2x o natural, proporção mantida; se fica mais
// alta que maxH, reduz até caber. {0, 0} se não há o que desenhar.
struct ImageFit {
  uint16_t w, h;
};
ImageFit fitImage(uint16_t natW, uint16_t natH, uint16_t maxW, uint16_t maxH);

struct Params {
  uint16_t width, height;  // área da página em px (240x320 em retrato)
  uint16_t marginL, marginR, marginT, marginB;  // sem rodapé (0.4.0: o percentual fica no menu de leitura)
  uint8_t lineSpacingPct;  // 100 = lineHeight da fonte
  uint16_t indentPx, paragraphGapPx;
  bool justify;
  const ImageSizer* images = nullptr;  // ilustrações ligadas e capítulo com imagens desenháveis
};
// Contrato da linha (para o PageRenderer):
// - `start` = deslocamento do 1º item desenhável da linha (normalizado: espaços do começo e linhas em
//   branco que o fluxo não emite ficam antes dele). `end` = início normalizado da linha seguinte; os
//   itens em [start, end) incluem os espaços finais e o BlockEnd, que não são desenhados. Assim cada
//   linha tem um único deslocamento, chegue-se a ela pela ida, pela volta ou por openAt.
// - Desenho: seek(start) e desenhar os Char até `end`, sem os espaços (U+0020/tab) finais; U+00AD (hífen
//   suave) tem largura 0 e não é desenhado; se `hyphenated`, desenhar '-' depois do último caractere.
// - Geometria horizontal: lineBox(params, block, firstOfBlock, continuation) — x inicial = marginL +
//   box.left + box.indent (+ (box.avail - width) / 2 se box.center); `width` = largura do conteúdo, sem o
//   recuo, incluindo o '-' acrescentado. Invariante (RF-06): width <= box.avail (exceto um único glifo mais
//   largo que a área inteira, que entra sozinho para garantir progresso).
// - Estilo (fase 2c): caractere em negrito (Item.style.bold) ou de título (H1-H6) é desenhado com negrito
//   sintético (o glifo repetido 1 px à direita) e avança 1 px a mais — glyphAdvance() é a conta única.
// - `spaces` = espaços internos do conteúdo (pontos de justificação). Justificar se box.justify &&
//   !lastOfBlock: extra = (box.avail - width) dividido entre os `spaces`.
// - `y` = topo da linha (a linha ocupa [y, y + lineHeight)); linhas seguintes andam
//   lineHeight*lineSpacingPct/100, mais gapBefore(...) antes de uma linha que abre bloco (nunca na 1ª da
//   página). Uma linha cabe se y + lineHeight <= height - marginB (a 1ª sempre entra).
// - Ilustração (height > 0): a linha é o bloco de imagem inteiro (e a legenda absorvida); ocupa [y, y + height),
//   a seguinte anda height em vez do avanço de texto; `width` = largura desenhada; nada de glifos.
struct Line {
  flow::Offset start, end;
  uint16_t y, width;
  uint8_t spaces;
  bool firstOfBlock, lastOfBlock, hyphenated;
  flow::BlockKind block = flow::BlockKind::Paragraph;  // tipo do bloco (do 1º item da linha)
  bool continuation = false;  // linha que abre um bloco de continuação (sem recuo nem espaço antes)
  uint16_t height = 0;        // > 0: ilustração (issue #45)
};

// Área horizontal de uma linha conforme o tipo do bloco (fase 2c): citação com recuo dos dois lados, item de
// lista com recuo à esquerda, título/régua/imagem centralizados, recuo de 1ª linha só em parágrafo e
// citação que abrem bloco (não em continuação).
struct LineBox {
  uint16_t left;    // deslocamento da área a partir de marginL (recuo do bloco, sem o de 1ª linha)
  uint16_t indent;  // recuo de primeira linha
  uint16_t avail;   // largura disponível para o conteúdo (já sem o recuo de 1ª linha)
  bool center;      // centralizar (título, régua, imagem)
  bool justify;     // pode justificar (se não for a última linha do bloco)
};
LineBox lineBox(const Params& p, flow::BlockKind block, bool firstOfBlock, bool continuation);
// Espaço vertical extra antes de `cur` quando ela vem depois de uma linha do bloco `prev` (0 se cur não abre
// bloco ou é continuação). Títulos: uma linha antes e meia depois; régua/imagem: meia linha; entrada e saída
// de citação/lista: 1/4 de linha; parágrafo comum: paragraphGapPx. Ida e volta usam a MESMA conta.
uint16_t gapBefore(const Params& p, uint16_t lineHeight, flow::BlockKind prev, const Line& cur);
// Avanço de um caractere no layout: 0 para U+00AD; tab conta como espaço; +1 px no negrito sintético.
uint16_t glyphAdvance(const font::FontMetrics& fm, char32_t cp, bool bold);
inline bool itemBold(const flow::Item& it) { return it.style.bold || flow::isHeading(it.block); }
constexpr uint8_t kMaxLines = 32;
struct Page {
  flow::Offset start, end;
  uint8_t count;
  Line lines[kMaxLines];
  bool atStart, atEnd;
};

// Quebra gulosa de UMA linha a partir de `start` (início de linha válido). Determinística e sem memória:
// depende só do texto a partir de `start` e de firstOfBlock (ADR-0005 §3). End se não houver nada.
Status nextLine(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                flow::Offset start, bool firstOfBlock, Line& out);
// out = true se a linha que começa em `lineStart` abre um bloco (recebe recuo). Usa blockStartAtOrBefore
// e, se preciso, lê do início do bloco até o 1º item. Erro de E/S do fluxo -> esse Status (out = false).
Status startsBlock(flow::FlowSource&, flow::Offset lineStart, bool& out);
// Página para a frente a partir de `start` (usa startsBlock). End se não houver nada a partir de `start`.
Status pageForward(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                   flow::Offset start, Page& out);
// Igual a pageForward, mas o chamador informa se `start` abre bloco, e a página para antes de `stopAt`
// (nunca contém linha com start >= stopAt). Usado pelo leitor para avançar sem consultar o início de
// bloco e para repetir exatamente uma página já exibida (histórico).
constexpr flow::Offset kNoStop = 0xFFFFFFFFu;
Status pageFrom(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                flow::Offset start, bool firstOfBlock, flow::Offset stopAt, Page& out);
// Página que termina exatamente em `end` — ADR-0005 §4: a janela [s, end) mais longa que cabe.
// `end` precisa ser início de linha (início de página exibida); se não for, a página termina no último
// início de linha antes dele. End se não houver nada antes de `end`.
// Requisitos do FlowSource: blockStartAtOrBefore aceita qualquer pos (é chamado com end-1) e devolve um
// início de bloco <= pos; seek nesse deslocamento reproduz os mesmos itens do bloco.
Status pageBackward(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                    flow::Offset end, Page& out);
// Início (normalizado) da linha que contém `pos` (para abrir numa posição salva). pos num trecho sem
// item (espaços, linhas em branco) -> linha seguinte; depois do fim -> última linha. Sem linhas -> End.
Status lineStartContaining(flow::FlowSource&, const font::FontMetrics&, const Params&, const Hyphenator&,
                           flow::Offset pos, flow::Offset& lineStart);
}  // namespace cyd::layout
