#include "reader/ReaderSession.h"

namespace cyd::reader {
namespace {
// Empilha num anel de tamanho fixo; cheio -> descarta o mais antigo (índice 0).
void pushRing(flow::Offset* ring, uint8_t& count, uint8_t cap, flow::Offset v) {
  if (count == cap) {
    for (uint8_t i = 1; i < cap; ++i) ring[i - 1] = ring[i];
    --count;
  }
  ring[count++] = v;
}
}  // namespace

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
  histCount_ = 0;
  redoCount_ = 0;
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

Status ReaderSession::next() {
  if (!open_) return Status::Empty;
  const layout::Page& cur = page();
  if (cur.atEnd) return Status::End;
  const flow::Offset oldStart = cur.start;
  const bool fob = cur.lines[cur.count - 1].lastOfBlock;
  // Depois de voltar, repete exatamente a página de onde se voltou; senão, página cheia para a frente.
  const flow::Offset stop = redoCount_ ? redo_[redoCount_ - 1] : layout::kNoStop;
  const Status st = show(cur.end, fob, stop);
  if (st != Status::Ok) return st;  // End: só se o fim foi detectado errado; a página não muda
  if (redoCount_) --redoCount_;
  pushRing(history_, histCount_, kHistory, oldStart);
  return Status::Ok;
}

Status ReaderSession::prev() {
  if (!open_) return Status::Empty;
  const layout::Page& cur = page();
  if (cur.atStart) return Status::End;
  const flow::Offset curStart = cur.start;
  const flow::Offset curEnd = cur.end;
  Status st;
  if (histCount_) {
    // A página anterior exibida foi exatamente [h, curStart): refaz a mesma janela.
    const flow::Offset h = history_[histCount_ - 1];
    bool fob = false;
    st = layout::startsBlock(flow_, h, fob);
    if (st == Status::Ok) st = show(h, fob, curStart);
    if (st == Status::Ok) --histCount_;
  } else {
    layout::Page& scratch = pages_[cur_ ^ 1];
    st = layout::pageBackward(flow_, font_, params_, hyph_, curStart, scratch);
    if (st == Status::Ok) cur_ ^= 1;
  }
  if (st != Status::Ok) return st;
  pushRing(redo_, redoCount_, kHistory, curEnd);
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
