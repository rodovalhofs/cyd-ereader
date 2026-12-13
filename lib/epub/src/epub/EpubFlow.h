#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "epub/FlowFormat.h"
#include "flow/FlowSource.h"
#include "store/FileSystem.h"

// EpubFlow : flow::FlowSource sobre o arquivo de fluxo de UM capítulo (chNNNN.flw, formato em FlowFormat.h) —
// ADR-0005 §1 e ADR-0006 §4. Sem heap: a janela de leitura é do chamador.
//
// Deslocamento (flow::Offset) = posição do byte no ARQUIVO (cabeçalho incluso); o corpo começa em
// kFlowHeaderSize. Itens:
//   - Char: code point com o tipo do bloco, a continuação e o estilo em vigor (0x1F);
//   - BlockEnd: no marcador 0x1E que encerra um bloco com texto (offset = o marcador) e no fim do corpo;
//   - End.
// Início de bloco (blockStartAtOrBefore) = deslocamento do 1º CARACTERE do bloco (depois de "0x1E K" e de um
// eventual "0x1F S"), e não o do marcador: assim seek(início de bloco) lê o bloco sem BlockEnd e seek(marcador)
// repete o BlockEnd do bloco anterior — o mesmo contrato do TxtFlow (o terminador pertence ao bloco anterior).
// Antes do 1º caractere do corpo, blockStartAtOrBefore devolve 0 (seek(0) vai ao início do corpo).
// Todo 0x1E é início de bloco, inclusive o de continuação: o formato garante <= kMaxBlockBytes entre dois 0x1E,
// então a volta ao início do bloco lê no máximo ~4,4 KB.
//
// Desempenho (meta da virada, issue #12): o layout faz um seek por linha. O seek reaproveita o estado
// conhecido mais próximo antes do alvo (a posição atual ou o último seek) e só decodifica para a frente; sem
// estado aproveitável, volta ao 0x1E anterior (<= 4,4 KB) e decodifica até o alvo. A janela desliza
// reaproveitando a sobreposição (memmove) e mantém metade dela para trás da posição de leitura, para que a
// volta ao início da linha ou da página (buildPageText) não releia o cartão. Janela recomendada: 8 KB.
namespace cyd::epub {

class EpubFlow : public flow::FlowSource {
 public:
  static constexpr size_t kMinWindow = 64;

  // O arquivo e o buffer precisam sobreviver ao EpubFlow.
  EpubFlow(store::File& file, uint8_t* buf, size_t bufLen) : file_(file), buf_(buf), bufLen_(bufLen) {}

  // Lê e confere o cabeçalho. Corrupt: magic/versão/headerSize errados ou arquivo incompleto (tamanho !=
  // kFlowHeaderSize + bodySize, inclusive bodySize = 0 de uma conversão interrompida com arquivo maior);
  // IoError; NoMemory (janela pequena demais). Antes de open() Ok, tudo devolve End.
  Status open();
  const FlowHeader& header() const { return hdr_; }
  bool empty() const { return size_ <= kFlowHeaderSize; }  // capítulo sem texto (ex.: XHTML vazio)

  flow::Offset size() const override { return size_; }
  // pos > size() -> End (leitura no fim); pos < kFlowHeaderSize -> início do corpo.
  Status seek(flow::Offset pos) override;
  flow::Item next() override;
  Status lastError() const override { return err_; }
  flow::Offset blockStartAtOrBefore(flow::Offset pos) override;

  // Contadores para os testes de desempenho (bytes lidos do arquivo, recargas da janela).
  uint32_t bytesRead() const { return bytesRead_; }
  uint32_t loads() const { return loads_; }

 private:
  struct State {
    flow::Offset pos = kFlowHeaderSize;
    BlockType block = BlockType::Paragraph;
    uint8_t style = 0;
    bool continuation = false;
    bool hasContent = false;   // o bloco corrente já tem caractere antes de pos
    bool endEmitted = false;   // o BlockEnd do bloco já saiu (pos está no marcador seguinte ou no fim)
  };

  int byteAt(flow::Offset off);     // -1 fora do corpo ou erro (erro grava err_)
  bool loadFor(flow::Offset off);   // posiciona a janela para conter off
  bool loadWindow(flow::Offset start);
  bool readInto(uint8_t* dst, flow::Offset from, size_t n);
  bool ensure(flow::Offset p, size_t n);  // [p, p+n) contíguo na janela (até o fim do arquivo)
  flow::Offset findMarkerBack(flow::Offset from, flow::Offset low);  // último 0x1E em [low, from] ou kNone
  flow::Offset firstCharOf(flow::Offset marker);
  void advanceTo(flow::Offset target);  // decodifica sem emitir itens
  void applyMarker(uint8_t mark, uint8_t payload);
  flow::Item make(flow::ItemKind k, char32_t cp, flow::Offset off, flow::Offset next) const;
  void fail(Status st);

  store::File& file_;
  uint8_t* buf_;
  size_t bufLen_;
  FlowHeader hdr_{};
  flow::Offset size_ = 0;
  flow::Offset winStart_ = 0;
  size_t winLen_ = 0;
  State cur_{};
  State mark_{};      // estado no alvo do último seek
  bool markValid_ = false;
  bool curValid_ = false;
  bool opened_ = false;
  Status err_ = Status::Ok;
  uint32_t bytesRead_ = 0, loads_ = 0;
};

// Legenda de uma ilustração (issue #45), UTF-8 sem estilos: o texto da <figcaption> absorvida (os blocos depois
// do bloco da imagem, até capEnd) ou, sem ela (ou vazia), o alt de "[imagem: alt]". Espaços colapsados; corta
// numa fronteira de caractere. Devolve o tamanho (0 = sem legenda).
size_t imageCaption(flow::FlowSource& f, flow::Offset start, flow::Offset capEnd, char* out, size_t cap);

}  // namespace cyd::epub
