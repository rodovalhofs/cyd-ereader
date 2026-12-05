#pragma once
#include <cstdint>
#include "core/Status.h"
#include "flow/FlowSource.h"
#include "font/FontMetrics.h"
#include "layout/Hyphenator.h"

namespace cyd::layout {
struct Params {
  uint16_t width, height;  // área da página em px (240x320 em retrato)
  uint16_t marginL, marginR, marginT, marginB;
  uint16_t footerHeight;   // rodapé de percentual
  uint8_t lineSpacingPct;  // 100 = lineHeight da fonte
  uint16_t indentPx, paragraphGapPx;
  bool justify;
};
// Contrato da linha (para o PageRenderer):
// - `start` = deslocamento do 1º item desenhável da linha (normalizado: espaços do começo e linhas em
//   branco que o fluxo não emite ficam antes dele). `end` = início normalizado da linha seguinte; os
//   itens em [start, end) incluem os espaços finais e o BlockEnd, que não são desenhados. Assim cada
//   linha tem um único deslocamento, chegue-se a ela pela ida, pela volta ou por openAt.
// - Desenho: seek(start) e desenhar os Char até `end`, sem os espaços (U+0020/tab) finais; U+00AD (hífen
//   suave) tem largura 0 e não é desenhado; se `hyphenated`, desenhar '-' depois do último caractere.
// - x inicial = marginL + (firstOfBlock ? indentPx : 0); `width` = largura do conteúdo, sem o recuo,
//   incluindo o '-' acrescentado. Invariante (RF-06): recuo + width <= width - marginL - marginR (exceto
//   um único glifo mais largo que a área inteira, que entra sozinho para garantir progresso).
// - `spaces` = espaços internos do conteúdo (pontos de justificação). Justificar se Params.justify &&
//   !lastOfBlock: extra = (largura útil - recuo - width) dividido entre os `spaces`.
// - `y` = topo da linha (a linha ocupa [y, y + lineHeight)); linhas seguintes andam
//   lineHeight*lineSpacingPct/100, mais paragraphGapPx antes de uma linha que abre bloco (nunca na 1ª da
//   página). Uma linha cabe se y + lineHeight <= height - marginB - footerHeight (a 1ª sempre entra).
struct Line {
  flow::Offset start, end;
  uint16_t y, width;
  uint8_t spaces;
  bool firstOfBlock, lastOfBlock, hyphenated;
};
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
