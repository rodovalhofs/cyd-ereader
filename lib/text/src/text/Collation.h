#pragma once

namespace cyd::text {
// Colação pt-BR: compara dobrando acentos e caixa (Á->a, ç->c); empate -> byte a byte.
// Devolve <0, 0, >0.
int compareTitles(const char* utf8a, const char* utf8b);
}  // namespace cyd::text
