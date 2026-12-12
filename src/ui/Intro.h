// Abertura ao ligar (só no boot "frio": não na volta do sono nem da Rede). O padrão é só o aviso de ligar
// (som de ligar ou /.cyd/sons/inicio.wav, e a vibração). Uma pasta src/local/, fora do git, pode trocar por uma
// abertura própria definindo esta mesma função: a daqui é fraca (weak) e o link fica com a de lá.
#pragma once
#include "ui/UiContext.h"

namespace cyd::ui {
void playIntro(UiContext& ctx);
}
