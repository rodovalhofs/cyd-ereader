#pragma once
#include <cstdint>
#include "store/FileSystem.h"

namespace cyd::store {
using BookId = uint64_t;  // FNV-1a 64 (tamanho + primeiros 4.096 B); independente do nome do arquivo
// Lê do início de f (reposiciona com seek(0)).
Status computeBookId(File& f, BookId& out);
// 16 dígitos hex minúsculos + NUL.
void bookIdToHex(BookId id, char out[17]);
}  // namespace cyd::store
