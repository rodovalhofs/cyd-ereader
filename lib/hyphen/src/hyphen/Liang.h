#pragma once
#include <cstddef>
#include <cstdint>
#include "layout/Hyphenator.h"

// Hifenização de Liang (ADR-0007) com padrões compilados por tools/hyphen/gen_trie.py (hyph-pt, BSD-3).
// Custo: padrões const na flash (~1,2 KB para pt); por chamada, ~200 B de pilha; sem heap.
//
// Regras de breaks() (índice k = quebra antes de word[k]; a parte esquerda é word[0..k)):
// 1. Se a palavra tiver U+00AD, só valem os pontos logo depois de cada U+00AD (sem mínimos).
// 2. Senão: quebra depois de cada '-' explícito (sem inserir outro hífen — o layout vê o '-' em word[k-1]) e,
//    com padrões, Liang dentro de cada trecho de letras (pontuação, dígitos, aspas e hífens separam trechos),
//    respeitando leftMin/rightMin do trecho (pt: 2 e 3). Trechos com mais de kMaxSegment letras não são
//    hifenizados.
// Letras: ASCII, Latin-1 e Latin Extended-A; maiúsculas ASCII/Latin-1 são reduzidas antes de consultar o trie.
//
// Formato dos padrões (gerado; ver tools/hyphen/gen_trie.py):
//   trie:   nó = [cabeçalho] [índice de vetor]? [filho]*; cabeçalho bits 0-5 = nº de filhos, bit 6 = tem vetor;
//           filho interno = [símbolo] [deslocamento u16 LE]; filho folha = [símbolo | 0x80] [índice de vetor]
//   values: vetores [n] [(posição << 4) | valor]*n; valueOffsets[índice] = início do vetor
//   símbolos = 1 + índice no alfabeto ordenado (que inclui '.', a borda da palavra)
namespace cyd::hyphen {
constexpr uint8_t kMaxSegment = 64;

struct Patterns {
  const char32_t* alphabet;
  uint8_t alphabetSize;
  const uint8_t* trie;
  const uint8_t* values;
  const uint16_t* valueOffsets;
  uint8_t leftMin, rightMin;
  size_t flashBytes;
};

// "pt", "pt-BR", "pt_PT", "por" (maiúsculas ou minúsculas) -> padrões do português; outro idioma -> nullptr.
const Patterns* patternsForLanguage(const char* lang);

class LiangHyphenator : public layout::Hyphenator {
 public:
  explicit LiangHyphenator(const Patterns* p) : p_(p) {}  // nullptr: só U+00AD e hífen explícito
  uint8_t breaks(const char32_t* word, uint8_t len, uint8_t* out, uint8_t max) const override;

 private:
  void segment(const char32_t* word, uint8_t start, uint8_t len, uint8_t* points) const;
  const Patterns* p_;
};
}  // namespace cyd::hyphen
