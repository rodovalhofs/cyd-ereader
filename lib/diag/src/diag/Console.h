// Console serial de diagnóstico (bancada de desempenho, issue #3; irq/sleep para o sono remoto): leitor de linhas sem bloqueio e
// interpretação dos comandos. Puro (sem Arduino): o App lê os bytes do Serial e executa o Command.
#pragma once
#include <cstddef>
#include <cstdint>

namespace cyd::diag {

// Junta bytes até \n (ou \r). \r\n conta uma linha só. Linha maior que kMax é descartada inteira.
class LineReader {
 public:
  static constexpr size_t kMax = 200;
  bool push(char c);  // true quando uma linha terminou (disponível em line() até o próximo push)
  const char* line() const { return buf_; }
  bool endedWithCr() const { return lastCr_; }  // a última linha terminou em CR (o LF do CRLF pode vir)

 private:
  char buf_[kMax + 1] = {0};
  size_t len_ = 0;
  bool overflow_ = false;
  bool lastCr_ = false;
};

enum class CmdKind : uint8_t { None, Help, Heap, Irq, Sleep, Bench, BenchBack, Unknown };

struct Command {
  static constexpr size_t kPathMax = 160;      // = ReaderScreen::kPathMax
  static constexpr uint32_t kMaxPages = 65535;  // limite do histograma da bancada (diag::LatencyHistogram)
  CmdKind kind = CmdKind::None;
  char path[kPathMax] = {0};
  uint32_t pages = 0;   // n viradas (1..kMaxPages)
  uint32_t offset = 0;  // deslocamento de abertura (padrão 0: início do livro)
};

// Sintaxe:
//   help | heap | irq | sleep
//   bench  <caminho> <n> [deslocamento]   abre o livro e vira n páginas para a frente
//   benchb <caminho> <n> [deslocamento]   idem e depois n para trás
// O caminho pode ter espaços (os números são lidos do fim da linha) ou vir entre aspas.
// false em erro de sintaxe (kind = Unknown para comando desconhecido). Linha vazia -> true, kind None.
bool parseCommand(const char* line, Command& out);

}  // namespace cyd::diag
