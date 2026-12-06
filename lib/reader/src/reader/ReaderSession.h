#pragma once
#include <cstdint>
#include "core/Status.h"
#include "flow/FlowSource.h"
#include "font/FontMetrics.h"
#include "layout/Layout.h"

namespace cyd::reader {
struct Position {
  uint16_t chapter = 0;
  flow::Offset offset = 0;
};

// Percentual inteiro do rodapé (RF-10): 100 só se atEnd; antes, permille/10 limitado a 99.
uint8_t footerPercent(uint16_t permille, bool atEnd);

// Pilha de deslocamentos num anel de tamanho fixo (sem alocação): cheia, descarta o mais antigo. push/pop
// no topo; pushBottom acrescenta embaixo (páginas anteriores calculadas antes da hora) se houver espaço.
template <uint16_t N>
class OffsetRing {
 public:
  void clear() { count_ = 0; }
  uint16_t size() const { return count_; }
  bool full() const { return count_ == N; }
  flow::Offset top() const { return buf_[idx(count_ - 1)]; }
  flow::Offset bottom() const { return buf_[head_]; }
  void push(flow::Offset v) {
    if (count_ == N) {  // descarta o mais antigo
      head_ = static_cast<uint16_t>((head_ + 1) % N);
      --count_;
    }
    buf_[idx(count_)] = v;
    ++count_;
  }
  void pop() {
    if (count_) --count_;
  }
  bool pushBottom(flow::Offset v) {
    if (count_ == N) return false;
    head_ = static_cast<uint16_t>((head_ + N - 1) % N);
    buf_[head_] = v;
    ++count_;
    return true;
  }

 private:
  uint16_t idx(uint16_t i) const { return static_cast<uint16_t>((head_ + i) % N); }
  flow::Offset buf_[N] = {};
  uint16_t head_ = 0;
  uint16_t count_ = 0;
};

class ReaderSession {
 public:
  // Todas as referências precisam sobreviver à sessão.
  ReaderSession(flow::FlowSource& flow, const font::FontMetrics& font, const layout::Params& params,
                const layout::Hyphenator& hyph)
      : flow_(flow), font_(font), params_(params), hyph_(hyph) {}

  // Erros: Empty (arquivo vazio / nada aberto), End (sem página nessa direção), IoError etc. do fluxo.
  // Em qualquer erro de next()/prev() a página atual fica intacta (cálculo numa segunda Page).
  Status openAt(flow::Offset pos);  // ajusta para o início da linha que contém pos; arquivo vazio -> Empty
  // Abre na última página (termina no fim do fluxo) — voltar do capítulo seguinte (EPUB). Sem histórico.
  Status openAtEnd();
  Status next();                    // End na última página (a página atual não muda)
  Status prev();                    // usa o anel de histórico; sem histórico -> pageBackward; End na 1ª página
  // Calcula ANTES da hora a página anterior à mais antiga conhecida (pageBackward) e a guarda no fundo do
  // histórico: voltar depois de abrir o livro (ou de esgotar o histórico) fica tão rápido quanto avançar.
  // Para chamar com a interface ociosa. End: já chegou ao início do livro ou o histórico está cheio.
  Status extendBack();
  uint16_t historySize() const { return history_.size(); }
  const layout::Page& page() const { return pages_[cur_]; }
  Position position() const { return Position{0, page().start}; }  // início da página atual
  uint16_t permille() const;  // 0 na 1ª página, 1000 na última (RF-10)

  // Anel de inícios de página anteriores (4 B cada). 512 cobre uma sessão longa de "voltar" sem recalcular
  // (pageBackward custa até ~200 ms na placa: refaz o parágrafo inteiro desde o início).
  static constexpr uint16_t kHistory = 512;

 private:
  flow::FlowSource& flow_;
  const font::FontMetrics& font_;
  const layout::Params& params_;
  const layout::Hyphenator& hyph_;
  layout::Page pages_[2]{};  // página atual (cur_) + rascunho da próxima virada
  uint8_t cur_ = 0;
  OffsetRing<kHistory> history_;  // inícios das páginas anteriores (topo = a imediatamente anterior)
  // "Refazer": fins das páginas de onde se voltou (topo = a mais recente). Avançar depois de voltar repete
  // exatamente a página que estava na tela, mesmo que a volta tenha sido por pageBackward (ADR-0005 §4).
  OffsetRing<kHistory> redo_;
  bool open_ = false;
  bool backDone_ = false;  // extendBack chegou ao início do livro

  Status show(flow::Offset start, bool firstOfBlock, flow::Offset stopAt);  // monta no rascunho e troca
};
}  // namespace cyd::reader
