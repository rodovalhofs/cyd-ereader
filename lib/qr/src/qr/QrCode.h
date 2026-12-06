#pragma once
// Código QR próprio e pequeno (fase 3): o endereço do servidor de envio na tela. Só o necessário: modo byte,
// versões 1 a 6 (até 41 x 41 módulos; 6-L cabe 134 bytes, 6-M 106 bytes), os 4 níveis de correção e a
// escolha da máscara pela penalidade da ISO/IEC 18004 (com a contagem de padrões de localizador do
// algoritmo de referência de Project Nayuki, MIT). Sem heap: ~0,5 KB de estado. Conferido nos testes contra
// matrizes geradas por outra implementação (segno), máscara a máscara.
#include <cstddef>
#include <cstdint>

namespace cyd::qr {

enum class Ecc : uint8_t { L, M, Q, H };

constexpr int kMinVersion = 1;
constexpr int kMaxVersion = 6;
constexpr int kMaxSize = 17 + 4 * kMaxVersion;  // 41

class QrCode {
 public:
  // Codifica `n` bytes com a menor versão em [minVersion, maxVersion] que comporte. mask -1 = a de menor
  // penalidade; 0..7 = fixa. false se não couber (ou parâmetros inválidos).
  bool encode(const uint8_t* data, size_t n, Ecc ecc, int mask = -1, int minVersion = kMinVersion,
              int maxVersion = kMaxVersion);
  bool encodeText(const char* text, Ecc ecc = Ecc::M, int mask = -1);

  int version() const { return version_; }
  int size() const { return size_; }
  int mask() const { return mask_; }
  Ecc ecc() const { return ecc_; }
  bool module(int x, int y) const;  // true = escuro; fora da matriz = claro

  // Penalidade da matriz atual (para os testes e para escolher a máscara).
  long penalty() const;

  // Capacidade em bytes (modo byte) de uma versão/nível.
  static int capacity(int version, Ecc ecc);

 private:
  void set(int x, int y, bool dark);
  void setFn(int x, int y, bool dark);
  bool isFn(int x, int y) const;
  void drawFunctionPatterns();
  void drawFinder(int cx, int cy);
  void drawAlignment(int cx, int cy);
  void drawFormatBits(int mask);
  void drawCodewords(const uint8_t* cw, size_t n);
  void applyMask(int mask);

  int version_ = 0;
  int size_ = 0;
  int mask_ = -1;
  Ecc ecc_ = Ecc::M;
  uint8_t mod_[(kMaxSize * kMaxSize + 7) / 8] = {0};
  uint8_t fn_[(kMaxSize * kMaxSize + 7) / 8] = {0};
};

// Reed-Solomon sobre GF(256) (polinômio 0x11D): resto de data por gerador de grau `degree` (<= 30).
void reedSolomon(const uint8_t* data, size_t n, int degree, uint8_t* out);
// 15 bits de formato (BCH + máscara 0x5412) para nível e máscara.
uint16_t formatBits(Ecc ecc, int mask);

}  // namespace cyd::qr
