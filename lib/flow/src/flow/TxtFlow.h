#pragma once
#include <cstddef>
#include <cstdint>
#include "flow/FlowSource.h"
#include "store/FileSystem.h"
#include "text/Encoding.h"

namespace cyd::flow {
enum class ParagraphMode : uint8_t { BlankLineSeparated, LinePerParagraph };
ParagraphMode detectParagraphMode(const uint8_t* sample, size_t len);
constexpr uint32_t kForcedCutStride = 4096;  // ADR-0005 §5

class TxtFlow : public FlowSource {
 public:
  // buf/bufLen = janela de leitura fornecida pelo chamador (sem heap). O arquivo precisa sobreviver ao TxtFlow.
  // \r\n -> \n; BOM pulado; no modo BlankLineSeparated, \n simples vira espaço e espaços repetidos colapsam.
  // preloaded > 0: buf já contém os bytes [0, preloaded) do arquivo (lidos para o BookId/detecção) e
  // vira a 1ª janela sem nova leitura (issue #3). preloaded <= bufLen.
  TxtFlow(store::File& file, text::Encoding enc, ParagraphMode mode, uint8_t* buf, size_t bufLen,
          size_t preloaded = 0);

  Offset size() const override { return size_; }
  // pos < BOM -> início do texto; pos > size() -> End (e a leitura fica no fim). O estado de parágrafo
  // (espaço pendente, corte forçado) é reconstituído olhando para trás (<= 4 KB), então seek(pos) em
  // qualquer início de item produz os mesmos itens que a leitura desde o começo.
  Status seek(Offset pos) override;
  // Char; BlockEnd no fim de parágrafo (Offset = terminador) ou no corte forçado; End no fim.
  // Espaços/tabs/quebras viram no máximo 1 espaço entre palavras; nenhum espaço no início ou fim de bloco;
  // blocos vazios nao geram BlockEnd; controles C0 (exceto TAB, LF, CR) e 0x7F sao descartados.
  Item next() override;
  Status lastError() const override { return err_; }
  // Maior inicio de bloco <= pos: apos LF/CRLF/CR (modo LinePerParagraph), apos linha em branco
  // (BlankLineSeparated) ou apos o primeiro espaco/quebra a partir de cada multiplo de 4.096.
  // Erro de E/S: para na hora, sem varrer o resto; lastError() != Ok e o valor devolvido nao vale.
  Offset blockStartAtOrBefore(Offset pos) override;

 private:
  int byteAt(Offset off);  // -1 em fim de arquivo/erro (erro grava err_); recarrega a janela se preciso
  bool loadWindow(Offset start);
  bool isCut(Offset p);          // p (byte de espaço/quebra) é o 1º espaço >= algum múltiplo de 4.096?
  bool blankLineBefore(Offset unitStart);
  bool isBlockStart(Offset s);
  Item make(ItemKind k, char32_t cp, Offset off, Offset next) const;

  store::File& file_;
  text::Encoding enc_;
  ParagraphMode mode_;
  uint8_t* buf_;
  size_t bufLen_;
  Offset size_ = 0;      // tamanho do arquivo
  Offset bomLen_ = 0;    // 0 ou 3
  Offset winStart_ = 0;  // offset do arquivo em buf_[0]
  size_t winLen_ = 0;    // bytes válidos em buf_
  Offset pos_ = 0;       // offset do próximo byte a decodificar
  Status err_ = Status::Ok;
  bool hasContent_ = false;   // bloco corrente já tem algum Char
  bool lineHasText_ = false;  // linha corrente já tem algo além de espaço/tab
  bool hasPendingSpace_ = false;
  Offset pendingSpaceOff_ = 0;
  Offset prevWs_ = 0;  // offset do último byte de espaço/quebra visto (para o corte forçado)
};
}  // namespace cyd::flow
