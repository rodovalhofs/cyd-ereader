#pragma once
// Fakes para os testes de layout e leitor (só no PC; usam heap à vontade).
// FakeFlow: FlowSource sobre uma string UTF-8 em memória. Deslocamento = byte. Cada '\n' encerra um bloco
// ("linha por parágrafo"); BlockEnd tem offset no '\n' e nextOffset no byte seguinte; blockStartAtOrBefore
// devolve o byte depois do último '\n' (ou 0). No fim do texto, bloco com conteúdo recebe BlockEnd(size, size).
// Modo TxtLike (padrão) imita o TxtFlow real: sequências de espaço/tab viram UM item ' ' (offset no início
// da sequência, nextOffset no caractere seguinte); espaços no começo/fim do bloco somem; bloco vazio não
// gera BlockEnd. Modo Raw entrega cada espaço e cada '\n' (parágrafo vazio = BlockEnd sozinho), como um
// fluxo de EPUB poderia fazer.
#include <cstdint>
#include <string>
#include "flow/FlowSource.h"
#include "font/FontMetrics.h"

namespace testfake {

class FakeFlow : public cyd::flow::FlowSource {
 public:
  enum class Mode { TxtLike, Raw };
  explicit FakeFlow(std::string text, Mode mode = Mode::TxtLike) : s_(std::move(text)), mode_(mode) { seek(0); }

  cyd::flow::Offset size() const override { return static_cast<cyd::flow::Offset>(s_.size()); }
  cyd::Status seek(cyd::flow::Offset pos) override {
    ++seeks;
    cyd::Status st = cyd::Status::Ok;
    if (pos > s_.size()) {
      pos = size();
      st = cyd::Status::End;
    }
    pos_ = pos;
    pendingSpace_ = false;
    hasContent_ = pos < s_.size() && !(pos == 0 || s_[pos - 1] == '\n');
    return st;
  }
  cyd::flow::Item next() override {
    ++reads;
    for (;;) {
      if (failAt_ != kNever && pos_ >= failAt_) {
        err_ = cyd::Status::IoError;
        return make(cyd::flow::ItemKind::End, 0, size(), size());
      }
      const cyd::flow::Offset p = pos_;
      if (p >= s_.size()) {
        if (hasContent_) {
          hasContent_ = false;
          return make(cyd::flow::ItemKind::BlockEnd, U'\n', p, p);
        }
        return make(cyd::flow::ItemKind::End, 0, p, p);
      }
      const uint8_t b = static_cast<uint8_t>(s_[p]);
      if (b == '\n') {
        ++pos_;
        pendingSpace_ = false;
        if (hasContent_ || mode_ == Mode::Raw) {
          hasContent_ = false;
          return make(cyd::flow::ItemKind::BlockEnd, U'\n', p, p + 1);
        }
        continue;
      }
      if ((b == ' ' || b == '\t') && mode_ == Mode::TxtLike) {
        if (hasContent_ && !pendingSpace_) {
          pendingSpace_ = true;
          spaceAt_ = p;
        }
        ++pos_;
        continue;
      }
      if (pendingSpace_) {  // o espaço colapsado sai antes do próximo caractere
        pendingSpace_ = false;
        return make(cyd::flow::ItemKind::Char, U' ', spaceAt_, p);
      }
      const uint32_t len = b < 0x80 ? 1 : (b >> 5) == 0x6 ? 2 : (b >> 4) == 0xE ? 3 : 4;
      char32_t cp = len == 1 ? b : len == 2 ? (b & 0x1F) : len == 3 ? (b & 0x0F) : (b & 0x07);
      for (uint32_t i = 1; i < len && p + i < s_.size(); ++i) cp = (cp << 6) | (static_cast<uint8_t>(s_[p + i]) & 0x3F);
      pos_ = p + len;
      hasContent_ = true;
      return make(cyd::flow::ItemKind::Char, cp, p, pos_);
    }
  }
  cyd::Status lastError() const override { return err_; }
  cyd::flow::Offset blockStartAtOrBefore(cyd::flow::Offset pos) override {
    ++blockScans;
    if (pos > s_.size()) pos = size();
    while (pos > 0 && s_[pos - 1] != '\n') --pos;
    return pos;
  }

  void failFrom(cyd::flow::Offset at) { failAt_ = at; }
  void resetCounters() { seeks = reads = blockScans = 0; }

  uint32_t seeks = 0, reads = 0, blockScans = 0;

 private:
  static cyd::flow::Item make(cyd::flow::ItemKind k, char32_t cp, cyd::flow::Offset off, cyd::flow::Offset nxt) {
    cyd::flow::Item it{};
    it.kind = k;
    it.cp = cp;
    it.offset = off;
    it.nextOffset = nxt;
    it.block = cyd::flow::BlockKind::Paragraph;
    return it;
  }
  static constexpr cyd::flow::Offset kNever = 0xFFFFFFFFu;
  std::string s_;
  Mode mode_;
  cyd::flow::Offset pos_ = 0;
  cyd::flow::Offset failAt_ = kNever;
  cyd::flow::Offset spaceAt_ = 0;
  bool pendingSpace_ = false;
  bool hasContent_ = false;
  cyd::Status err_ = cyd::Status::Ok;
};

// Fonte proporcional de teste: espaço 4, minúsculas 6, 'm'/'w' 9, maiúsculas 8, '-' 5,
// acentuados/Latin (>= U+0080) 7, glifos largos (>= U+3000) 16; U+00AD (hífen suave) 7 — o layout deve zerá-lo.
class PropMetrics : public cyd::font::FontMetrics {
 public:
  uint16_t advance(char32_t cp) const override {
    if (cp == U' ') return 4;
    if (cp == U'-') return 5;
    if (cp == U'm' || cp == U'w') return 9;
    if (cp >= U'a' && cp <= U'z') return 6;
    if (cp >= U'A' && cp <= U'Z') return 8;
    if (cp >= 0x3000) return 16;
    if (cp >= 0x80) return 7;
    return 6;
  }
  bool has(char32_t) const override { return true; }
  uint16_t lineHeight() const override { return 16; }
  uint16_t ascent() const override { return 12; }
};

// Gerador determinístico (LCG) para os testes de propriedade.
struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed) {}
  uint32_t next() {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
  }
  uint32_t below(uint32_t n) { return n ? next() % n : 0; }
};

// Texto aleatório com palavras de tamanhos variados (inclui palavras maiores que a linha), acentos,
// glifos largos, espaços duplos, linhas em branco, recuo com espaços e blocos longos.
inline std::string randomText(Rng& r, uint32_t words) {
  static const char* const kPieces[] = {"a", "e", "o", "m", "w", "s", "t", "r", "n", "Q",
                                        "\xC3\xA1", "\xC3\xA7", "\xC3\xA3", "\xC3\xA9", "\xE3\x81\x82", "-"};
  std::string out;
  for (uint32_t i = 0; i < words; ++i) {
    uint32_t len = 1 + r.below(r.below(10) == 0 ? 60 : 9);
    for (uint32_t k = 0; k < len; ++k) out += kPieces[r.below(sizeof(kPieces) / sizeof(kPieces[0]))];
    uint32_t sep = r.below(40);
    if (sep == 0) out += "\n\n";
    else if (sep == 1) out += "\n   ";
    else if (sep < 4) out += "\n";
    else if (sep < 6) out += "  ";
    else out += " ";
  }
  return out;
}

}  // namespace testfake
