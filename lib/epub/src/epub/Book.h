#pragma once
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "epub/ChapterConverter.h"
#include "inflate/Inflater.h"
#include "store/FileSystem.h"
#include "xml/Tokenizer.h"
#include "zip/Zip.h"

// EPUB: indexação (container.xml -> OPF -> spine/capa/sumário) e conversão de capítulo para arquivo de fluxo.
// ADR-0006. Tudo com memória fixa: Workspace (~9 KB, alocar UMA vez, no heap — não cabe na pilha do laço) +
// janela de 4 × 8 KB do inflate. Nenhuma função aloca heap nem é recursiva.
//
// Fluxo de uso (integração):
//   indexBook(epub, idxOut, ws, win, info)          // 1ª abertura: grava book.idx (ex.: /.cyd/books/<id>/book.idx)
//   BookIndex bi; bi.open(idx, info);               // aberturas seguintes: lê o índice (sem tocar no ZIP)
//   bi.spineItem(i, item); convertChapter(epub, item, flowOut, ws, win)   // capítulo sem .flw
//   bi.forEachToc(...)                              // sumário (tocCount == 0 -> listar o spine, RF-17)
//   extractCover(epub, info, ws, win, sink)         // bytes da capa (JPEG/PNG) para a miniatura
namespace cyd::epub {
constexpr size_t kMaxTitle = 256;  // bytes UTF-8 com o NUL; truncado numa fronteira de code point
constexpr size_t kMaxAuthor = 128;
constexpr size_t kMaxLanguage = 16;
constexpr size_t kMaxTocTitle = 96;
constexpr uint16_t kMaxSpine = 1024;  // itens além disso: ignorados (kWarnSpineTruncated)
constexpr uint16_t kMaxToc = 2048;

enum class Problem : uint8_t {
  None,
  NotZip,       // não é ZIP / truncado / diretório central corrompido
  Encrypted,    // criptografia ZIP (PKWARE) nas entradas essenciais
  Drm,          // META-INF/encryption.xml cifrando conteúdo (RF-20) -> "Livro protegido por DRM"
  NoContainer,  // sem META-INF/container.xml ou sem rootfile legível
  NoPackage,    // OPF ausente/ilegível
  NoSpine,      // OPF sem <spine>, spine vazio ou nenhum item resolvido
  Io,           // erro de leitura do livro ou de escrita do índice
};
enum IndexWarning : uint16_t {
  kWarnSpineDropped = 1u << 0,    // itemref sem item no manifest, ou href inválido/fora da raiz: removido
  kWarnSpineMissing = 1u << 1,    // item do spine sem entrada no ZIP: mantido, marcado ausente
  kWarnSpineTruncated = 1u << 2,  // mais de kMaxSpine itens
  kWarnTocUnavailable = 1u << 3,  // nav/NCX ausente, quebrado ou sem entradas válidas: tocCount = 0
  kWarnTocTruncated = 1u << 4,
};
struct IndexResult {
  Status status;  // Ok ou o motivo (Corrupt/Unsupported/IoError/NotFound)
  Problem problem;
  uint16_t warnings;
};

enum class TocSource : uint8_t { None, Nav, Ncx };
enum class CoverType : uint8_t { None, Jpeg, Png, Other };

struct BookInfo {
  char title[kMaxTitle];        // "" se o OPF não tiver dc:title (RF-19: usar o nome do arquivo)
  char author[kMaxAuthor];      // primeiro dc:creator
  char language[kMaxLanguage];  // primeiro dc:language (hyphen::patternsForLanguage)
  uint16_t spineCount;
  uint16_t tocCount;
  TocSource tocSource;
  CoverType coverType;
  zip::Entry cover;             // válido se coverType != None
  uint32_t totalUncompressed;   // soma dos tamanhos descomprimidos do spine (percentual do livro, RF-18)
};

struct SpineItem {
  zip::Entry entry;
  uint32_t hrefHash;  // FNV-1a do caminho no ZIP (para casar com o sumário)
  bool present;       // false: o arquivo não existe no ZIP (convertChapter -> NotFound)
};

struct TocEntry {
  uint16_t spineIndex;
  uint8_t level;      // 0 = topo
  uint32_t fragment;  // anchorHash do #fragmento do href; 0 = sem fragmento (início do capítulo)
  char title[kMaxTocTitle];
};

// Estado de indexação (só durante indexBook).
struct IndexScratch {
  uint32_t spine[kMaxSpine];          // hash do idref, depois do caminho
  uint8_t found[kMaxSpine / 8];       // bit: entrada achada no ZIP
  char opfPath[kMaxPath];
  char navPath[kMaxPath];
  char ncxPath[kMaxPath];
  char coverPath[kMaxPath];
  char dirPath[kMaxPath];  // diretório base dos hrefs (OPF, depois nav/NCX)
  char tocHref[kMaxPath];  // href da entrada de sumário em análise
};

// Âncoras procuradas na conversão de um capítulo: os fragmentos do sumário que apontam para ele (BookCache
// preenche want/n antes de converter; o conversor devolve off[i] = deslocamento no fluxo ou kNoAnchor).
constexpr uint16_t kMaxAnchors = 256;
struct AnchorScratch {
  uint32_t want[kMaxAnchors];
  uint32_t off[kMaxAnchors];
  uint16_t n = 0;
};

// Ilustrações do capítulo em conversão (issue #45; só durante buildChapter com ilustrações).
constexpr uint16_t kMaxImages = 64;  // por capítulo; as demais ficam no texto "[imagem: alt]"
struct ImageScratch {
  ImageRef refs[kMaxImages];
  zip::Entry entry[kMaxImages];
  uint16_t w[kMaxImages], h[kMaxImages], ms[kMaxImages];
  uint8_t fmt[kMaxImages];  // ImageFormat (BookCache.h)
  uint8_t found[kMaxImages / 8];
  char dir[kMaxPath];   // diretório do capítulo no ZIP (base dos src)
  char path[kMaxPath];  // rascunho do resolveHref
};

struct Workspace {
  inflate::Inflater inflater;
  zip::Archive zip;
  xml::Tokenizer xml;
  ChapterConverter converter;
  // Indexar e converter com ilustrações nunca acontecem juntos. Não divide memória com o conversor (union com
  // objeto polimórfico = risco por ~1 KB). O inicializador de `index` é o que permite o zip::Entry na union.
  union {
    IndexScratch index{};
    ImageScratch images;
  };
  AnchorScratch anchors;
};

// Indexa o livro e grava o índice em idxOut (aberto para escrita na posição 0; o chamador usa troca segura).
// Ok mesmo com degradações (warnings). Falha -> problem diz a mensagem (Drm ou genérica).
IndexResult indexBook(store::File& epub, store::File& idxOut, Workspace& ws, const inflate::Window& win,
                      BookInfo& info);

// Leitor do índice (book.idx). Formato em Book.cpp; mudança de formato -> Corrupt -> reindexar.
class BookIndex {
 public:
  Status open(store::File& idx, BookInfo& info);  // Corrupt se magic/versão/tamanho não conferirem
  Status spineItem(uint16_t i, SpineItem& out);    // NotFound se i >= spineCount
  Status forEachToc(bool (*visit)(const TocEntry&, void*), void* ctx);

