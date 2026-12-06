// Desenho rápido de glifos VLW (fase 2b, issue #5): copia o bitmap de 8 bits de alfa de um glifo direto no
// buffer RGB565 da faixa, com uma tabela de 256 cores pré-misturadas (frente sobre fundo). Substitui o
// drawChar da LovyanGFX na página de leitura quando o VLW está mapeado em memória (flash ou RAM): aquele
// caminho pinta o fundo da célula e cada pixel de borda com um writeFillRect de 1x1 (~19 µs por glifo).
// A faixa já está pintada com a cor de fundo, então só os pixels com alfa > 0 são escritos.
// Puro (sem Arduino): testado no PC (test_font).
#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::font {

// Cabeçalho de um glifo no VLW (7 inteiros de 32 bits big-endian a partir de 24 + 28 * índice).
struct VlwGlyph {
  uint32_t cp;
  int32_t height, width, advance, dY, dX;
};

// Lê o cabeçalho do glifo `index`. false se a tabela não couber em len.
bool vlwGlyphHeader(const uint8_t* vlw, uint32_t len, uint32_t index, VlwGlyph& out);

// Tabela de cores para o alfa 0..255, com a MESMA conta da LovyanGFX (fillbg): canais RGB888 expandidos
// do RGB565 (c5 << 3 | c5 >> 2), p = 1 + alfa, (frente * p + fundo * (257 - p)) >> 8, de volta a RGB565.
// lut[255] = frente exata. swapBytes: grava os 2 bytes trocados (formato do sprite de 16 bits da LovyanGFX).
void buildBlendLut565(uint16_t fg565, uint16_t bg565, uint16_t lut[256], bool swapBytes);

// Desenha o bitmap w x h (alfa por byte, linha a linha) com o canto em (x, y) no buffer dstW x dstH,
// recortado nas bordas. Alfa 0 não escreve.
void blitAlpha8(uint16_t* dst, int dstW, int dstH, int x, int y, const uint8_t* alpha, int w, int h,
                const uint16_t lut[256]);

// Fase 2c (EPUB): negrito e itálico SINTÉTICOS (não há fontes bold/italic na flash — orçamento da 1.0).
// bold: cada pixel recebe max(alfa[c], alfa[c-1]) — o glifo engorda 1 px à direita (o layout já conta o 1 px a
// mais no avanço). italic: a linha r do bitmap anda floor((baseRow - r) / 4) px para a direita (inclinação de
// ~14°; baseRow = linha da base no bitmap, = dY do VLW): o que fica acima da base inclina para a direita.
void blitAlpha8Styled(uint16_t* dst, int dstW, int dstH, int x, int y, const uint8_t* alpha, int w, int h,
                      const uint16_t lut[256], bool bold, bool italic, int baseRow);

}  // namespace cyd::font
