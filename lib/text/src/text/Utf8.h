#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::text {
constexpr char32_t kReplacement = 0xFFFD;
// Decodifica 1 code point em buf[pos..len); avança pos >= 1. Sequência inválida, overlong, surrogate
// ou truncada -> kReplacement, avançando o maior prefixo válido ("maximal subpart", Unicode §3.9; mínimo
// 1 byte) — é o oráculo de test/fixtures/txt/utf8_invalido.esperado.txt. Nunca lê além de len.
char32_t decodeUtf8(const uint8_t* buf, size_t len, size_t& pos);
// Codifica cp em UTF-8; devolve 1..4 bytes escritos.
size_t encodeUtf8(char32_t cp, char out[4]);
}  // namespace cyd::text
