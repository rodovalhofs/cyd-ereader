#pragma once
#include <cstddef>
#include "core/Status.h"

namespace cyd::store {
// Códec chave=valor (uma por linha): o parse chama onPair para cada linha válida; linhas ruins são ignoradas.
// key/value são terminados em NUL e válidos só durante o callback.
Status parseKeyValues(const char* text, size_t len,
                      void (*onPair)(const char* key, const char* value, void* ctx), void* ctx);
}  // namespace cyd::store
