import { test } from "node:test";
import assert from "node:assert/strict";
import {
  sanitizeSegment, safeFileName, splitExtension, isBookFile, parseCollection, buildRemotePath,
  maxPathBytesFor, truncateUtf8, utf8Length, PathError, MAX_PATH_BYTES,
} from "../assets/js/lib/fatname.js";

test("troca os caracteres proibidos no FAT32 por _", () => {
  assert.equal(sanitizeSegment('a\\b/c:d*e?f"g<h>i|j'), "a_b_c_d_e_f_g_h_i_j");
});

test("remove controles, junta espaços e limpa pontos/espaços nas pontas", () => {
  assert.equal(sanitizeSegment("  ..Meu\tlivro\n  bom...  "), "Meu livro bom");
  assert.equal(sanitizeSegment("...."), "");
});

test("normaliza para NFC (nomes do macOS chegam em NFD)", () => {
  const nfd = "Coração"; // "Coração" decomposto
  assert.equal(sanitizeSegment(nfd), "Coração");
  assert.equal(utf8Length(sanitizeSegment(nfd)), utf8Length("Coração"));
});

test("evita nomes reservados do Windows", () => {
  assert.equal(sanitizeSegment("CON"), "_CON");
  assert.equal(sanitizeSegment("lpt1"), "_lpt1");
  assert.equal(sanitizeSegment("console"), "console");
});

test("extensão em minúsculas e só TXT/EPUB são livros", () => {
  assert.deepEqual(splitExtension("Dom.Casmurro.TXT"), ["Dom.Casmurro", ".txt"]);
  assert.deepEqual(splitExtension(".hidden"), [".hidden", ""]);
  assert.equal(safeFileName("Livro?.EPUB"), "Livro_.epub");
  assert.equal(safeFileName("???.txt"), "___.txt");
  assert.equal(safeFileName("  .txt"), "book.txt");
  assert.ok(isBookFile("a.TXT"));
  assert.ok(isBookFile("a.epub"));
  assert.ok(!isBookFile("a.pdf"));
  assert.ok(!isBookFile("a.mobi"));
  assert.ok(!isBookFile("txt"));
});

test("coleções: separadores / e \\, partes vazias ignoradas, no máximo 4 níveis", () => {
  assert.deepEqual(parseCollection(" Clássicos / Machado\\Contos "), ["Clássicos", "Machado", "Contos"]);
  assert.deepEqual(parseCollection(""), []);
  assert.deepEqual(parseCollection("a/../b"), ["a", "b"]); // ".." vira vazio: nada sai de /books
  assert.throws(() => parseCollection("a/b/c/d/e"), (e) => e instanceof PathError && e.code === "collection-too-deep");
});

test("caminho final em /books, com coleção", () => {
  const r = buildRemotePath("Dom Casmurro.txt", "Clássicos", 1000);
  assert.equal(r.path, "/books/Clássicos/Dom Casmurro.txt");
  assert.equal(r.shortened, false);
  assert.equal(buildRemotePath("x.txt", "", 10).path, "/books/x.txt");
});

test("limite de bytes: 159 no caminho e a linha put inteira em 200", () => {
  assert.equal(maxPathBytesFor(1), MAX_PATH_BYTES); // 200 - 38 - 1 = 161 -> 159
  assert.equal(maxPathBytesFor(16 * 1024 * 1024), 154); // 8 dígitos
  const long = "ç".repeat(200) + ".epub";
  for (const size of [5, 123456, 16777216]) {
    const r = buildRemotePath(long, "Coleção", size);
    assert.ok(utf8Length(r.path) <= maxPathBytesFor(size), `${utf8Length(r.path)} bytes`);
    assert.ok(r.path.endsWith(".epub"));
    assert.ok(r.shortened);
    const line = `put ${r.path} ${size} ${"0".repeat(32)}`;
    assert.ok(utf8Length(line) <= 200);
  }
});

test("encurtar não parte caracteres multibyte nem pares substitutos", () => {
  assert.equal(truncateUtf8("aç😀b", 3), "aç");
  assert.equal(truncateUtf8("aç😀b", 6), "aç");
  assert.equal(truncateUtf8("aç😀b", 7), "aç😀");
  const r = buildRemotePath("😀".repeat(80) + ".txt", "", 10);
  assert.ok(!r.name.includes("�"));
  assert.equal([...r.name.replace(".txt", "")].every((c) => c === "😀"), true);
});

test("nomes repetidos no mesmo lote ganham (2), (3), sem diferenciar caixa", () => {
  const taken = new Set();
  assert.equal(buildRemotePath("Livro.txt", "", 1, taken).name, "Livro.txt");
  assert.equal(buildRemotePath("livro.TXT", "", 1, taken).name, "livro (2).txt");
  assert.equal(buildRemotePath("Livro.txt", "", 1, taken).name, "Livro (3).txt");
});

test("coleção longa demais para o arquivo", () => {
  const huge = ["a".repeat(60), "b".repeat(60), "c".repeat(30)];
  assert.throws(() => buildRemotePath("x.epub", huge, 16777216), (e) => e.code === "path-too-long");
});
