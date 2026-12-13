#pragma once
// Uma página de feed OPDS 1.x (Atom) já interpretada (ADR-0009 §7, arquitetura §5.3): só os campos que a
// interface usa, com orçamento fixo. Os textos ficam numa arena da própria página (NUL-terminados, UTF-8
// válido, espaços colapsados); hrefs ficam como vieram no feed (com entidades já decodificadas) e devem ser
// resolvidos com net::resolveLink contra a URL do feed na hora de seguir (http vira https num feed https).
//
// Memória: sizeof(Page) ~ 7,2 KB (arena de 6.144 B + 32 entradas de 32 B). Sem heap.
#include <cstddef>
#include <cstdint>

namespace cyd::opds {

constexpr size_t kMaxEntries = 32;     // o Gutenberg manda 25 por página (fase 1, §5.2)
constexpr size_t kArenaBytes = 6144;   // arquitetura §5.3
constexpr size_t kMaxFeedTitle = 96;   // bytes, com o "…" de truncamento
constexpr size_t kMaxTitle = 160;
constexpr size_t kMaxAuthor = 96;
constexpr size_t kMaxSummary = 480;
constexpr size_t kMaxLanguage = 16;
constexpr size_t kMaxHref = 320;       // href maior que isso é descartado (URIs data: de vários KB)

// Trecho da arena. off = 0 é a string vazia.
struct Text {
  uint16_t off = 0;
  uint16_t len = 0;
  bool empty() const { return len == 0; }
};

enum class Format : uint8_t { None, Txt, Epub };

// Variantes de EPUB do Gutenberg, em ordem de preferência crescente (ADR-0009 §6, P-04):
// qualquer application/epub+zip < .epub3.images (mesmo nível) < .epub.images < .epub.noimages (mantém a capa).
enum class Variant : uint8_t { None, Other, Epub3Images, Images, NoImages };

struct Acquisition {
  Text href;
  Format format = Format::None;
  Variant variant = Variant::None;
  uint8_t rank = 0;     // 0 = nenhuma; maior = melhor (TXT < EPUB qualquer < .images < .noimages)
  uint32_t length = 0;  // bytes, se o feed informou ("length"); 0 = desconhecido
};

enum class EntryKind : uint8_t { Other, Navigation, Book };

struct Entry {
  Text title;
  Text author;
  Text summary;   // <summary> ou <content> (text/html/xhtml) sem marcação, truncado com "…"
  Text language;  // dc(terms):language
  Text navHref;   // link para outro feed (subsection etc.)
  Acquisition acq;  // melhor aquisição baixável desta entrada
  EntryKind kind() const {
    if (acq.rank) return EntryKind::Book;
    if (!navHref.empty()) return EntryKind::Navigation;
    return EntryKind::Other;
  }
};

enum class FeedKind : uint8_t { Navigation, Acquisition };
enum class SearchKind : uint8_t { None, Description, Template };  // OSD a buscar | href com {searchTerms}

struct Page {
  Text title;
  Text nextHref;  // a página anterior volta pela pilha de URLs da interface (o rel="previous" não é guardado)
  Text searchHref;
  SearchKind searchKind = SearchKind::None;
  uint8_t count = 0;
  uint16_t dropped = 0;     // entradas descartadas (passou de kMaxEntries ou a arena acabou)
  // Publicações OPDS 2 puladas por não ter EPUB/TXT direto (borrow, PDF, áudio, DRM...). Com a página
  // cheia (kMaxEntries), todas as seguintes vão para dropped.
  uint16_t noDownload = 0;
  bool arenaFull = false;
  Entry entries[kMaxEntries];

  const char* str(Text t) const { return arena + t.off; }
  FeedKind kind() const;
  int bestBook() const;  // índice da entrada com a melhor aquisição, -1 se nenhuma
  uint16_t arenaUsed() const { return used; }
  void clear();

  // Interno do parser.
  char arena[kArenaBytes] = {0};
  uint16_t used = 1;  // arena[0] = '\0' (Text vazio)
};

}  // namespace cyd::opds
