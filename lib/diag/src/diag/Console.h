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

enum class CmdKind : uint8_t {
  None, Help, Heap, Irq, Sleep, Bench, BenchBack, Tap, Shot, Put, Ldr, Font, Glyphs,
  Bookmark,  // bm add | list | go N | del N (fase 5)
  Library,   // lib sort recent|title|author | lib list (fase 5)
  Clock,     // hora [<epoch UTC>] (fase 5: testar o relógio do menu antes do NTP)
  BookEnd,   // fim: vai à última página do livro aberto (issue #25: testar a tela de fim do livro)
  Unknown
};

// Marcadores pelo console (fase 5): add marca a página atual; go/del usam o número da lista (1..N).
enum class BmOp : uint8_t { Add, List, Go, Del };
// Biblioteca pelo console (fase 5): sort troca a ordem (gravada nas configurações); list lista a pasta atual.
enum class LibOp : uint8_t { Sort, List };
enum class LibSortKey : uint8_t { Title, Recent, Author };

// Memória da fonte de leitura (comando "fonte"): flash = lida direto da flash (padrão 0.3.0); ram = cópia na RAM
// (o caminho da 0.2.0, para a comparação A/B com a bancada).
enum class FontMem : uint8_t { Flash, Ram };

struct Command {
  static constexpr size_t kPathMax = 160;      // = ReaderScreen::kPathMax
  static constexpr uint32_t kMaxPages = 65535;  // limite do histograma da bancada (diag::LatencyHistogram)
  CmdKind kind = CmdKind::None;
  char path[kPathMax] = {0};
  uint32_t pages = 0;   // n viradas (1..kMaxPages)
  uint32_t offset = 0;  // deslocamento de abertura (padrão 0: início do livro)
  int16_t x = 0, y = 0;  // tap: coordenadas de tela (0..239, 0..319)
  uint32_t bytes = 0;    // put: tamanho do arquivo (1..kPutMax)
  char md5[33] = {0};    // put: MD5 em hexadecimal minúsculo (32 dígitos)
  FontMem fontMem = FontMem::Flash;  // fonte
  bool fastGlyphs = true;            // glifos rapido|lgfx
  BmOp bmOp = BmOp::List;            // bm
  uint32_t index = 0;                // bm go/del: número na lista (1..)
  LibOp libOp = LibOp::List;         // lib
  LibSortKey libSort = LibSortKey::Title;
  bool setClock = false;             // hora <epoch>: acerta o relógio (false: só mostra)
  uint32_t epoch = 0;                // segundos desde 1970 (UTC)
  static constexpr uint32_t kPutMax = 16u * 1024u * 1024u;
  static constexpr uint32_t kScreenW = 240, kScreenH = 320;  // limites do tap (retrato)
};

// Sintaxe:
//   help | heap | irq | sleep | shot | ldr
//   bench  <caminho> <n> [deslocamento]   abre o livro e vira n páginas para a frente
//   benchb <caminho> <n> [deslocamento]   idem e depois n para trás
//   tap <x> <y>                           toque injetado (0 <= x < 240, 0 <= y < 320)
//   put <caminho> <bytes> <md5>           grava um arquivo no cartão (o binário vem depois, em blocos)
//   fonte <flash|ram>                     memória da fonte de leitura (A/B da bancada)
//   glifos <rapido|lgfx>                  desenho dos glifos da página (A/B da bancada; não é gravado)
//   bm add | bm list | bm go <n> | bm del <n>   marcadores do livro aberto (n = número da lista, 1..)
//   lib sort <recent|title|author> | lib list    ordem da biblioteca / itens da pasta atual, na ordem
//   hora [<epoch>]                        mostra / acerta o relógio do sistema (UTC; some no próximo boot)
//   fim                                   vai à última página do livro aberto (depois, "tap" para avançar)
// O caminho pode ter espaços (os números são lidos do fim da linha) ou vir entre aspas.
// false em erro de sintaxe (kind = Unknown para comando desconhecido). Linha vazia -> true, kind None.
bool parseCommand(const char* line, Command& out);

}  // namespace cyd::diag
