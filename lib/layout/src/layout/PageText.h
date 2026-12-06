// Cache de texto da página (issue #3, arquitetura §6): a página é decodificada UMA vez — uma passada pelo
// fluxo — num buffer compacto (glifo já trocado pelo substituto + x já justificado), e as faixas são
// desenhadas desse buffer, sem seek nem decodificação por faixa. drawLine/drawBand sem cache reproduzem o
// caminho antigo (ler a linha do fluxo a cada faixa), usado como referência e no build CYD_PERF_LEGACY.
// Sem heap: o PageText é estático no chamador (~4,3 KB: 1.024 × 4 B + 32 linhas × 6 B).
#pragma once
#include <cstdint>
#include "core/Status.h"
#include "flow/FlowSource.h"
#include "font/FontMetrics.h"
#include "layout/Layout.h"

namespace cyd::layout {

// Limite de glifos desenháveis por página (espaços não ocupam lugar). Medido no PC (test_integration,
// teste-16.vlw, 240x320, margem 10): até ~300 glifos por página de texto real. Com a menor fonte prevista
// (13 px) a densidade sobe ~(16/13)² ≈ 1,5× -> ~450; com margem 0, ~520. 1.024 dá folga de ~2×.
// Texto patológico ("iiii...", avanço 2-3 px, ~20 linhas × ~100) passa disso: as linhas que não couberem
// são desenhadas do fluxo (correto, só mais lento) — nunca há corte nem heap.
constexpr uint16_t kMaxPageGlyphs = 1024;

// Estilo de um glifo desenhado (fase 2c): negrito e itálico sintéticos (não há fontes bold/italic na flash).
constexpr uint8_t kGlyphBold = 1;
constexpr uint8_t kGlyphItalic = 2;

class GlyphSink {
 public:
  virtual ~GlyphSink() = default;
  // y = topo da linha relativo à faixa (pode ser negativo: a linha começa na faixa de cima).
  // style = kGlyphBold | kGlyphItalic (negrito/itálico sintéticos; o x já conta o 1 px a mais do negrito).
  virtual void glyph(uint16_t cp, int16_t x, int16_t y, uint8_t style) = 0;
};

struct LineText {
  uint16_t first;  // índice do 1º glifo em PageText::cp/x
  uint16_t count;
  bool complete;   // false: faltou espaço no buffer; a linha é desenhada do fluxo
};

struct PageText {
  flow::Offset start = 0, end = 0;  // identidade da página que gerou o cache
  uint8_t lineCount = 0;
  bool valid = false;
  uint16_t glyphCount = 0;
  LineText lines[kMaxLines] = {};
  uint16_t cp[kMaxPageGlyphs] = {};  // glifo a desenhar (BMP; ausente -> U+FFFD ou '?')
  uint8_t x[kMaxPageGlyphs] = {};    // x absoluto do glifo; glifos com x > 255 (fora de uma tela de
                                     // até 256 px) não são guardados
  uint8_t style[kMaxPageGlyphs] = {};  // kGlyphBold | kGlyphItalic (fase 2c, +1 KB)
  // A chave é só a página: quem troca fonte ou Params com o livro aberto precisa chamar invalidate()
  // (hoje o ReaderScreen invalida em open()/close(), únicos pontos onde fonte e Params mudam).
  bool matches(const Page& p) const { return valid && p.start == start && p.end == end && p.count == lineCount; }
  void invalidate() { valid = false; }
};

// Uma passada: seek(início da 1ª linha) e next() até page.end. Erro de E/S -> esse Status (out inválido).
// maxGlyphs <= kMaxPageGlyphs (testes usam menos para exercitar o transbordo).
Status buildPageText(flow::FlowSource& flow, const font::FontMetrics& fm, const Params& p, const Page& page,
                     PageText& out, uint16_t maxGlyphs = kMaxPageGlyphs);

// Caminho antigo: seek(line.start) e decodifica a linha (contrato do Line em Layout.h).
Status drawLine(flow::FlowSource& flow, const font::FontMetrics& fm, const Params& p, const Line& line, int16_t y0,
                GlyphSink& sink);

// Desenha as linhas que cruzam [y0, y0 + bandH). Com `text` válido para `page`, sem tocar no fluxo
// (exceto linhas incompletas); com nullptr ou cache de outra página, lê cada linha do fluxo.
Status drawBand(const Page& page, const PageText* text, flow::FlowSource& flow, const font::FontMetrics& fm,
                const Params& p, int16_t y0, uint16_t bandH, GlyphSink& sink);

}  // namespace cyd::layout
