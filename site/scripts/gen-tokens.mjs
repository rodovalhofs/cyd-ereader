// Gera assets/css/tokens.css (cores do Material Design 3) a partir de UMA cor semente, com a biblioteca
// oficial do Google (@material/material-color-utilities). Ferramenta de desenvolvimento: o site NÃO depende
// dela em tempo de execução nem tem build step.
//
//   cd site
//   npm install --no-save @material/material-color-utilities@0.3.0  # a 0.4.0 tem um import ESM quebrado no Node
//   node scripts/gen-tokens.mjs            # ou: node scripts/gen-tokens.mjs "#C27C2C"
//
// Esquema: variante Fidelity (a semente vai fiel para primary-container), mas com as paletas neutral e
// neutralVariant de croma ~2 no lugar das da Fidelity (croma/8 e croma/8+4). Resultado: superfícies quase
// cinza, para a captura da tela do aparelho (página #FFFFFF) ser a coisa mais clara da página, e o âmbar
// só nas ações e nos links. Mais uma cor custom "warning" harmonizada com a semente (avisos de atenção,
// diferentes do âmbar das ações). Papéis descontinuados do MD3 (background, surface-variant, surface-tint)
// ficam de fora; os papéis fixed entram.
//
// Também confere o contraste (WCAG 2.x) dos pares texto/fundo usados pelo site e falha abaixo de 4,5:1.
import { writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import {
  argbFromHex, hexFromArgb, Hct, Blend, TonalPalette, DynamicScheme, SchemeFidelity, MaterialDynamicColors as C,
} from "@material/material-color-utilities";

const SEED = process.argv[2] || "#C27C2C"; // âmbar de "luz de leitura" (combina com o modo sépia do aparelho)
const NEUTRAL_CHROMA = 1;
const WARNING_SOURCE = "#E8D000"; // amarelo de atenção, harmonizado com a semente (fica distinto do âmbar)

const ROLES = [
  "primary", "onPrimary", "primaryContainer", "onPrimaryContainer", "inversePrimary",
  "primaryFixed", "primaryFixedDim", "onPrimaryFixed", "onPrimaryFixedVariant",
  "secondary", "onSecondary", "secondaryContainer", "onSecondaryContainer",
  "secondaryFixed", "secondaryFixedDim", "onSecondaryFixed", "onSecondaryFixedVariant",
  "tertiary", "onTertiary", "tertiaryContainer", "onTertiaryContainer",
  "tertiaryFixed", "tertiaryFixedDim", "onTertiaryFixed", "onTertiaryFixedVariant",
  "error", "onError", "errorContainer", "onErrorContainer",
  "surface", "onSurface", "onSurfaceVariant",
  "surfaceDim", "surfaceBright", "surfaceContainerLowest", "surfaceContainerLow", "surfaceContainer",
  "surfaceContainerHigh", "surfaceContainerHighest", "inverseSurface", "inverseOnSurface",
  "outline", "outlineVariant", "shadow", "scrim",
];
const kebab = (s) => s.replace(/[A-Z]/g, (m) => "-" + m.toLowerCase());

const seedHct = Hct.fromInt(argbFromHex(SEED));
const warnPalette = TonalPalette.fromInt(Blend.harmonize(argbFromHex(WARNING_SOURCE), argbFromHex(SEED)));

function scheme(isDark) {
  const base = new SchemeFidelity(seedHct, isDark, 0.0);
  const s = new DynamicScheme({
    sourceColorArgb: base.sourceColorArgb,
    variant: base.variant,
    contrastLevel: 0.0,
    isDark,
    primaryPalette: base.primaryPalette,
    secondaryPalette: base.secondaryPalette,
    tertiaryPalette: base.tertiaryPalette,
    neutralPalette: TonalPalette.fromHueAndChroma(seedHct.hue, NEUTRAL_CHROMA),
    neutralVariantPalette: TonalPalette.fromHueAndChroma(seedHct.hue, NEUTRAL_CHROMA),
  });
  const out = {};
  for (const r of ROLES) out[r] = hexFromArgb(C[r].getArgb(s));
  // cor custom (regra do MD3 para cores custom: 40/100/90/10 no claro, 80/20/30/90 no escuro)
  const tone = (t) => hexFromArgb(warnPalette.tone(t));
  Object.assign(out, isDark
    ? { warning: tone(80), onWarning: tone(20), warningContainer: tone(30), onWarningContainer: tone(90) }
    : { warning: tone(40), onWarning: tone(100), warningContainer: tone(90), onWarningContainer: tone(10) });
  return out;
}
const ALL = [...ROLES, "warning", "onWarning", "warningContainer", "onWarningContainer"];

function lum(hex) {
  const c = [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255)
    .map((v) => (v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4));
  return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}
const ratio = (a, b) => { const [x, y] = [lum(a), lum(b)].sort((p, q) => q - p); return (x + 0.05) / (y + 0.05); };

const PAIRS = [
  ["onPrimary", "primary"], ["onPrimaryContainer", "primaryContainer"],
  ["onSecondaryContainer", "secondaryContainer"], ["onTertiaryContainer", "tertiaryContainer"],
  ["onErrorContainer", "errorContainer"], ["onWarningContainer", "warningContainer"],
  ["onSurface", "surface"], ["onSurfaceVariant", "surface"], ["onSurfaceVariant", "surfaceContainerLow"],
  ["onSurfaceVariant", "surfaceContainerHigh"], ["onSurface", "surfaceContainerHigh"],
  ["primary", "surface"], ["primary", "surfaceContainerLow"], ["primary", "surfaceContainer"],
  ["error", "surface"], ["inverseOnSurface", "inverseSurface"], ["inversePrimary", "inverseSurface"],
  ["tertiary", "surface"],
];

let css = `/* Gerado por scripts/gen-tokens.mjs — NÃO editar à mão.
 * Material Design 3, variante Fidelity com neutros de croma ${NEUTRAL_CHROMA} (@material/material-color-utilities 0.3.0),
 * semente ${SEED}; cor custom warning (fonte ${WARNING_SOURCE}, harmonizada com a semente).
 * Tema: claro por padrão; escuro com prefers-color-scheme ou data-theme="dark" no <html>. */\n`;
const block = (sel, sch) => `${sel} {\n${ALL.map((r) => `  --md-sys-color-${kebab(r)}: ${sch[r]};`).join("\n")}\n}\n`;
const light = scheme(false), dark = scheme(true);
css += block(":root,\n:root[data-theme=\"light\"]", light);
css += `:root { color-scheme: light; }\n:root[data-theme="dark"] { color-scheme: dark; }\n`;
css += block(":root[data-theme=\"dark\"]", dark);
css += `@media (prefers-color-scheme: dark) {\n${block("  :root:not([data-theme=\"light\"])", dark).replace(/\n(?=.)/g, "\n  ")}  :root:not([data-theme="light"]) { color-scheme: dark; }\n}\n`;

let bad = 0;
for (const [name, sch] of [["light", light], ["dark", dark]]) {
  for (const [fg, bg] of PAIRS) {
    const r = ratio(sch[fg], sch[bg]);
    if (r < 4.5) { bad++; console.error(`AA falhou (${name}) ${fg} sobre ${bg}: ${r.toFixed(2)}`); }
  }
}
const out = fileURLToPath(new URL("../assets/css/tokens.css", import.meta.url));
writeFileSync(out, css);
console.log(`ok: ${out} (semente ${SEED}); pares fora do AA: ${bad}`);
for (const [name, sch] of [["light", light], ["dark", dark]]) {
  console.log(name, "surface", sch.surface, "primary", sch.primary, "primaryContainer", sch.primaryContainer,
    "onSurfaceVariant", sch.onSurfaceVariant, "warningContainer", sch.warningContainer);
}
process.exit(bad ? 1 : 0);