 private:
  store::File* f_ = nullptr;
  uint16_t spineCount_ = 0, tocCount_ = 0;
};

enum class ChapterIssue : uint8_t { None, Missing, UnsupportedMethod, Encrypted, TooLarge, Corrupt, Io };
struct ChapterResult {
  Status status;       // Ok = fluxo gravado (talvez parcial: ver flags); senão nada utilizável foi gravado
  ChapterIssue issue;
  uint16_t flags;      // ChapterFlag (também no cabeçalho do fluxo)
  uint32_t flowBytes;  // tamanho do arquivo de fluxo
};
// Converte um capítulo. flowOut: aberto para escrita na posição 0 (o chamador grava em .tmp e renomeia).
// images: anota as ilustrações em ws.images.refs (src relativo a ws.images.dir); imageCount() no conversor.
ChapterResult convertChapter(store::File& epub, const SpineItem& item, store::File& flowOut, Workspace& ws,
                             const inflate::Window& win, const zip::Limits& lim = zip::Limits(),
                             bool images = false);

// Entrega os bytes da imagem de capa ao sink (decodificar JPEG/PNG é do chamador). NotFound sem capa;
// Corrupt/Unsupported/IoError conforme o zip. Limite: 2 MB.
Status extractCover(store::File& epub, const BookInfo& info, Workspace& ws, const inflate::Window& win,
                    inflate::Sink& out);
}  // namespace cyd::epub
