#pragma once
// Busca OPDS (RF-24): lê o documento OpenSearch (OSD) apontado por <link rel="search"> e expande o modelo
// de URL com os termos digitados (percent-encoding UTF-8). Observação de 05/12/2026: o OSD do Gutenberg
// (https://www.gutenberg.org/catalog/osd-books.xml) responde 404; por isso o catálogo pode trazer o modelo
// de busca pronto (lib/catalog), e esta leitura fica para catálogos como o calibre.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"
#include "net/Http.h"
#include "opds/XmlScanner.h"

namespace cyd::opds {

class OpenSearchParser : private detail::XmlHandler {
 public:
  OpenSearchParser() { reset(); }
  void reset();
  Status feed(const uint8_t* data, size_t n);  // como XmlScanner::feed
  // Ok se achou um <Url> utilizável (application/atom+xml, de preferência com profile=opds-catalog);
  // NotFound se não achou; Truncated/Corrupt/Unsupported conforme o documento.
  Status finish();
  const char* urlTemplate() const { return best_; }

 private:
  void startElement(const char* local) override;
  void attrBegin(const char* local) override;
  void attrData(const char* data, size_t n) override;
  void attrEnd() override {}
  void startElementEnd(bool selfClosing) override;
  void endElement(const char*) override {}
  void text(const char*, size_t) override {}

  detail::XmlScanner xml_;
  Status result_ = Status::Ok;
  bool rootOk_ = false;
  bool rootSeen_ = false;
  bool inUrl_ = false;
  uint8_t attr_ = 0;  // 0 nenhum, 1 type, 2 template
  bool tmplTooLong_ = false;
  uint16_t tmplLen_ = 0;
  uint8_t typeLen_ = 0;
  uint8_t bestScore_ = 0;
  char type_[80] = {0};
  char tmpl_[net::kMaxUrl] = {0};
  char best_[net::kMaxUrl] = {0};
};

// Troca {searchTerms} pelos termos (aparados e codificados), {startPage}/{startIndex} por 1, {count} por
// 25, {language} por *, {inputEncoding}/{outputEncoding} por UTF-8; parâmetros opcionais ({x?}) e
// desconhecidos ficam vazios. Ok; Empty (termos vazios); Corrupt (sem {searchTerms}); Truncated.
// Resolva o resultado com net::resolveLink contra a URL do OSD (o modelo pode ser relativo).
Status expandSearchTemplate(const char* tmpl, const char* terms, char* out, size_t cap);

}  // namespace cyd::opds
