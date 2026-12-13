#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "epub/Book.h"
#include "store/BookId.h"
#include "store/FileSystem.h"

// Cache do EPUB no cartão (ADR-0006 §4, ADR-0012, arquitetura §7): índice book.idx e um arquivo de fluxo por
// capítulo em flow/<kFlowVersion>/chNNNN.flw, dentro de /.cyd/books/<BookId>/. Toda escrita vai para "<x>.tmp"
// e só é renomeada para o nome definitivo se a operação terminar Ok — falha (ou corte de energia) nunca deixa
// um arquivo definitivo incompleto; o cabeçalho provisório com bodySize = 0 só existe no .tmp.
// Sem heap; a memória (Workspace + janela) é do chamador.
namespace cyd::epub {

// store::File que repassa tudo a outro e chama um gancho antes de cada read/write: progresso na tela, ceder a
// CPU (tarefa em segundo plano) e cancelar — o gancho devolve false e a operação falha (-1), o que faz a
// conversão parar com IoError.
class HookedFile : public store::File {
 public:
  using Hook = bool (*)(void* ctx, uint32_t pos, bool writing);
  HookedFile(store::File& inner, Hook hook, void* ctx) : in_(inner), hook_(hook), ctx_(ctx) {}
  int32_t read(uint8_t* dst, size_t n) override;
  int32_t write(const uint8_t* src, size_t n) override;
  bool seek(uint32_t pos) override { return in_.seek(pos); }
  uint32_t position() const override { return in_.position(); }
  uint32_t size() const override { return in_.size(); }
  bool flush() override { return in_.flush(); }

 private:
  store::File& in_;
  Hook hook_;
  void* ctx_;
};

// inflate::Sink que grava num store::File (capa extraída).
class FileSink : public inflate::Sink {
 public:
  explicit FileSink(store::File& f) : f_(f) {}
  bool write(const uint8_t* data, size_t n) override {
    if (f_.write(data, n) != static_cast<int32_t>(n)) return false;
    written_ += static_cast<uint32_t>(n);
    return true;
  }
  uint32_t written() const { return written_; }

