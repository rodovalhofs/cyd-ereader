#include "reader/ReaderSession.h"

namespace cyd::reader {
uint8_t footerPercent(uint16_t permille, bool atEnd) {
  if (atEnd) return 100;
  const uint16_t pct = permille / 10;  // para baixo: 99,5% não vira 100% antes da última página
  return pct > 99 ? 99 : static_cast<uint8_t>(pct);
}

Status ReaderSession::show(flow::Offset start, bool firstOfBlock, flow::Offset stopAt) {
  layout::Page& scratch = pages_[cur_ ^ 1];
  const Status st = layout::pageFrom(flow_, font_, params_, hyph_, start, firstOfBlock, stopAt, scratch);
  if (st == Status::Ok) cur_ ^= 1;
  return st;
}

Status ReaderSession::openAt(flow::Offset pos) {
  open_ = false;
  backDone_ = false;
  history_.clear();
  redo_.clear();
  if (flow_.size() == 0) return Status::Empty;
  if (pos > flow_.size()) pos = flow_.size();
  flow::Offset ls = 0;
  Status st = layout::lineStartContaining(flow_, font_, params_, hyph_, pos, ls);
  if (st == Status::End) return Status::Empty;  // só há o que não vira linha
  if (st != Status::Ok) return st;
  bool fob = false;
  st = layout::startsBlock(flow_, ls, fob);
  if (st != Status::Ok) return st;
  st = show(ls, fob, layout::kNoStop);
  if (st == Status::End) return Status::Empty;
  if (st != Status::Ok) return st;
  open_ = true;
  return Status::Ok;
}

Status ReaderSession::openAtEnd() {
  open_ = false;
  backDone_ = false;
  history_.clear();
  redo_.clear();
  if (flow_.size() == 0) return Status::Empty;
  layout::Page& scratch = pages_[cur_ ^ 1];
  const Status st = layout::pageBackward(flow_, font_, params_, hyph_, flow_.size(), scratch);
  if (st == Status::End) return Status::Empty;
  if (st != Status::Ok) return st;
  cur_ ^= 1;
  open_ = true;
  return Status::Ok;
}

Status ReaderSession::next() {
  if (!open_) return Status::Empty;
  const layout::Page& cur = page();
  if (cur.atEnd) return Status::End;
  const flow::Offset oldStart = cur.start;
  const bool fob = cur.lines[cur.count - 1].lastOfBlock;
  // Depois de voltar, repete exatamente a página de onde se voltou; senão, página cheia para a frente.
  const flow::Offset stop = redo_.size() ? redo_.top() : layout::kNoStop;
  const Status st = show(cur.end, fob, stop);
  if (st != Status::Ok) return st;  // End: só se o fim foi detectado errado; a página não muda
  redo_.pop();
  history_.push(oldStart);
  return Status::Ok;
}

Status ReaderSession::prev() {
  if (!open_) return Status::Empty;
  const layout::Page& cur = page();
  if (cur.atStart) return Status::End;
  const flow::Offset curStart = cur.start;
  const flow::Offset curEnd = cur.end;
  Status st;
  if (history_.size()) {
    // A página anterior exibida (ou calculada por extendBack) foi exatamente [h, curStart): refaz a janela.
    const flow::Offset h = history_.top();
    bool fob = false;
    st = layout::startsBlock(flow_, h, fob);
    if (st == Status::Ok) st = show(h, fob, curStart);
    if (st == Status::Ok) history_.pop();
  } else {
    layout::Page& scratch = pages_[cur_ ^ 1];
    st = layout::pageBackward(flow_, font_, params_, hyph_, curStart, scratch);
    if (st == Status::Ok) cur_ ^= 1;
  }
  if (st != Status::Ok) return st;
  redo_.push(curEnd);
  return Status::Ok;
}

Status ReaderSession::extendBack() {
  if (!open_) return Status::Empty;
  if (backDone_ || history_.full()) return Status::End;
  const layout::Page& cur = page();
  if (history_.size() == 0 && cur.atStart) {
    backDone_ = true;
    return Status::End;
  }
  const flow::Offset oldest = history_.size() ? history_.bottom() : cur.start;
  // O rascunho (a outra Page) está livre entre viradas; a página na tela não é tocada.
  layout::Page& scratch = pages_[cur_ ^ 1];
  const Status st = layout::pageBackward(flow_, font_, params_, hyph_, oldest, scratch);
  if (st == Status::End) {
    backDone_ = true;
    return st;
  }
  if (st != Status::Ok) return st;
  history_.pushBottom(scratch.start);
  if (scratch.atStart) backDone_ = true;
  return Status::Ok;
}

uint16_t ReaderSession::permille() const {
  if (!open_) return 0;
  const layout::Page& pg = page();
  if (pg.atStart) return 0;
  if (pg.atEnd) return 1000;
  const uint32_t size = flow_.size();
  if (size == 0) return 0;
  const uint64_t v = static_cast<uint64_t>(pg.start) * 1000u / size;
  return v > 999 ? 999 : static_cast<uint16_t>(v);  // 1000 só na última página
}

}  // namespace cyd::reader
