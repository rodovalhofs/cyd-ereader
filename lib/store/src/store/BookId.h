#pragma once
#include <cstddef>
#include <cstdint>
#include "store/FileSystem.h"

namespace cyd::store {
using BookId = uint64_t;  // FNV-1a 64 (tamanho + primeiros 4.096 B); independente do nome do arquivo
constexpr size_t kBookIdPrefixBytes = 4096;  // bytes do começo do arquivo que entram no hash
// Lê do início de f (reposiciona com seek(0)).
Status computeBookId(File& f, BookId& out);
// Mesmo hash a partir do começo do arquivo já lido: prefix = primeiros min(n, kBookIdPrefixBytes) bytes
// (n precisa ser >= min(fileSize, kBookIdPrefixBytes)). Evita reler o cartão ao abrir (issue #3).
BookId bookIdFromPrefix(const uint8_t* prefix, size_t n, uint64_t fileSize);
// 16 dígitos hex minúsculos + NUL.
void bookIdToHex(BookId id, char out[17]);
}  // namespace cyd::store
