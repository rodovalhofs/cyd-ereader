#pragma once
#include <cstdint>
#include "core/Status.h"

namespace cyd::flow {
using Offset = uint32_t;
enum class ItemKind : uint8_t { Char, BlockEnd, End };
// Tipo do bloco (ADR-0006 §4). O TXT só produz Paragraph; o EPUB, todos (mesma ordem do epub::BlockType).
enum class BlockKind : uint8_t { Paragraph, H1, H2, H3, H4, H5, H6, Quote, ListItem, Rule, Image };
inline bool isHeading(BlockKind k) { return k >= BlockKind::H1 && k <= BlockKind::H6; }
struct Style {
  bool bold = false, italic = false;
};
struct Item {
  ItemKind kind;
  char32_t cp;
  Offset offset;      // início do item no fluxo
  Offset nextOffset;  // início do próximo item
  BlockKind block;
  Style style;
  // Bloco de continuação (EPUB: <br>, texto retomado depois de imagem, corte forçado): é uma linha nova do
  // MESMO bloco lógico — sem recuo de primeira linha nem espaço extra antes. Vale para todos os Char dele.
  bool continuation = false;
};

class FlowSource {
 public:
  virtual ~FlowSource() = default;
  virtual Offset size() const = 0;
  virtual Status seek(Offset pos) = 0;  // pos precisa ser fronteira de code point
  virtual Item next() = 0;              // avança; End no fim; erro de E/S -> End + lastError()
  virtual Status lastError() const = 0;
  // TXT: limite de parágrafo ou corte forçado; EPUB: o marcador de início de bloco anterior (inclusive o de
  // continuação). Erro de E/S -> lastError() != Ok (conferir sempre depois).
  virtual Offset blockStartAtOrBefore(Offset pos) = 0;
};
}  // namespace cyd::flow