 private:
  store::File& f_;
  uint32_t written_ = 0;
};

// Lê o índice existente (NotFound se ausente; Corrupt se inválido ou de outra versão).
Status loadIndex(store::FileSystem& fs, store::BookId id, BookInfo& info);
// Índice do livro: lê o existente ou indexa o EPUB (book.idx.tmp -> book.idx). created = indexou agora.
// Falha: problem diz a mensagem (Drm ou genérica); nada definitivo é gravado.
IndexResult ensureIndex(store::FileSystem& fs, store::BookId id, store::File& epub, Workspace& ws,
                        const inflate::Window& win, BookInfo& info, bool& created);
// Item `ch` do spine (abre e fecha o book.idx). NotFound se ch >= spineCount; Corrupt/IoError.
Status spineItemOf(store::FileSystem& fs, store::BookId id, uint16_t ch, SpineItem& out);
// Tamanhos descomprimidos do spine (percentual do livro, RF-18): sizes[i] para i < n (n <= spineCount).
Status spineSizes(store::FileSystem& fs, store::BookId id, uint32_t* sizes, uint16_t n);

// true se chNNNN.flw existe, está completo (tamanho == cabeçalho + bodySize), veio da mesma entrada
// (sourceCrc == CRC declarado no ZIP) e há o chNNNN.anc (âncoras do sumário) válido; com images, também o
// chNNNN.img (o fluxo é o mesmo com e sem ilustrações: reconverter só acrescenta o .img).
bool chapterReady(store::FileSystem& fs, store::BookId id, uint16_t ch, const SpineItem& item, bool images = false);
// Converte o capítulo para chNNNN.flw (via .tmp; renomeia só com Ok). `epub` pode ser um HookedFile. Antes,
// lê do book.idx os fragmentos do sumário que apontam para o capítulo; depois, grava os deslocamentos achados
// em chNNNN.anc ("CYDA", u32 n, n x {u32 anchorHash, u32 deslocamento}; também via .tmp, antes do .flw).
// out.status Ok = fluxo pronto (talvez parcial: flags); senão o capítulo está indisponível (issue diz o motivo)
// ou houve erro de E/S.
// images (issue #45): também grava chNNNN.img (ChapterImage, ver loadImages) e extrai cada ilustração
// desenhável (JPEG baseline / PNG, lados até 4096, até 2 MB) para img/<chave>.bin, uma vez por livro; clockMs
// (opcional) mede a extração. Sem images, um chNNNN.img antigo é apagado. Imagem ruim nunca falha o capítulo.
ChapterResult buildChapter(store::FileSystem& fs, store::BookId id, store::File& epub, uint16_t ch,
                           const SpineItem& item, Workspace& ws, const inflate::Window& win, bool images = false,
                           uint32_t (*clockMs)() = nullptr);

// Ilustrações do capítulo (chNNNN.img: "CYDG", u16 versão, u16 n, n × 20 B), na ordem do fluxo.
enum class ImageFormat : uint8_t { None = 0, Jpeg = 1, Png = 2 };  // None: ausente, quebrada ou não suportada
struct ChapterImage {
  uint32_t start, capEnd, key;  // ImageRef
  uint16_t w, h;                // tamanho natural (0 se None)
  uint16_t extMs;               // extração do ZIP na conversão (0: já estava no cache)
  ImageFormat fmt;
};
// Até cap entradas. NotFound sem o arquivo; Corrupt se inválido.
Status loadImages(store::FileSystem& fs, store::BookId id, uint16_t ch, ChapterImage* out, uint16_t cap, uint16_t& n);

// Âncoras do capítulo (chNNNN.anc). loadAnchors: até cap entradas. anchorOffset: deslocamento do fragmento
// (NotFound se o capítulo não tem essa âncora; fragment 0 -> Ok com 0 = início do capítulo).
struct Anchor {
  uint32_t hash;
  uint32_t offset;
};
Status loadAnchors(store::FileSystem& fs, store::BookId id, uint16_t ch, Anchor* out, uint16_t cap, uint16_t& n);
Status anchorOffset(store::FileSystem& fs, store::BookId id, uint16_t ch, uint32_t fragment, uint32_t& off);
// Entrada do sumário do ponto de leitura (capítulo ch, deslocamento pos): a ÚLTIMA entrada (na ordem do sumário)
// cuja âncora é <= o ponto — capítulo anterior, ou o mesmo capítulo com a âncora (em anchors/n, as do capítulo
// ch; sem fragmento = início do capítulo; fragmento não achado = ignorada) <= pos. -1 se o ponto vem antes da 1ª entrada.
int32_t locateToc(BookIndex& bi, uint16_t ch, uint32_t pos, const Anchor* anchors, uint16_t n);

// Capa JPEG (ADR-0006 §7): só JPEG baseline (o decodificador da LovyanGFX não faz progressivo) e com
// dimensões razoáveis — o caso do corpus d19 declara 65000x65000. Analisa os marcadores em streaming até o
// SOF e repassa os bytes ao `next` (arquivo temporário). Para assim que sabe que não serve.
class JpegProbe : public inflate::Sink {
 public:
  static constexpr uint16_t kMaxSide = 4096;
  explicit JpegProbe(inflate::Sink* next) : next_(next) {}
  bool write(const uint8_t* data, size_t n) override;
  bool done() const { return st_ == St::Done; }
  bool usable() const { return st_ == St::Done && baseline_ && w_ > 0 && h_ > 0 && w_ <= kMaxSide && h_ <= kMaxSide; }
  uint16_t width() const { return w_; }
  uint16_t height() const { return h_; }
  bool baseline() const { return baseline_; }

 private:
  enum class St : uint8_t { Soi0, Soi1, Marker, Code, Len0, Len1, Skip, Sof, Done, Bad };
  inflate::Sink* next_;
  St st_ = St::Soi0;
  uint8_t code_ = 0;
  uint16_t len_ = 0;
  uint32_t skip_ = 0;
  uint8_t sof_[5] = {};
  uint8_t sofN_ = 0;
  uint16_t w_ = 0, h_ = 0;
  bool baseline_ = false;
};

// Cabeçalho de uma ilustração em streaming (issue #45): pelo 1º byte, JPEG (JpegProbe: baseline, lados até
// 4096) ou PNG (assinatura + IHDR, lados até 4096). Repassa os bytes ao `next` e para (false) assim que sabe que
// não serve: GIF, SVG, JPEG progressivo, dimensão absurda, assinatura errada.
class ImageProbe : public inflate::Sink {
 public:
  explicit ImageProbe(inflate::Sink* next) : next_(next), jpeg_(next) {}
  bool write(const uint8_t* data, size_t n) override;
  bool done() const;    // cabeçalho visto (servindo ou não)
  bool usable() const;
  ImageFormat format() const { return usable() ? fmt_ : ImageFormat::None; }
  uint16_t width() const { return fmt_ == ImageFormat::Jpeg ? jpeg_.width() : w_; }
  uint16_t height() const { return fmt_ == ImageFormat::Jpeg ? jpeg_.height() : h_; }

 private:
  inflate::Sink* next_;
  JpegProbe jpeg_;
  ImageFormat fmt_ = ImageFormat::None;
  bool other_ = false, bad_ = false;
  uint8_t png_[24] = {};
  uint8_t pngN_ = 0;
  uint16_t w_ = 0, h_ = 0;
};

}  // namespace cyd::epub
