#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "epub/FlowFormat.h"
#include "inflate/Inflater.h"
#include "store/FileSystem.h"
#include "xml/Tokenizer.h"

// XhtmlToFlow (ADR-0006 §4): recebe o XHTML bruto de um capítulo em pedaços (é um inflate::Sink, encaixa direto
// na saída do zip::extract) e grava o arquivo de fluxo (formato em FlowFormat.h). Sem heap; ~1 KB de estado.
//
// Mapeamento (RF-14): p/div/section/... -> Paragraph; h1-h6; blockquote -> Quote (blocos dentro herdam);
// li -> ListItem com "– " ou "N. "; br -> continuação; hr -> Rule "* * *"; img/svg -> Image "[imagem: alt]";
// b/strong (e font-weight bold/600+ no style) -> negrito; i/em/cite/dfn/var (e font-style italic/oblique) ->
// itálico; tr -> um bloco por linha, td/th separados por espaço; head/script/style/template/svg/math -> descartados;
// tag desconhecida -> só o texto. <p> é fechado implicitamente por outro bloco (HTML). Pilha de elementos limitada a
// kMaxDepth: o excesso é achatado (kFlagDepthClipped). Codificação: UTF-8; ISO-8859-1/latin1/windows-1252
// declarados no <?xml?> são convertidos (tabela CP1252); UTF-8 inválido -> U+FFFD.
namespace cyd::epub {
constexpr uint8_t kMaxDepth = 48;
constexpr size_t kMaxPath = 256;  // caminho dentro do ZIP (zip::kMaxName)

// Caminhos dentro do ZIP (Book.cpp). resolveHref: href relativo a baseDir ("" ou terminado em '/') -> caminho
// normalizado; false para esquema (http:, data:), fuga da raiz, vazio, longo demais ou nome inseguro.
bool resolveHref(const char* baseDir, const char* href, char out[kMaxPath]);
void dirOf(const char* path, char out[kMaxPath]);  // "OEBPS/c.xhtml" -> "OEBPS/"
uint32_t pathHash(const char* s, size_t n);         // FNV-1a do caminho (SpineItem::hrefHash, ImageRef::key)

// Ilustração encontrada na conversão (issue #45): um <img> com src resolvível, na ordem do fluxo.
struct ImageRef {
  uint32_t start;   // 1º caractere do bloco de imagem ("[imagem")
  uint32_t capEnd;  // fim da <figcaption> logo depois da imagem (sem texto entre as duas): marcador do bloco
                    // seguinte (ou fim do fluxo); 0 = sem legenda própria (vale o alt)
  uint32_t key;     // pathHash do src resolvido relativo ao capítulo
};

class ChapterConverter : public inflate::Sink, private xml::Handler {
 public:
  // Começa um fluxo novo em `out` (arquivo aberto para escrita, posição 0). Grava o cabeçalho provisório
  // (bodySize = 0). false = erro de escrita.
  bool begin(store::File& out, xml::Tokenizer& xml, uint32_t sourceCrc);
  // XHTML bruto, em pedaços de qualquer tamanho. false = erro de escrita (pare de alimentar).
  bool write(const uint8_t* data, size_t n) override;
  // Fecha o último bloco, grava o buffer e o cabeçalho final (seek(0)). extraFlags entram no cabeçalho
  // (ex.: kFlagCrcMismatch vindo do zip). Ok / IoError.
  Status finish(uint16_t extraFlags);
  uint16_t flags() const { return flags_; }
  uint32_t bodySize() const { return body_; }
  // Âncoras procuradas (fragmentos do sumário; Workspace::anchors): off[i] recebe o deslocamento do 1º caractere
  // visível depois do elemento com id (ou <a name>) cujo anchorHash == want[i], ou kNoAnchor. Se esse caractere
  // abre um título que vem logo depois de um título curto (o número: <h5>XX</h5><h4 id=..>Nome</h4>), vale o
  // início do número: o salto pelo sumário mostra número e título no alto da página. Antes de begin().
  void setAnchors(const uint32_t* want, uint32_t* off, uint16_t n) {
    want_ = want;
    anchorOff_ = off;
    anchorN_ = off ? n : 0;
  }
  // Ilustrações: até cap ImageRef em out; src resolvido relativo a baseDir usando path (kMaxPath bytes) como
  // rascunho. out = nullptr desliga. Antes de begin(); imageCount() depois de finish().
  void setImages(ImageRef* out, uint16_t cap, const char* baseDir, char* path) {
    imgs_ = out;
    imgCap_ = out ? cap : 0;
    imgDir_ = baseDir;
    imgPath_ = path;
  }
  uint16_t imageCount() const { return imgN_; }

