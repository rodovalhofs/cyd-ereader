#pragma once
#include <cstddef>
#include <cstdint>

// Decodificador DEFLATE cru (RFC 1951), código próprio (ADR-0006 §2 permitia uzlib vendorizado; um decodificador
// próprio no estilo do "puff" dá a janela segmentada sem remendar o uzlib e cabe no mesmo estado de ~1 KB).
//
// Memória (o que o chamador precisa saber):
// - Janela de 32 KB em 4 segmentos de 8 KB fornecidos pelo chamador (Window) — 4 blocos independentes, que
//   cabem num heap fragmentado onde não há 32 KB contíguos (ADR-0006, arquitetura §5.2).
// - Estado (sizeof(Inflater)) ~1,3 KB, sem heap, sem recursão; pilha < 100 B por chamada.
// - A própria janela é o buffer de saída: o Sink recebe pedaços contíguos de até 8 KB que apontam para dentro
//   do segmento; valem só durante a chamada.
namespace cyd::inflate {
constexpr size_t kSegmentSize = 8192;
constexpr size_t kSegments = 4;
constexpr size_t kWindowSize = kSegmentSize * kSegments;  // 32 KB: distância máxima do DEFLATE

struct Window {
  uint8_t* seg[kSegments];  // cada um com kSegmentSize bytes; não precisam ser contíguos
};

class Source {
 public:
  virtual ~Source() = default;
  virtual int32_t read(uint8_t* dst, size_t n) = 0;  // > 0 bytes lidos; 0 = fim; < 0 = erro de E/S
};

class Sink {
 public:
  virtual ~Sink() = default;
  virtual bool write(const uint8_t* data, size_t n) = 0;  // false = parar (Outcome::SinkStopped)
};

enum class Outcome : uint8_t {
  Done,         // bloco final decodificado; bytes depois dele na entrada são ignorados
  Corrupt,      // fluxo inválido (código/tipo de bloco/distância/cabeçalho stored)
  InputEnded,   // a entrada acabou antes do bloco final
  IoError,      // Source devolveu erro
  SinkStopped,  // o Sink pediu para parar
  OutputLimit,  // a saída atingiria maxOut: o Sink recebeu exatamente maxOut bytes (anti zip bomb, RNF-06)
};

class Inflater {
 public:
  // Decodifica um fluxo inteiro. Tudo o que foi decodificado antes de um erro já chegou ao Sink.
  // O objeto pode ser reutilizado (cada run começa do zero).
  Outcome run(Source& in, const Window& w, Sink& out, uint32_t maxOut);
  uint32_t produced() const { return produced_; }

 private:
  bool ok() const { return fail_ == Outcome::Done; }
  void failWith(Outcome o) {
    if (ok()) fail_ = o;
  }
  int nextByte();
  uint32_t bits(int n);
  int decode(const uint16_t* count, const uint16_t* symbol);
  void put(uint8_t b);
  void flush();
  void stored();
  void codes();
  void fixedTables();
  void dynamicTables();

  Source* src_ = nullptr;
  Sink* sink_ = nullptr;
  Window win_{};
  uint32_t maxOut_ = 0;
  uint32_t produced_ = 0;
  uint32_t bitbuf_ = 0;
  uint16_t pos_ = 0;       // próxima posição na janela (0..32767)
  uint16_t outStart_ = 0;  // início dos bytes ainda não entregues ao Sink
  uint16_t pending_ = 0;   // bytes não entregues (nunca atravessam um segmento)
  uint16_t inPos_ = 0, inLen_ = 0;
  uint8_t bitcnt_ = 0;
  Outcome fail_ = Outcome::Done;  // Done = sem erro até agora
  uint16_t lenCount_[16];
  uint16_t lenSym_[288];
  uint16_t distCount_[16];
  uint16_t distSym_[30];
  uint8_t lengths_[320];
  uint8_t in_[256];
};
}  // namespace cyd::inflate
