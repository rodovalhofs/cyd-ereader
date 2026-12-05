// Fontes de leitura embutidas (fase 2b) e a escolha da fonte conforme as configurações.
#pragma once
#include <stdint.h>

#include "core/Status.h"
#include "ui/UiContext.h"

namespace cyd::ui {

struct EmbeddedFont {
  uint8_t px;
  const uint8_t* data;  // VLW na flash
  uint32_t len;
};

// VLW embutido de px (13, 15, 17, 19 ou 22), ou nullptr.
const EmbeddedFont* embeddedReadingFont(uint8_t px);

constexpr const char* kFontOverrideDir = "/.cyd/fonts";

// Carrega a fonte de leitura das configurações (settings.fontPx, settings.fontInRam):
//   1. override opcional do SD: /.cyd/fonts/leitura-<px>.vlw (copiado para a RAM, como na 0.2.0);
//   2. senão, a Literata embutida desse tamanho, lida da flash (ou copiada para a RAM se fonte.memoria=ram).
// Não recarrega se a mesma fonte, da mesma origem, já está carregada. Build CYD_PERF_LEGACY=1: a fonte de
// fonte.leitura do SD, lida glifo a glifo (comparação A/B com a fase 1), com a embutida como reserva.
Status applyReadingFont(UiContext& ctx);

}  // namespace cyd::ui
