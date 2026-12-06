import { test } from "node:test";
import assert from "node:assert/strict";
import { inspectBook, indexOfBytes, convert, converters } from "../assets/js/lib/books.js";

const enc = (s) => new TextEncoder().encode(s);
const zip = (...names) => enc("PK\u0003\u0004" + "\u0000".repeat(26) + names.join("....") + "PK\u0001\u0002");

test("aceita TXT e EPUB; recusa outros formatos", () => {
  assert.deepEqual(inspectBook("a.txt", enc("oi")), { ok: true, kind: "txt", warnings: [] });
  assert.equal(inspectBook("a.EPUB", zip("mimetype", "OEBPS/x.xhtml")).ok, true);
  for (const n of ["a.pdf", "a.mobi", "a.azw3", "a.docx", "semextensao"]) {
    assert.equal(inspectBook(n, enc("x")).error, "type", n);
  }
});

test("vazio, grande demais e EPUB que não é ZIP", () => {
  assert.equal(inspectBook("a.txt", new Uint8Array(0)).error, "empty");
  assert.equal(inspectBook("a.txt", new Uint8Array(16 * 1024 * 1024 + 1)).error, "too-big");
  assert.equal(inspectBook("a.txt", new Uint8Array(16 * 1024 * 1024)).ok, true);
  assert.equal(inspectBook("a.epub", enc("<html>")).error, "not-epub");
});

test("sinais de DRM no EPUB", () => {
  assert.deepEqual(inspectBook("a.epub", zip("mimetype", "META-INF/rights.xml")).warnings, ["drm"]);
  assert.deepEqual(inspectBook("a.epub", zip("META-INF/encryption.xml")).warnings, ["maybe-drm"]);
  assert.deepEqual(
    inspectBook("a.epub", zip("META-INF/encryption.xml", "http://www.idpf.org/2008/embedding")).warnings, [],
  );
});

test("busca de bytes", () => {
  assert.equal(indexOfBytes(enc("abcabcd"), enc("abcd")), 3);
  assert.equal(indexOfBytes(enc("abc"), enc("abcd")), -1);
});

test("ponto de extensão de conversão: sem conversores, o arquivo passa igual", async () => {
  const f = { name: "a.txt", bytes: enc("x") };
  assert.equal(await convert(f), f);
  converters.push(async (file) => (file.name.endsWith(".md") ? { name: "a.txt", bytes: file.bytes } : null));
  assert.equal((await convert({ name: "a.md", bytes: enc("x") })).name, "a.txt");
  converters.length = 0;
});
