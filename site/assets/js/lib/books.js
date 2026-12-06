// Checagem dos arquivos antes do envio: só TXT/EPUB, tamanho aceito pelo firmware, EPUB válido (ZIP) e
// sinais de DRM (o aparelho não abre livros com DRM).
//
// PONTO DE EXTENSÃO (conversão no navegador, prevista para depois): `converters` recebe funções
// async (file: { name, bytes }) => { name, bytes } | null. A primeira que devolver algo substitui o
// arquivo antes da checagem; ex.: um conversor de EPUB para TXT paginável ou de .docx/.html para .txt.
// Hoje a lista é vazia e os arquivos vão como estão.

import { isBookFile, splitExtension, PUT_MAX_BYTES } from "./fatname.js";

export const converters = [];

/** Aplica o primeiro conversor que aceitar o arquivo (nenhum, por enquanto). */
export async function convert(file) {
  for (const c of converters) {
    const out = await c(file);
    if (out) return out;
  }
  return file;
}

const ascii = (s) => Uint8Array.from(s, (c) => c.charCodeAt(0));

/** Posição de `needle` em `hay` (busca simples; arquivos de até 16 MiB). */
export function indexOfBytes(hay, needle, from = 0) {
  const first = needle[0];
  const last = hay.length - needle.length;
  outer: for (let i = hay.indexOf(first, from); i !== -1 && i <= last; i = hay.indexOf(first, i + 1)) {
    for (let k = 1; k < needle.length; k += 1) if (hay[i + k] !== needle[k]) continue outer;
    return i;
  }
  return -1;
}

const ZIP_MAGIC = ascii("PK\u0003\u0004");
const RIGHTS = ascii("META-INF/rights.xml");
const ENCRYPTION = ascii("META-INF/encryption.xml");
const ADOBE_ADEPT = ascii("http://ns.adobe.com/adept");
const FONT_OBFUSCATION = [ascii("http://www.idpf.org/2008/embedding"), ascii("http://ns.adobe.com/pdf/enc#RC")];

/**
 * { ok, kind: "txt"|"epub"|null, error?: código, warnings: códigos[] }
 * erros: "type" (não é TXT/EPUB), "empty", "too-big", "not-epub" (EPUB que não é ZIP)
 * avisos: "drm" (quase certo), "maybe-drm" (há encryption.xml: pode ser só fonte ofuscada)
 */
export function inspectBook(name, bytes) {
  const warnings = [];
  if (!isBookFile(name)) return { ok: false, kind: null, error: "type", warnings };
  const kind = splitExtension(name)[1].slice(1);
  if (bytes.length === 0) return { ok: false, kind, error: "empty", warnings };
  if (bytes.length > PUT_MAX_BYTES) return { ok: false, kind, error: "too-big", warnings };
  if (kind === "epub") {
    if (indexOfBytes(bytes.subarray(0, 4), ZIP_MAGIC) !== 0) return { ok: false, kind, error: "not-epub", warnings };
    // Nomes de arquivo do ZIP ficam sem compressão nos cabeçalhos: dá para achá-los sem descompactar.
    if (indexOfBytes(bytes, RIGHTS) !== -1 || indexOfBytes(bytes, ADOBE_ADEPT) !== -1) {
      warnings.push("drm");
    } else if (indexOfBytes(bytes, ENCRYPTION) !== -1) {
      // encryption.xml comprimido não deixa ver o algoritmo; se aparecer só ofuscação de fonte, não avisa.
      const onlyFonts = FONT_OBFUSCATION.some((n) => indexOfBytes(bytes, n) !== -1);
      if (!onlyFonts) warnings.push("maybe-drm");
    }
  }
  return { ok: true, kind, warnings };
}
