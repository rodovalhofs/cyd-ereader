#pragma once
#include <cstdint>
#include "store/FileSystem.h"

namespace cyd::store {
// /.cyd/settings.txt (arquitetura §15). Chaves: fonte.leitura, layout.margem_px, layout.entrelinha_pct,
// layout.recuo_px, layout.justificar, brilho.nivel, energia.escurecer_s, energia.apagar_s,
// energia.dormir_s, bateria.instalada, bateria.divisor_x1000, biblioteca.abrir_ultimo; desde a 0.3.0
// (fase 2b, chaves novas, formato ainda versao=1): fonte.tamanho, fonte.memoria, leitura.cores, tema,
// brilho.auto, brilho.auto_min, brilho.ldr_claro, brilho.ldr_escuro; desde a fase 5 (issue #21):
// biblioteca.ordem; desde a 0.7.0 (fase 3): rede.ntp; desde a 1.0.0 (issue #36): som.ligado, som.volume,
// vibra.ligada, vibra.forca, som.pagina, som.toque; desde a issue #45: leitura.ilustracoes. O fuso não é configurável: horário de Brasília fixo
// (core::kTimezone, src/hal/WallClock.h).
// energia.*_s: 0..86400 (1 dia); fora da faixa a linha é ignorada (padrão).
// fonte.leitura: OBSOLETA desde a 0.3.0 (a fonte vem da flash; o tamanho é fonte.tamanho). Continua lida e
// gravada para o arquivo servir também a um firmware 0.2.0 (volta de versão), mas o firmware a ignora.

// Cores da página de leitura: as sugeridas pelo tema ou uma escolha fixa do usuário.
enum class ReadingColors : uint8_t { Theme = 0, Light = 1, Sepia = 2, Dark = 3 };

// Aviso ao virar página (som.pagina) e ao tocar num botão (som.toque); os eventos raros seguem só som.ligado e
// vibra.ligada.
enum class ReadingCue : uint8_t { None = 0, Sound = 1, Vibe = 2, Both = 3 };

// Ordem da biblioteca (fase 5): título (padrão, a ordem de antes), lidos por último primeiro, ou autor.
enum class LibrarySort : uint8_t { Title = 0, Recent = 1, Author = 2 };
constexpr uint8_t kLibrarySortCount = 3;
// "titulo" | "recentes" | "autor" (o valor gravado em biblioteca.ordem).
const char* librarySortName(LibrarySort s);
bool parseLibrarySort(const char* v, LibrarySort& out);

struct Settings {
  char     readingFont[48];      // fonte.leitura (obsoleta, ver acima)
  uint8_t  marginPx;             // layout.margem_px
  uint8_t  lineSpacingPct;       // layout.entrelinha_pct
  uint8_t  indentPx;             // layout.recuo_px
  bool     justify;              // layout.justificar
  uint8_t  brightness;           // brilho.nivel 0..100
  uint32_t dimAfterS;            // energia.escurecer_s
  uint32_t offAfterS;            // energia.apagar_s
  uint32_t sleepAfterS;          // energia.dormir_s (0 = nunca)
  bool     batteryInstalled;     // bateria.instalada
  uint16_t batteryDividerX1000;  // bateria.divisor_x1000
  bool     openLastBook;         // biblioteca.abrir_ultimo
  uint8_t  fontPx;               // fonte.tamanho: 13, 15, 17, 19 ou 22 (store/ReadingSizes.h)
  bool     fontInRam;            // fonte.memoria: flash (false, padrão) | ram (cópia na RAM, A/B)
  ReadingColors readingColors;   // leitura.cores: tema | claro | sepia | escuro
  char     theme[16];            // tema: identificador ([a-z0-9_-], até 15); desconhecido -> clássico
  bool     autoBrightness;       // brilho.auto: brilho pelo sensor de luz (LDR, GPIO34)
  uint8_t  autoMinPct;           // brilho.auto_min: brilho no escuro (0..100); o máximo é brilho.nivel
  uint16_t ldrBright;            // brilho.ldr_claro: leitura bruta do LDR com luz forte (0..4095)
  uint16_t ldrDark;              // brilho.ldr_escuro: leitura bruta do LDR no escuro (0..4095)
  LibrarySort librarySort;       // biblioteca.ordem: titulo | recentes | autor
  char     ntpServer[64];        // rede.ntp: servidor NTP do relógio ([A-Za-z0-9.-], até 63)
  bool     soundOn;              // som.ligado
  uint8_t  soundVolume;          // som.volume 0..100
  bool     vibeOn;               // vibra.ligada
  uint8_t  vibeStrength;         // vibra.forca: 1 fraca | 2 media | 3 forte
  ReadingCue pageCue;            // som.pagina: nada | som | vibra | ambos
  ReadingCue tapCue;             // som.toque: nada | som | vibra | ambos
  bool     illustrations;        // leitura.ilustracoes: imagens do EPUB no texto (padrão sim)
};
// literata-20.vlw, 10, 120, 16, false, 80, 60, 120, 0, false, 2000, false; 15, flash, tema, "classico",
// false, 10, 100, 2500; titulo; "pool.ntp.org"; true, 60, true, forte, nada, nada.
Settings defaultSettings();
// Ausente ou corrompido -> `out` = padrões e Status informativo (NotFound / Corrupt); Ok se lido.
Status loadSettings(FileSystem& fs, Settings& out);
Status saveSettings(FileSystem& fs, const Settings& s);
}  // namespace cyd::store
