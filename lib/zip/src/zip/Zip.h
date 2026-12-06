#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "inflate/Inflater.h"
#include "store/FileSystem.h"

// Leitor de ZIP em streaming (ADR-0006 §1). Nada do diretório central fica na memória: cada busca percorre o
// diretório lendo blocos de 512 B. Memória: sizeof(Archive) (< 1 KB), sem heap, sem recursão.
//
// Regras:
// - Tamanhos, CRC e método vêm SEMPRE do diretório central (data descriptors e cabeçalhos locais zerados são
//   irrelevantes); do cabeçalho local só se usa o comprimento do nome e do extra LOCAL para achar os dados.
// - Zip64 (EOCD64 + localizador, extra 0x0001) é aceito enquanto os valores couberem em 32 bits (o
//   store::File é de 32 bits); acima disso -> Unsupported.
// - Nomes inseguros (vazios, absolutos, com "..", "\", "X:" ou NUL) e nomes maiores que kMaxName nunca
//   aparecem no scan nem casam no find (path traversal, entrada de nome gigante).
// - Nome repetido: vale a PRIMEIRA ocorrência no diretório central (determinístico).
namespace cyd::zip {
constexpr size_t kMaxName = 255;

struct Entry {
  uint32_t localOffset = 0;
  uint32_t compressedSize = 0;
  uint32_t uncompressedSize = 0;
  uint32_t crc32 = 0;
  uint16_t method = 0;  // 0 = stored, 8 = deflate; outros -> extract devolve Unsupported
  uint16_t flags = 0;   // bit 0 = criptografado
  bool encrypted() const { return (flags & 1u) != 0; }
};

bool isSafeName(const char* name, size_t len);

class Archive {
 public:
  // Localiza o EOCD lendo o fim do arquivo em blocos (até 64 KB de comentário) e confere os limites do
  // diretório central. Corrupt: não é ZIP / truncado / EOCD inconsistente. IoError. Unsupported: multivolume.
  Status open(store::File& f);
  uint32_t entryCount() const { return count_; }
  // visit(nome terminado em NUL, comprimento, entrada, ctx) -> false para parar. Corrupt se o diretório
  // estiver inconsistente (assinatura, tamanhos fora do diretório), mesmo que algumas entradas já tenham saído.
  using Visitor = bool (*)(const char* name, size_t len, const Entry& e, void* ctx);
  Status scan(Visitor visit, void* ctx);
  // Primeira entrada com o nome exato (bytes). NotFound / Corrupt / IoError.
  Status find(const char* name, Entry& out);

 private:
  bool fill(uint32_t pos);
  bool readAt(uint32_t pos, uint8_t* dst, size_t n);
  Status findEocd(uint32_t& eocdPos);

  store::File* f_ = nullptr;
  uint32_t cdOffset_ = 0, cdSize_ = 0, count_ = 0;
  uint32_t bufPos_ = 0;  // posição no arquivo de buf_[0]
  uint16_t bufLen_ = 0;
  uint8_t buf_[512];
  char name_[kMaxName + 1];
};

struct Limits {
  uint32_t maxOutput = 8u << 20;   // RNF-06 / ADR-0006: 8 MB por entrada; declarado acima disso -> TooLarge
  uint16_t maxRatio = 100;         // razão máxima saída/entrada...
  uint32_t ratioFloor = 4u << 20;  // ...aplicada só acima de 4 MB (capítulos repetitivos reais passam de 100:1)
};

enum class ExtractStatus : uint8_t {
  Ok,           // completo, CRC confere
  CrcMismatch,  // completo, mas o CRC não confere (dados entregues mesmo assim)
  Truncated,    // parou num limite (tamanho declarado, razão ou maxOutput): o Sink recebeu um prefixo válido
  TooLarge,     // recusado antes de começar (tamanho declarado > maxOutput)
  Corrupt,      // fluxo DEFLATE inválido, entrada termina antes da hora ou cabeçalho local inválido
  Unsupported,  // método diferente de 0/8
  Encrypted,    // bit 0 dos flags
  IoError,
  Stopped,      // o Sink pediu para parar
};
struct ExtractResult {
  ExtractStatus status;
  uint32_t produced;  // bytes entregues ao Sink
};

// Extrai uma entrada em streaming. A janela é usada também como buffer das entradas stored. O Sink recebe
// pedaços de até 8 KB. Nunca entrega mais que min(declarado, maxOutput, razão).
ExtractResult extract(store::File& f, const Entry& e, inflate::Inflater& inf, const inflate::Window& w,
                      inflate::Sink& out, const Limits& lim = Limits());
}  // namespace cyd::zip
