import { test } from "node:test";
import assert from "node:assert/strict";
import { createHash, randomBytes } from "node:crypto";
import { md5Hex, Md5 } from "../assets/js/lib/md5.js";

const ref = (b) => createHash("md5").update(b).digest("hex");

test("vetores do RFC 1321", () => {
  const enc = new TextEncoder();
  assert.equal(md5Hex(enc.encode("")), "d41d8cd98f00b204e9800998ecf8427e");
  assert.equal(md5Hex(enc.encode("abc")), "900150983cd24fb0d6963f7d28e17f72");
  assert.equal(md5Hex(enc.encode("message digest")), "f96b697d7cb7938d525a2f31aaf161d0");
});

test("bate com o node:crypto nos tamanhos de borda do bloco", () => {
  for (const n of [1, 55, 56, 57, 63, 64, 65, 119, 120, 128, 2048, 100003]) {
    const b = randomBytes(n);
    assert.equal(md5Hex(new Uint8Array(b)), ref(b), `n=${n}`);
  }
});

test("incremental em pedaços irregulares", () => {
  const b = new Uint8Array(randomBytes(50000));
  const h = new Md5();
  for (let i = 0; i < b.length; i += 777) h.update(b.subarray(i, i + 777));
  assert.equal(h.hex(), ref(b));
});
