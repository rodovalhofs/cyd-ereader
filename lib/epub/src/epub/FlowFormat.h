#pragma once
#include <cstddef>
#include <cstdint>

// Formato do ARQUIVO DE FLUXO de um capítulo EPUB (ADR-0006 §4), versão 1 — `chNNNN.flw`.
// Escrito por ChapterConverter; lido pelo futuro EpubFlow : flow::FlowSource. O deslocamento (flow::Offset)
// de um caractere é a posição do seu primeiro byte NO ARQUIVO (cabeçalho incluso).
//
// Cabeçalho (16 bytes, little-endian):
//   0  'C' 'Y' 'D' 'F'   magic
//   4  u8  flowVersion   = kFlowVersion (entra na posição salva; versão diferente -> reconverter)
//   5  u8  headerSize    = 16 (o corpo começa aqui)
//   6  u16 flags         ChapterFlag (degradações na conversão)
//   8  u32 bodySize      bytes do corpo; 0 = arquivo incompleto (conversão interrompida) -> reconverter.
//                        Arquivo válido <=> fileSize == headerSize + bodySize.
//   12 u32 sourceCrc     CRC-32 declarado da entrada XHTML de origem (invalidação do cache)
//
// Corpo: UTF-8 válido intercalado com marcadores de 2 bytes. Nenhum byte de texto é < 0x20 ou 0x7F, então
// 0x1E e 0x1F só aparecem como marcadores, e o byte seguinte (payload) é sempre ASCII 0x40..0x7F — nunca um
// byte de continuação UTF-8. Logo, de qualquer posição dá para achar a fronteira de code point ou de marcador
// andando para trás, como em UTF-8 puro.
//   0x1E K   início de bloco. K = 0x40 | tipo (BlockType, 1..11) | (0x20 se continuação).
//            Continuação = nova linha dentro do mesmo bloco lógico (<br>, texto retomado depois de uma imagem,
//            corte forçado): sem recuo de primeira linha nem espaço extra; o tipo repete o do bloco.
//   0x1F S   estilo dos caracteres seguintes. S = 0x40 | bits (bit 0 negrito, bit 1 itálico).
// Invariantes que o leitor pode assumir:
//   - O corpo não vazio começa com 0x1E. Nenhum bloco é vazio (todo 0x1E é seguido de ao menos 1 caractere,
//     possivelmente depois de um 0x1F).
//   - O estilo volta a 0 em TODO 0x1E (inclusive continuação); se o texto seguinte não for normal, o 0x1F vem
//     logo depois do 0x1E. Assim, o estado completo (tipo + estilo) num deslocamento sai do 0x1E anterior.
//   - Entre dois 0x1E há no máximo kMaxBlockBytes bytes: o escritor corta no primeiro espaço depois de
//     kCutAfterBytes (o espaço vira o corte) ou, sem espaço, à força em kMaxBlockBytes (numa fronteira de code
//     point). Buscar o início de bloco para trás lê no máximo ~4,4 KB (ADR-0005 §5, como o corte do TXT).
//   - Espaços já colapsados: no máximo um U+0020 seguido, nunca no início nem no fim de um bloco.
//     U+00A0 (nbsp) e U+00AD (hífen suave) são preservados.
//   - Imagem = bloco Image com o texto "[imagem]" ou "[imagem: <alt>]"; régua (hr) = bloco Rule com "* * *";
//     item de lista começa com "– " (ul) ou "N. " (ol), dentro do texto do bloco.
namespace cyd::epub {
constexpr uint8_t kFlowVersion = 1;
constexpr size_t kFlowHeaderSize = 16;
constexpr uint8_t kMarkBlock = 0x1E;
constexpr uint8_t kMarkStyle = 0x1F;
constexpr uint8_t kContinuation = 0x20;
constexpr size_t kCutAfterBytes = 4096;
constexpr size_t kMaxBlockBytes = 4096 + 256;

enum class BlockType : uint8_t { Paragraph = 1, H1, H2, H3, H4, H5, H6, Quote, ListItem, Rule, Image };
constexpr uint8_t kStyleBold = 1;
constexpr uint8_t kStyleItalic = 2;

enum ChapterFlag : uint16_t {
  kFlagTruncated = 1u << 0,        // a entrada parou num limite (tamanho declarado/razão/máximo): fluxo parcial
  kFlagCrcMismatch = 1u << 1,      // CRC da entrada não confere (texto exibido mesmo assim)
  kFlagBadEncoding = 1u << 2,      // bytes UTF-8 inválidos viraram U+FFFD
  kFlagMarkupRecovered = 1u << 3,  // XHTML mal formado (recuperado)
  kFlagDepthClipped = 1u << 4,     // aninhamento além do limite: excesso achatado
  kFlagTranscoded = 1u << 5,       // declarado ISO-8859-1/windows-1252: convertido para UTF-8
  kFlagSourceCorrupt = 1u << 6,    // DEFLATE inválido no meio: fluxo parcial
  kFlagImageOnly = 1u << 7,        // só imagem(ns), nenhum texto (ex.: a página da capa): o leitor não mostra
                                   // "[imagem]" sozinho — capa no 1º item, senão pula o capítulo
};

// Âncoras (#fragmento do sumário, fase 2c): hash FNV-1a 32 do id/name do elemento, igual ao do fragmento do
// href (sem '#', %XX decodificado). 0 fica reservado para "sem fragmento".
constexpr uint32_t kNoAnchor = 0xFFFFFFFFu;  // âncora pedida e não encontrada no capítulo
uint32_t anchorHash(const char* s, size_t n);

struct FlowHeader {
  uint8_t version = 0;
  uint16_t flags = 0;
  uint32_t bodySize = 0;
  uint32_t sourceCrc = 0;
};
// false se o magic, a versão ou o headerSize não conferirem (n >= kFlowHeaderSize).
bool parseFlowHeader(const uint8_t* buf, size_t n, FlowHeader& out);
void writeFlowHeader(const FlowHeader& h, uint8_t out[kFlowHeaderSize]);

enum class TokenKind : uint8_t { Char, Block, Style, Truncated };
struct Token {
  TokenKind kind;
  uint8_t len;  // bytes consumidos
  char32_t cp;  // Char (U+FFFD se inválido)
  BlockType block;
  bool continuation;
  uint8_t style;
};
// Decodifica o token em buf[pos..len). Truncated se o buffer acabar no meio de um marcador.
Token decodeToken(const uint8_t* buf, size_t len, size_t pos);
}  // namespace cyd::epub
