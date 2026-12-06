// Miniatura da capa do EPUB (fase 2c; ADR-0006 §7): gerada UMA vez, logo depois de indexar o livro, e gravada
// no cache (/.cyd/books/<id>/thumb.565), na biblioteca. O JPEG conferido fica como cover.jpg: a página da capa
// (1º item do spine só com a imagem) mostra a capa inteira em vez de "[imagem]".
//
// Só JPEG baseline com lados <= 4096 (epub::JpegProbe): os bytes da capa vão do ZIP para cover.jpg.tmp no
// diretório do livro, a LovyanGFX decodifica com escala de 1/2..1/8 (TJpgDec) ajustando a imagem dentro de
// kThumbW x kThumbH num sprite pequeno e os pixels (RGB565 com bytes trocados, o formato do painel) vão para
// thumb.565 via .tmp + troca. PNG e outros formatos: sem miniatura (a biblioteca mostra o ícone do tema).
// Formato do arquivo: "T565" + largura u16 LE + altura u16 LE + largura*altura pixels u16.
#pragma once
#include <stdint.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "core/Status.h"
#include "epub/Book.h"
#include "store/BookId.h"
#include "store/FileSystem.h"

namespace cyd::ui {

constexpr uint16_t kThumbW = 26;
constexpr uint16_t kThumbH = 34;
constexpr size_t kThumbHeader = 8;

// Gera a miniatura (o chamador fornece o Workspace e a janela do inflate, livres). Falha não é erro de leitura:
// o livro abre sem a capa.
Status makeCoverThumb(store::FileSystem& fs, store::BookId id, store::File& epub, const epub::BookInfo& info,
                      epub::Workspace& ws, const inflate::Window& win);

// Página da capa na leitura (fase 2c): cover.jpg do cache, ajustado e centralizado em (x, y, w, h). false se
// não houver (o capítulo de capa é pulado).
bool drawCover(lgfx::LovyanGFX& g, store::FileSystem& fs, store::BookId id, int16_t x, int16_t y, int16_t w,
               int16_t h);

// Lê thumb.565 (pixels no formato do painel) para buf (kThumbW*kThumbH u16). false se ausente/inválido.
bool loadCoverThumb(store::FileSystem& fs, store::BookId id, uint16_t* buf, uint16_t& w, uint16_t& h);

}  // namespace cyd::ui
