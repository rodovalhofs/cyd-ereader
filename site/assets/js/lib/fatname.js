// Nomes e caminhos seguros para o microSD (FAT32) do cyd-ereader.
//
// Limites que vêm do firmware (confira se mudarem):
//   - diag::Command::kPathMax = 160 (lib/diag/src/diag/Console.h): caminho de até 159 bytes UTF-8;
//   - diag::LineReader::kMax = 200: a linha "put <caminho> <bytes> <md5>" inteira cabe em 200 bytes;
//   - diag::Command::kPutMax = 16 MiB por arquivo;
//   - LibraryScreen::kMaxDepth = 4 níveis de coleção abaixo de /books;
//   - o FatFs do Arduino-ESP32 usa nomes longos (LFN) com API em UTF-8; a biblioteca esconde nomes que
//     começam com ".".
// Módulo puro (sem DOM): roda no navegador e no Node (node --test).

export const BOOKS_ROOT = "/books";
export const MAX_PATH_BYTES = 159;
export const LINE_MAX = 200;
export const PUT_MAX_BYTES = 16 * 1024 * 1024;
export const MAX_COLLECTION_DEPTH = 4;
export const BOOK_EXTENSIONS = [".txt", ".epub"];

const FORBIDDEN = /[\\/:*?"<>|]/g;
// eslint-disable-next-line no-control-regex
const CONTROL = /[\u0000-\u001f\u007f]/g;
const RESERVED = /^(con|prn|aux|nul|com[1-9]|lpt[1-9])$/i;

const encoder = new TextEncoder();

/** Bytes do texto em UTF-8. */
export function utf8Length(text) {
  return encoder.encode(text).length;
}

/** Corta o texto em no máximo maxBytes de UTF-8 sem partir um caractere (nem um par substituto). */
export function truncateUtf8(text, maxBytes) {
  if (maxBytes <= 0) return "";
  let out = "";
  let used = 0;
  for (const ch of text) {
    const n = utf8Length(ch);
    if (used + n > maxBytes) break;
    out += ch;
    used += n;
  }
  return out;
}

/**
 * Um componente de caminho (nome de arquivo sem extensão ou nome de coleção):
 * NFC (o macOS entrega nomes em NFD), caracteres proibidos no FAT trocados por "_", controles removidos,
 * espaços repetidos juntados, sem pontos/espaços nas pontas (o FAT descarta os do fim; os do início
 * esconderiam o item na biblioteca) e sem nomes reservados do Windows (o cartão também vai para o PC).
 */
export function sanitizeSegment(name) {
  let s = String(name ?? "").normalize("NFC");
  s = s.replace(CONTROL, " ").replace(FORBIDDEN, "_");
  s = s.replace(/\s+/g, " ");
  s = s.replace(/^[\s.]+/, "").replace(/[\s.]+$/, "");
  if (RESERVED.test(s)) s = "_" + s;
  return s;
}

/** "Livro.Final.TXT" -> ["Livro.Final", ".txt"] (extensão em minúsculas; "" se não houver). */
export function splitExtension(fileName) {
  const name = String(fileName ?? "");
  const dot = name.lastIndexOf(".");
  if (dot <= 0 || dot === name.length - 1) return [name, ""];
  return [name.slice(0, dot), name.slice(dot).toLowerCase()];
}

/** true se a extensão é de livro aceito (TXT ou EPUB, sem diferenciar caixa). */
export function isBookFile(fileName) {
  return BOOK_EXTENSIONS.includes(splitExtension(fileName)[1]);
}

/** Nome de arquivo seguro, com a extensão em minúsculas. */
export function safeFileName(fileName) {
  const [base, ext] = splitExtension(fileName);
  const cleanExt = ext.replace(FORBIDDEN, "").replace(CONTROL, "");
  const cleanBase = sanitizeSegment(base) || "book";
  return cleanBase + cleanExt;
}

/**
 * Texto digitado pelo usuário ("Clássicos / Machado") -> ["Clássicos", "Machado"].
 * Aceita "/" ou "\" como separador; ignora partes vazias. Erro se passar de MAX_COLLECTION_DEPTH.
 */
export function parseCollection(input) {
  const parts = String(input ?? "")
    .split(/[\\/]+/)
    .map(sanitizeSegment)
    .filter((p) => p.length > 0);
  if (parts.length > MAX_COLLECTION_DEPTH) {
    throw new PathError("collection-too-deep", `at most ${MAX_COLLECTION_DEPTH} collection levels`);
  }
  return parts;
}

/**
 * Maior caminho (bytes) para um arquivo deste tamanho: o menor entre o limite do caminho (159) e o que
 * cabe na linha "put <caminho> <bytes> <md5hex>" de até LINE_MAX bytes (4 + 1 + dígitos + 1 + 32).
 */
export function maxPathBytesFor(size) {
  const digits = String(Math.max(0, Math.floor(size))).length;
  return Math.min(MAX_PATH_BYTES, LINE_MAX - (4 + 1 + digits + 1 + 32));
}

export class PathError extends Error {
  constructor(code, message) {
    super(message);
    this.name = "PathError";
    this.code = code;
  }
}

/**
 * Caminho no cartão para um arquivo local: /books[/coleção...]/<nome seguro>.
 * Se não couber, encurta o nome (nunca a extensão nem a coleção). `taken` (Set opcional) evita repetir
 * caminhos no mesmo lote: o segundo "x.txt" vira "x (2).txt".
 * Retorna { path, name, shortened }. Lança PathError se nem um nome de 1 caractere couber.
 */
export function buildRemotePath(fileName, collection, size, taken) {
  const segments = Array.isArray(collection) ? collection : parseCollection(collection);
  const dir = [BOOKS_ROOT, ...segments].join("/");
  const limit = maxPathBytesFor(size);
  const [rawBase, ext] = splitExtension(safeFileName(fileName));
  const room = limit - utf8Length(dir) - 1 - utf8Length(ext); // 1 = "/"
  if (room < 1) throw new PathError("path-too-long", "collection name too long for this file");

  let shortened = false;
  for (let n = 1; ; n += 1) {
    const suffix = n === 1 ? "" : ` (${n})`;
    let base = rawBase;
    if (utf8Length(base) + utf8Length(suffix) > room) {
      base = truncateUtf8(base, room - utf8Length(suffix)).replace(/[\s.]+$/, "");
      shortened = true;
      if (!base) throw new PathError("path-too-long", "collection name too long for this file");
    }
    const name = base + suffix + ext;
    const path = `${dir}/${name}`;
    const key = path.toLowerCase(); // o FAT não diferencia caixa
    if (!taken || !taken.has(key)) {
      if (taken) taken.add(key);
      return { path, name, shortened };
    }
  }
}
