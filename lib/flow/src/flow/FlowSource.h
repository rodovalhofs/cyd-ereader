#pragma once
#include <cstdint>
#include "core/Status.h"

namespace cyd::flow {
using Offset = uint32_t;
enum class ItemKind : uint8_t { Char, BlockEnd, End };
enum class BlockKind : uint8_t { Paragraph /* F2: H1..H6, Quote, ListItem, Rule, Image */ };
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
};

class FlowSource {
 public:
  virtual ~FlowSource() = default;
  virtual Offset size() const = 0;
  virtual Status seek(Offset pos) = 0;  // pos precisa ser fronteira de code point
  virtual Item next() = 0;              // avança; End no fim; erro de E/S -> End + lastError()
  virtual Status lastError() const = 0;
  // TXT: limite de parágrafo ou corte forçado. Erro de E/S -> lastError() != Ok (conferir sempre depois).
  virtual Offset blockStartAtOrBefore(Offset pos) = 0;
};
}  // namespace cyd::flow
