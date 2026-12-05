#include "ui/ReadingFonts.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "hal/SdFileSystem.h"
#include "perf_flags.h"
#include "store/ReadingSizes.h"
#include "ui/ReadingFont.h"
#include "ui/generated/ReadingFontLiterata13.h"
#include "ui/generated/ReadingFontLiterata15.h"
#include "ui/generated/ReadingFontLiterata17.h"
#include "ui/generated/ReadingFontLiterata19.h"
#include "ui/generated/ReadingFontLiterata22.h"

namespace cyd::ui {
namespace {

const EmbeddedFont kFonts[] = {
    {13, kReadingFontLiterata13, kReadingFontLiterata13Size},
    {15, kReadingFontLiterata15, kReadingFontLiterata15Size},
    {17, kReadingFontLiterata17, kReadingFontLiterata17Size},
    {19, kReadingFontLiterata19, kReadingFontLiterata19Size},
    {22, kReadingFontLiterata22, kReadingFontLiterata22Size},
};
static_assert(sizeof kFonts / sizeof kFonts[0] == store::kReadingSizeCount, "tamanhos embutidos != tabela");

// Build A/B da issue #3: a fonte da 0.2.0 (fonte.leitura em /.cyd/fonts), lida do SD a cada glifo.
bool loadLegacySdFont(UiContext& ctx) {
  char path[96];
  snprintf(path, sizeof path, "%s/%s", kFontOverrideDir, ctx.settings.readingFont);
  if (!ctx.sd.mounted() || !ctx.sd.exists(path)) return false;
  ReadingFont& f = ctx.readingFont;
  if (f.loaded() && strcmp(f.path(), path) == 0) return true;
  return f.load(ctx.sd, path) == Status::Ok;
}

}  // namespace

const EmbeddedFont* embeddedReadingFont(uint8_t px) {
  for (const auto& f : kFonts)
    if (f.px == px) return &f;
  return nullptr;
}

Status applyReadingFont(UiContext& ctx) {
  ReadingFont& font = ctx.readingFont;
  const uint8_t px = store::readingSizeIndex(ctx.settings.fontPx) >= 0 ? ctx.settings.fontPx
                                                                         : store::kDefaultReadingSize;
  if (kPerfLegacy && loadLegacySdFont(ctx)) return Status::Ok;

  // 1. Override do SD para este tamanho.
  char path[64];
  snprintf(path, sizeof path, "%s/leitura-%u.vlw", kFontOverrideDir, unsigned(px));
  if (!kPerfLegacy && ctx.sd.mounted() && ctx.sd.exists(path)) {
    if (font.loaded() && font.source() != ReadingFont::Source::Flash && strcmp(font.path(), path) == 0)
      return Status::Ok;  // remontagem com a mesma fonte já carregada
    const Status st = font.load(ctx.sd, path);
    if (st == Status::Ok) return st;
    log_w("fonte: override %s invalido (status=%u); usando a embutida", path, unsigned(st));
  }

  // 2. Embutida.
  const EmbeddedFont* e = embeddedReadingFont(px);
  if (!e) return Status::NotFound;
  char name[16];
  snprintf(name, sizeof name, "embutida:%u", unsigned(px));
  const ReadingFont::Source want = ctx.settings.fontInRam ? ReadingFont::Source::Ram : ReadingFont::Source::Flash;
  if (font.loaded() && strcmp(font.path(), name) == 0 && font.source() == want) return Status::Ok;
  return font.loadEmbedded(e->data, e->len, name, ctx.settings.fontInRam);
}

}  // namespace cyd::ui
