#pragma once
// Rotas e utilidades do servidor de envio (fase 3). Puro: o servidor do firmware (src/net/RecvServer) só lê
// e escreve no socket e no cartão.
//
//   GET  /                  página de envio (gzip, embutida na flash)
//   GET  /api/info?k=K      JSON: aparelho, versão, espaço livre, limite, coleções de /books
//   GET  /api/list?k=K&col=C        JSON: livros (.txt/.epub/.cydq) e subcoleções de /books/C
//   PUT  /api/upload?k=K&col=C&name=N   corpo = o arquivo (Content-Length obrigatório), gravado em streaming
//   GET  /favicon.ico       204
// K é o código de 4 dígitos da tela Receber (novo a cada abertura, no endereço e no QR): sem ele as rotas /api/*
// respondem 403, e outro aparelho da rede local não grava nem lista nada. PUT exige pré-voo CORS em outra
// origem e o servidor não responde CORS: um site qualquer aberto no navegador não consegue mandar arquivos ao
// aparelho. O Host precisa ser o IP ou o nome mDNS (contra DNS rebinding).
#include <cstddef>
#include <cstdint>
#include "recv/HttpRequest.h"

namespace cyd::recv {

constexpr const char* kMdnsHost = "cyd-ereader";  // http://cyd-ereader.local/
constexpr size_t kKeyLen = 4;                       // código de acesso (parâmetro k)

enum class Route : uint8_t { NotFound, Page, Info, List, Upload, Favicon, MethodNotAllowed, Forbidden };

// Rota pelo método e pelo caminho do alvo. HEAD vale como GET nas rotas GET. As rotas /api/* sem o parâmetro
// k igual a `key` viram Forbidden (key vazia ou nula: nenhuma passa).
Route route(Method m, const char* target, const char* key);

// Separa o alvo em caminho e query (sem o "?"): devolve o tamanho do caminho; query aponta para dentro de
// target ("" se não houver).
size_t splitTarget(const char* target, const char** query);

// Host permitido: o IP do aparelho ou <kMdnsHost>[.local], com ou sem ":80", sem diferenciar caixa.
bool hostAllowed(const char* host, const char* ip);

// Percent-decoding (RFC 3986) de in[0..n); plus = '+' vira espaço (query de formulário). Recusa %00,
// %XX malformado e bytes de controle decodificados. out com NUL; false se inválido ou não couber.
bool percentDecode(const char* in, size_t n, char* out, size_t cap, bool plus);

// Valor decodificado do parâmetro key na query ("a=1&b=2"). false se ausente, inválido ou longo demais.
bool queryParam(const char* query, const char* key, char* out, size_t cap);
// Como queryParam para um parâmetro opcional: true se ausente (out = "") ou válido; false se veio mas é
// inválido ou longo demais (o chamador recusa em vez de cair no padrão em silêncio).
bool optionalParam(const char* query, const char* key, char* out, size_t cap);

// Escapa para dentro de uma string JSON (aspas, barra invertida, controles como \u00XX). Devolve o tamanho
// escrito (sem NUL), ou 0 se não couber (out = "").
size_t jsonEscape(const char* in, char* out, size_t cap);

// Linha de status padrão ("Not Found"...).
const char* reasonPhrase(uint16_t status);

}  // namespace cyd::recv