 private:
  struct Frame {
    uint8_t tag;    // código do elemento (Tag em .cpp)
    uint8_t style;  // estilo que o elemento acrescenta
    uint16_t count; // contador do <ol>
  };
  // xml::Handler
  void startElement(const char* name, const xml::Attr* attrs, size_t count) override;
  void endElement(const char* name) override;
  void text(const char* data, size_t len) override;

  void feedXml(const uint8_t* d, size_t n);
  void sniff(const uint8_t* d, size_t n);
  void flushCarry();
  void codepoint(char32_t cp);
  void breakBlock();
  void openBlock(bool continuation);
  void placeholder(BlockType t, const char* text, size_t len);
  void putByte(uint8_t b);
  void putBytes(const uint8_t* b, size_t n);
  void putCp(char32_t cp);
  bool flushOut();
  void recache();
  void push(uint8_t tag, uint8_t style);
  void popTo(int idx);
  void noteAnchors(const char* name, const xml::Attr* attrs, size_t count);
  void resolveAnchors(uint32_t at);
  void noteImage(const xml::Attr* src, uint32_t start);

  ImageRef* imgs_ = nullptr;
  const char* imgDir_ = nullptr;
  char* imgPath_ = nullptr;
  uint16_t imgCap_ = 0, imgN_ = 0;
  uint32_t imgText_ = 0;  // textChars_ quando a última ImageRef foi anotada
  bool imgOpen_ = false;  // a última ImageRef ainda pode receber a <figcaption> seguinte
  uint8_t capDepth_ = 0;  // 1 + índice na pilha da <figcaption> que vira legenda; 0 = nenhuma

  const uint32_t* want_ = nullptr;
  uint32_t* anchorOff_ = nullptr;
  uint16_t anchorN_ = 0;
  uint16_t anchorsPending_ = 0;
  uint32_t headStart_ = 0;    // 1º caractere do último título aberto
  uint16_t headLen_ = 0;      // bytes de texto desse título
  uint32_t textChars_ = 0;    // caracteres de texto (fora "[imagem]", "* * *" e marcadores de lista)
  bool prevHeading_ = false;  // o último bloco lógico aberto é um título
  bool blockCont_ = false;    // o bloco aberto é continuação
  bool sawImage_ = false;
  store::File* out_ = nullptr;
  xml::Tokenizer* xml_ = nullptr;
  uint32_t body_ = 0;
  uint32_t sourceCrc_ = 0;
  uint16_t flags_ = 0;
  uint16_t blockBytes_ = 0;   // bytes de texto desde o último 0x1E
  uint16_t overflow_ = 0;     // elementos além de kMaxDepth
  uint16_t outLen_ = 0;
  uint8_t depth_ = 0;
  uint8_t skip_ = 0;          // quantos elementos "descartar conteúdo" abertos
  uint8_t carryLen_ = 0;
  uint8_t sniffLen_ = 0;
  uint8_t emittedStyle_ = 0;  // estilo em vigor no arquivo
  uint8_t styleCache_ = 0;    // estilo da pilha (recalculado em push/pop, não por caractere)
  uint8_t spaceStyle_ = 0;    // estilo do espaço pendente
  uint8_t pre_ = 0;           // <pre> abertos: '\n' vira continuação
  BlockType typeCache_ = BlockType::Paragraph;
  BlockType blockType_ = BlockType::Paragraph;
  bool ioError_ = false;
  bool decided_ = false;      // codificação decidida
  bool latin1_ = false;
  bool blockOpen_ = false;    // há um bloco aberto com texto
  bool pendingSpace_ = false;
  bool pendingBreak_ = false; // <br>: a próxima letra abre uma continuação
  bool resume_ = false;       // texto retomado depois de imagem: continuação
  bool listPrefix_ = false;   // o próximo bloco é o primeiro de um <li>
  uint16_t listNumber_ = 0;   // 0 = <ul>
  Frame stack_[kMaxDepth];
  uint8_t carry_[4];
  uint8_t sniff_[128];
  uint8_t outBuf_[512];
};
}  // namespace cyd::epub
