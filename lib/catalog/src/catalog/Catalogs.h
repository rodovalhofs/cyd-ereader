#pragma once
// Lista de catálogos OPDS (RF-22, ADR-0009 §5) em /.cyd/catalogs.txt, uma linha por catálogo:
//
//   Nome | URL do feed [| modelo de busca com {searchTerms}]
//
// Linhas vazias e as que começam com # ou ; são ignoradas, assim como "chave=valor" sem "|" (ex.:
// "versao=1", reservado). URLs só http:// ou https:// (até net::kMaxUrl - 1 bytes); "|" dentro de URL
// tem de vir como %7C. Se o arquivo faltar, não puder ser lido ou não tiver nenhuma linha válida, valem os
// catálogos padrão (Gutenberg, textos.info, Ebooks gratuits e Ebooks-BNR). Sem heap: tudo numa arena fixa.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "store/FileSystem.h"

namespace cyd::catalog {

constexpr const char* kCatalogsPath = "/.cyd/catalogs.txt";
constexpr size_t kMaxCatalogs = 12;
constexpr size_t kMaxName = 48;       // bytes com NUL; nomes maiores são truncados (em UTF-8 válido)
constexpr size_t kMaxLine = 512;      // linhas maiores são descartadas (contam em skipped)
constexpr size_t kArenaBytes = 2048;

struct Catalog {
  const char* name;
  const char* url;
  const char* search;  // "" se o catálogo não tiver modelo de busca próprio
};

class CatalogList {
 public:
  CatalogList() { clear(); }
  void clear();
  void loadDefaults();
  // Valida e acrescenta (os trechos não precisam de NUL). false se inválido ou sem espaço.
  bool add(const char* name, size_t nameLen, const char* url, size_t urlLen, const char* search, size_t searchLen);

  uint8_t count() const { return count_; }
  Catalog at(uint8_t i) const;
  uint16_t skipped() const { return skipped_; }   // linhas com "|" recusadas
  bool usingDefaults() const { return defaults_; }
  void markSkipped() {
    if (skipped_ < 0xFFFF) ++skipped_;
  }

 private:
  const char* put(const char* s, size_t n);

  struct Item { uint16_t name, url, search; };
  Item items_[kMaxCatalogs];
  uint8_t count_ = 0;
  uint16_t skipped_ = 0;
  bool defaults_ = false;
  uint16_t used_ = 0;
  char arena_[kArenaBytes];
};

// Interpreta o texto de um catalogs.txt (sem aplicar os padrões).
void parseCatalogs(const char* text, size_t len, CatalogList& out);

// Lê kCatalogsPath em streaming (o tamanho do arquivo não importa). Ok = do arquivo; NotFound = sem
// arquivo; Empty = nenhuma linha válida; IoError = erro de leitura. Nos três últimos, `out` recebe os
// padrões (usingDefaults() = true).
Status loadCatalogs(store::FileSystem& fs, CatalogList& out);

// Texto do arquivo padrão (comentado, com exemplo de calibre local) e gravação dele se ainda não existir
// (troca segura do ADR-0012). Um padrão antigo (rc.1 ou 1.0.0) intacto é trocado pelo atual. Ok; End se já
// existia um arquivo do usuário; IoError.
const char* defaultCatalogsText();
Status writeDefaultCatalogs(store::FileSystem& fs);

}  // namespace cyd::catalog
