#pragma once
#include <cstdint>

namespace cyd::font {
class FontMetrics {
 public:
  virtual ~FontMetrics() = default;
  virtual uint16_t advance(char32_t cp) const = 0;  // glifo ausente -> avanço do substituto
  virtual bool has(char32_t cp) const = 0;
  virtual uint16_t lineHeight() const = 0;  // ascent + descent
  virtual uint16_t ascent() const = 0;
};
}  // namespace cyd::font
