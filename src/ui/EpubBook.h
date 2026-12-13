// Livro EPUB aberto na leitura (fase 2c, issue #12; ADR-0006, arquitetura §5.2 e §11).
//
// - Índice (book.idx) e fluxos por capítulo (flow/<kFlowVersion>/chNNNN.flw) no cache do livro, sempre via
//   .tmp (epub::BookCache). 1ª abertura: indexa e converte o capítulo com progresso na tela.
// - Capítulo corrente: epub::EpubFlow sobre o .flw, com janela de 8 KB no heap (alocada ao abrir o livro).
// - Memória (medir com "heap"): Workspace (~12 KB) e a tarefa (pilha de 8 KB) alocados UMA vez, no boot
//   (reserveEarly), FORA do maior bloco livre, e nunca liberados — o maior bloco fica inteiro para o TLS (F3); janela do inflate (4 × 8 KB, blocos separados) alocada só durante uma conversão; tamanhos do
//   spine ((n + 1) × 4 B). A 2ª faixa de vídeo não é liberada: com ~194 KB livres e maior bloco de ~110 KB na
//   leitura, os 4 blocos de 8 KB cabem (ADR-0006 §6 previa liberar se não coubesse).
// - Capítulo seguinte (e o anterior) preparados ANTES da hora por uma tarefa FreeRTOS no núcleo 0 (o laço do
//   Arduino roda no 1): a virada entre capítulos só abre o .flw pronto. A tarefa cede a CPU a cada ~20 ms (cão
//   de guarda do IDLE0) e é cancelada (o HookedFile faz a leitura falhar) antes de qualquer conversão em
//   primeiro plano e ao fechar o livro — nada dela sobrevive a close() (cartão desmontado, sono, OTA).
#pragma once
#include <stdint.h>

#include <memory>
#include <optional>

#include "core/Status.h"
#include "epub/Book.h"
#include "epub/BookCache.h"
#include "epub/EpubFlow.h"
#include "store/BookId.h"
#include "store/FileSystem.h"

namespace cyd::hal {
class SdFileSystem;
}

namespace cyd::ui {

// Progresso de uma operação longa em primeiro plano: label pt-BR, pct 0..100 ou < 0 (indeterminado).
using ProgressFn = void (*)(void* ctx, const char* label, int pct);

class EpubBook {
 public:
  static constexpr size_t kFlowWindow = 8192;  // janela do EpubFlow (heap, enquanto o livro está aberto)
  static constexpr size_t kPathMax = 160;

  explicit EpubBook(hal::SdFileSystem& sd) : sd_(sd) {}
  ~EpubBook() { close(); }

  // Boot (antes de qualquer alocação passageira): aloca o Workspace e cria a tarefa de preparação segurando o
  // maior bloco livre, para as estruturas permanentes irem para blocos menores. Idempotente.
  static void reserveEarly();

  // Abre o livro: lê o índice ou indexa (com progresso) e, se acabou de indexar, gera a miniatura da capa.
  // Erro: Status + mensagem pt-BR (DRM, EPUB inválido, cartão, memória).
  Status open(const char* path, store::BookId id, ProgressFn fn, void* ctx, const char** errMsg);
  void close();  // cancela a tarefa (espera ela parar), fecha o capítulo e libera a memória do livro
  bool isOpen() const { return open_; }
  bool indexedNow() const { return indexedNow_; }
  uint32_t indexUs() const { return indexUs_; }
  const epub::BookInfo& info() const { return info_; }
  uint16_t chapterCount() const { return info_.spineCount; }
  uint16_t chapter() const { return cur_; }

  // Garante o fluxo do capítulo i sem mexer no corrente: pronto no cache, ou espera a tarefa (se ela está nele),
  // ou converte aqui (cancelando a tarefa), com progresso. Ok; NotFound/Unsupported/Corrupt = indisponível
  // (issue diz o motivo: ausente, grande demais...); IoError. convUs = tempo de conversão (0 se já pronto).
  Status prepare(uint16_t i, epub::ChapterIssue& issue, ProgressFn fn, void* ctx, uint32_t* convUs = nullptr);
  // Troca o capítulo corrente pelo i (preparado). Falha (IoError/Corrupt): nenhum capítulo fica aberto.
  Status switchTo(uint16_t i);
  bool hasChapter() const { return flow_.has_value(); }
  void closeChapter() {  // antes de reconverter o capítulo aberto (o .flw é trocado no cartão)
    flow_.reset();
    file_.reset();
  }
  // O capítulo corrente só tem imagem (ex.: a página da capa; kFlagImageOnly).
  bool chapterImageOnly() const;
  bool hasCoverImage();  // cover.jpg no cache (capa JPEG baseline, gerada com a miniatura)
  store::BookId id() const { return id_; }
  // Sumário: deslocamento da âncora (fragmento 0 = início; NotFound = âncora inexistente no capítulo) e a entrada
  // corrente no ponto (ch, pos) — a última cuja âncora é <= o ponto (-1: antes da 1ª).
  Status anchorOffset(uint16_t ch, uint32_t fragment, uint32_t& off);
  int32_t locateToc(uint16_t ch, uint32_t pos);
  // Título da entrada idx do sumário (lido do book.idx). false se não houver.
  bool tocTitle(int32_t idx, char* out, size_t cap);
  flow::FlowSource& flow() { return *flow_; }
  bool chapterEmpty() const { return !flow_ || flow_->empty(); }

  // Percentual do livro (0..1000) no deslocamento pos do capítulo corrente: tamanhos descomprimidos do spine
  // (RF-18) — capítulos anteriores + a fração do corrente.
  uint16_t permille(flow::Offset pos) const;

  // Preparação antes da hora (chamar com a interface ociosa): agenda na tarefa o capítulo seguinte e depois o
  // anterior, uma vez por capítulo corrente. Não bloqueia.
  void prefetchTick();
  // Cancela a preparação em segundo plano (libera os 32 KB dela, que o PNG precisa); prefetchTick agenda de novo.
  void pausePrefetch();
  bool workerBusy() const;

  // Sumário (RF-17): entradas do NCX/nav; com tocCount == 0 o chamador lista o spine.
  Status forEachToc(bool (*visit)(const epub::TocEntry&, void*), void* ctx);

  // Ilustrações no texto (issue #45; leitura.ilustracoes): ligadas, preparar um capítulo também extrai as
  // imagens dele (cache de 1.0.0 sem chNNNN.img é reconvertido uma vez; o fluxo é o mesmo).
  void setIllustrations(bool on) { images_ = on; }
  bool illustrations() const { return images_; }
  // Tabela de ilustrações do capítulo corrente (até cap). NotFound sem chNNNN.img.
  Status chapterImages(epub::ChapterImage* out, uint16_t cap, uint16_t& n);

 private:
  void stopWorker(bool cancel);

  hal::SdFileSystem& sd_;
  bool open_ = false;
  bool indexedNow_ = false;
  uint32_t indexUs_ = 0;
  store::BookId id_ = 0;
  char path_[kPathMax] = {0};
  epub::BookInfo info_{};
  uint32_t* cum_ = nullptr;  // cum_[i] = bytes descomprimidos dos capítulos < i; cum_[n] = total
  uint8_t* win_ = nullptr;   // janela do EpubFlow
  std::unique_ptr<store::File> file_;
  std::optional<epub::EpubFlow> flow_;
  uint16_t cur_ = 0;
  bool nextQueued_ = false, prevQueued_ = false;
  bool images_ = true;
};

}  // namespace cyd::ui
