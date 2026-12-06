#pragma once
// Nome do arquivo baixado (RF-25/RF-26, ADR-0009 §6, ADR-0012): /books/<coleção>/<título><ext>, seguro para
// FAT32 com nomes longos. Acentos e outros caracteres Unicode ficam (o FatFs do ESP32 precisa estar com a
// API em UTF-8 — confirmar na placa); os proibidos no FAT (\ / : * ? " < > | e controles) são trocados ou
// removidos; pontos e espaços nas pontas saem (nome começando com "." some da biblioteca, ADR-0012); nomes
// reservados do DOS (CON, NUL, COM1...) ganham "_". O caminho inteiro cabe em kMaxBookPath, com folga para
// o ".part" do download e o buffer de 160 B do leitor. Se o nome já existir: " (2)", " (3)"... até 99.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "store/FileSystem.h"

namespace cyd::catalog {

constexpr const char* kBooksRoot = "/books";
constexpr const char* kDefaultCollection = "Downloads";  // ADR-0009 §6
constexpr size_t kMaxBookPath = 154;   // bytes sem NUL: + ".part" + NUL = 160 (net::kMaxPath)
constexpr size_t kMaxCollection = 48;  // bytes do nome da coleção

// Saneia um componente de caminho (nome de pasta ou arquivo sem extensão) em até maxBytes bytes (sem NUL;
// out precisa de maxBytes + 1). Devolve o tamanho (0 se nada sobrou).
size_t sanitizeComponent(const char* in, char* out, size_t maxBytes);

// Monta o caminho final, livre no `fs`. collection vazia/nula -> kDefaultCollection; título vazio -> "Livro".
// ext com o ponto (".epub", ".txt"). Ok; Truncated se cap < kMaxBookPath + 1; IoError se não achou nome livre.
Status makeDownloadPath(store::FileSystem& fs, const char* collection, const char* title, const char* ext, char* out,
                        size_t cap);

}  // namespace cyd::catalog
