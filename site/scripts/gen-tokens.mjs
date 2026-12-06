// Gera assets/css/tokens.css (cores do Material Design 3) a partir de UMA cor semente, com a biblioteca
// oficial do Google (@material/material-color-utilities, esquema TonalSpot = o padrão do Material You).
// Ferramenta de desenvolvimento: o site NÃO depende dela em tempo de execução nem tem build step.
//
//   cd site
//   npm install --no-save @material/material-color-utilities@0.3.0  # a 0.4.0 tem um import ESM quebrado no Node
//   node scripts/gen-tokens.mjs            # ou: node scripts/gen-tokens.mjs "#C27C2C"
//
// Também confere o contraste (WCAG 2.x) dos pares texto/fundo usados pelo site e falha abaixo de 4,5:1.
import { writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import {
  argbFromHex, hexFromArgb, Hct, SchemeTonalSpot, MaterialDynamicColors as C,
} from "@material/material-color-utilities";

const SEED = process.argv[2] || "#C27C2C"; // âmbar de "luz de leitura" (combina com o modo sépia do aparelho)
const ROLES = [
  "primary", "onPrimary", "primaryContainer", "onPrimaryContainer", "inversePrimary",
  "secondary", "onSecondary", "secondaryContainer", "onSecondaryContainer",
  "tertiary", "onTertiary", "tertiaryContainer", "onTertiaryContainer",
  "error", "onError", "errorContainer", "onErrorContainer",
  "background", "onBackground", "surface", "onSurface", "surfaceVariant", "onSurfaceVariant",
  "surfaceDim", "surfaceBright", "surfaceContainerLowest", "surfaceContainerLow", "surfaceContainer",
  "surfaceContainerHigh", "surfaceContainerHighest", "inverseSurface", "inverseOnSurface",
  "outline", "outlineVariant", "shadow", "scrim", "surfaceTint",
];
const kebab = (s) => s.replace(/[A-Z]/g, (m) => "-" + m.toLowerCase());

function scheme(isDark) {
  const s = new SchemeTonalSpot(Hct.fromInt(argbFromHex(SEED)), isDark, 0.0);
  const out = {};
  for (const r of ROLES) out[r] = hexFromArgb(C[r].getArgb(s));
  return out;
}

function lum(hex) {
  const c = [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255)
    .map((v) => (v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4));
  return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}
const ratio = (a, b) => { const [x, y] = [lum(a), lum(b)].sort((p, q) => q - p); return (x + 0.05) / (y + 0.05); };

const PAIRS = [
  ["onPrimary", "primary"], ["onPrimaryContainer", "primaryContainer"],
  ["onSecondaryContainer", "secondaryContainer"], ["onTertiaryContainer", "tertiaryContainer"],
  ["onErrorContainer", "errorContainer"], ["onSurface", "surface"], ["onSurfaceVariant", "surface"],
  ["onSurfaceVariant", "surfaceContainerHigh"], ["primary", "surface"], ["primary", "surfaceContainerLow"],
  ["error", "surface"], ["inverseOnSurface", "inverseSurface"], ["tertiary", "surface"],
];

let css = `/* Gerado por scripts/gen-tokens.mjs — NÃO editar à mão.
 * Material Design 3, esquema TonalSpot (@material/material-color-utilities 0.3.0), semente ${SEED}.
 * Tema: claro por padrão; escuro com prefers-color-scheme ou data-theme="dark" no <html>. */\n`;
const block = (sel, sch) => `${sel} {\n${ROLES.map((r) => `  --md-sys-color-${kebab(r)}: ${sch[r]};`).join("\n")}\n}\n`;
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
console.log("light primary", light.primary, "dark primary", dark.primary);
process.exit(bad ? 1 : 0);
