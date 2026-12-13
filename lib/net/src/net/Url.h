#pragma once
// URLs do modo rede (ADR-0009): análise de http/https, resolução de hrefs relativos dos feeds OPDS
// (RFC 3986 §5.2, com remoção de segmentos "." e "..") e percent-encoding de termos de busca em UTF-8.
// Sem heap: o chamador fornece os buffers. Fragmentos ("#...") são sempre descartados.
#include <cstddef>
#include <cstdint>
#include "core/Status.h"

namespace cyd::net {

enum class Scheme : uint8_t { Http, Https };

// Visões para dentro da string analisada (que precisa continuar viva).
struct Url {
  Scheme scheme = Scheme::Https;
  const char* host = nullptr;
  size_t hostLen = 0;
  uint16_t port = 0;           // explícita ou a padrão do esquema (80/443)
  const char* path = nullptr;  // caminho; "/" se vazio
  size_t pathLen = 0;
  const char* query = nullptr;  // "?..." (com o "?"), sem o fragmento; queryLen = 0 se não houver
  size_t queryLen = 0;
};

// Ok; Unsupported se o esquema não for http/https ou se houver credenciais (user@host);
// Corrupt se não for absoluta, se o host faltar ou tiver espaço, ou se a porta for inválida.
Status parseUrl(const char* url, Url& out);

// Resolve `ref` (href de um feed) contra `base` (URL absoluta do feed) e escreve a URL absoluta em `out`.
// Espaços nas pontas de `ref` são ignorados; espaço, aspas, <, >, controles e bytes >= 0x80 (UTF-8) no
// meio viram %HH. Ok; Unsupported se `ref` tiver outro esquema (data:, mailto:...); Corrupt se `base` não
// for http(s) absoluta; Truncated se não couber em cap (out fica "" quando cap > 0). `out` não pode ser o
// mesmo buffer de `base` ou `ref`.
Status resolveUrl(const char* base, const char* ref, char* out, size_t cap);

// Como resolveUrl, para seguir um link do feed: se `base` é https e o resultado é http, vira https no mesmo host
// e na porta padrão (ADR-0009 §4, RNF-16: um catálogo seguro nunca leva a uma conexão sem TLS; o certificado
// do host é conferido como sempre).
Status resolveLink(const char* base, const char* ref, char* out, size_t cap);

// Percent-encoding de um componente de query (RFC 3986 §2.3): só A-Z a-z 0-9 - . _ ~ passam; o resto,
// inclusive os bytes UTF-8 de acentos, vira %HH (espaço = %20). Truncated se não couber (out = "").
Status encodeQueryComponent(const char* text, char* out, size_t cap);

}  // namespace cyd::net
