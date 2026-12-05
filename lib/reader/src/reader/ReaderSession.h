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

class ReaderSession {
 public:
  // Todas as referências precisam sobreviver à sessão.
  ReaderSession(flow::FlowSource& flow, const font::FontMetrics& font, const layout::Params& params,
                const layout::Hyphenator& hyph)
      : flow_(flow), font_(font), params_(params), hyph_(hyph) {}

  // Erros: Empty (arquivo vazio / nada aberto), End (sem página nessa direção), IoError etc. do fluxo.
  // Em qualquer erro de next()/prev() a página atual fica intacta (cálculo numa segunda Page).
  Status openAt(flow::Offset pos);  // ajusta para o início da linha que contém pos; arquivo vazio -> Empty
  Status next();                    // End na última página (a página atual não muda)
  Status prev();                    // usa o anel de histórico; sem histórico -> pageBackward; End na 1ª página
  const layout::Page& page() const { return pages_[cur_]; }
  Position position() const { return Position{0, page().start}; }  // início da página atual
  uint16_t permille() const;  // 0 na 1ª página, 1000 na última (RF-10)

  static constexpr uint8_t kHistory = 16;  // anel de inícios de página anteriores

 private:
  flow::FlowSource& flow_;
  const font::FontMetrics& font_;
  const layout::Params& params_;
  const layout::Hyphenator& hyph_;
  layout::Page pages_[2]{};  // página atual (cur_) + rascunho da próxima virada
  uint8_t cur_ = 0;
  flow::Offset history_[kHistory] = {};  // inícios das páginas anteriores (topo = histCount_-1)
  uint8_t histCount_ = 0;
  // "Refazer": fins das páginas de onde se voltou (topo = redoCount_-1). Avançar depois de voltar repete
  // exatamente a página que estava na tela, mesmo que a volta tenha sido por pageBackward (ADR-0005 §4).
  flow::Offset redo_[kHistory] = {};
  uint8_t redoCount_ = 0;
  bool open_ = false;

  Status show(flow::Offset start, bool firstOfBlock, flow::Offset stopAt);  // monta no rascunho e troca
};
}  // namespace cyd::reader
