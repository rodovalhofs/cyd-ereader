#pragma once
#include <cstddef>
#include <cstdint>
#include "store/FileSystem.h"

namespace cyd::store {
// Protocolo .tmp/.bak do ADR-0012: grava path.tmp, relê e confere (tamanho + conteúdo), move o atual para
// path.bak, renomeia o tmp. Gravação curta/corrompida não acusada pelo write -> IoError e X intacto.
Status writeAtomically(FileSystem& fs, const char* path, const uint8_t* data, size_t len);
// Lê path; se ausente ou ilegível, recupera de path.bak. NotFound se nenhum existir.
// Truncated se len > cap (outLen = tamanho real do arquivo).
Status readWithRecovery(FileSystem& fs, const char* path, uint8_t* buf, size_t cap, size_t& outLen);
// Lê só path.bak (o chamador usa quando X foi lido mas não interpreta — ADR-0012 §4). Mesmos Status.
Status readBackup(FileSystem& fs, const char* path, uint8_t* buf, size_t cap, size_t& outLen);
}  // namespace cyd::store
