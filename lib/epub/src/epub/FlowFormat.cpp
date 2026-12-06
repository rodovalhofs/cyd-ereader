#include "epub/FlowFormat.h"

#include "text/Utf8.h"

namespace cyd::epub {
namespace {
void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
}  // namespace

uint32_t anchorHash(const char* s, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; ++i) {
    h ^= static_cast<uint8_t>(s[i]);
    h *= 16777619u;
  }
  return h == 0 ? 1u : h;
}

void writeFlowHeader(const FlowHeader& h, uint8_t out[kFlowHeaderSize]) {
  out[0] = 'C';
  out[1] = 'Y';
  out[2] = 'D';
  out[3] = 'F';
  out[4] = h.version;
  out[5] = static_cast<uint8_t>(kFlowHeaderSize);
  out[6] = static_cast<uint8_t>(h.flags);
  out[7] = static_cast<uint8_t>(h.flags >> 8);
  put32(out + 8, h.bodySize);
  put32(out + 12, h.sourceCrc);
}

bool parseFlowHeader(const uint8_t* b, size_t n, FlowHeader& out) {
  if (n < kFlowHeaderSize || b[0] != 'C' || b[1] != 'Y' || b[2] != 'D' || b[3] != 'F') return false;
  if (b[4] != kFlowVersion || b[5] != kFlowHeaderSize) return false;
  out.version = b[4];
  out.flags = static_cast<uint16_t>(b[6] | (b[7] << 8));
  out.bodySize = get32(b + 8);
  out.sourceCrc = get32(b + 12);
  return true;
}

Token decodeToken(const uint8_t* buf, size_t len, size_t pos) {
  Token t{TokenKind::Truncated, 0, 0, BlockType::Paragraph, false, 0};
  if (pos >= len) return t;
  const uint8_t b = buf[pos];
  if (b == kMarkBlock || b == kMarkStyle) {
    if (pos + 1 >= len) return t;
    const uint8_t k = buf[pos + 1];
    t.len = 2;
    if (b == kMarkBlock) {
      t.kind = TokenKind::Block;
      uint8_t type = k & 0x1F;
      if (type < static_cast<uint8_t>(BlockType::Paragraph) || type > static_cast<uint8_t>(BlockType::Image))
        type = static_cast<uint8_t>(BlockType::Paragraph);  // tipo desconhecido (versão futura): parágrafo
      t.block = static_cast<BlockType>(type);
      t.continuation = (k & kContinuation) != 0;
    } else {
      t.kind = TokenKind::Style;
      t.style = k & (kStyleBold | kStyleItalic);
    }
    return t;
  }
  size_t p = pos;
  t.kind = TokenKind::Char;
  t.cp = text::decodeUtf8(buf, len, p);
  t.len = static_cast<uint8_t>(p - pos);
  return t;
}
}  // namespace cyd::epub
