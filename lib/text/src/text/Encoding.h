#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::text {
enum class Encoding : uint8_t { Utf8, Cp1252 };
// 3 se buf começa com BOM UTF-8, senão 0.
size_t utf8BomLength(const uint8_t* buf, size_t len);
// Regras do ADR-0005 §7: BOM -> UTF-8; nenhuma sequência inválida -> UTF-8; senão UTF-8 só se as sequências
// multibyte válidas forem >= 1/4 das inválidas, e CP1252 caso contrário. Se atEof = false, ignora sequência
// incompleta no fim da amostra.
Encoding detectEncoding(const uint8_t* sample, size_t len, bool atEof);
}  // namespace cyd::text
