// Conversor de quadrinhos (lib/recv/web/quadrinhos.js, issue #54). Só imagens sintéticas desenhadas aqui; o
// .cydq gerado é conferido por um leitor mínimo que segue as checagens do ComicFile.cpp.
import { test } from "node:test";
import assert from "node:assert/strict";
import { deflateRawSync } from "node:zlib";
import { suggest, pageBoxes, convert, unzip } from "../quadrinhos.js";

const WHITE = [255, 255, 255], BLACK = [0, 0, 0];

function page(w, h, rgb = WHITE) {
  const data = new Uint8ClampedArray(w * h * 4);
  for (let i = 0; i < w * h; i++) data.set([...rgb, 255], 4 * i);
  return { width: w, height: h, data };
}
function fill(img, x0, y0, x1, y1, rgb) {
  for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) img.data.set(rgb, 4 * (y * img.width + x));
  return img;
}
// Quadro: contorno preto de 3 px, fundo branco e um "desenho" cinza no meio.
function panel(img, x0, y0, x1, y1) {
  fill(img, x0, y0, x1, y1, BLACK);
  fill(img, x0 + 3, y0 + 3, x1 - 3, y1 - 3, WHITE);
  const cx = (x0 + x1) >> 1, cy = (y0 + y1) >> 1;
  return fill(img, cx - 40, cy - 30, cx + 40, cy + 30, [90, 90, 90]);
}
// Página 1200x1600: dois quadros em cima (A à esquerda, B à direita) e um largo (C) embaixo, calhas de 20 px,
// e o número da página (mancha pequena na margem, que não é quadro).
const A = [40, 40, 590, 600], B = [610, 40, 1160, 600], C = [40, 620, 1160, 1560];
const threePanels = () => [A, B, C].reduce((img, q) => panel(img, ...q), fill(page(1200, 1600), 590, 1570, 610, 1590, BLACK));

const inside = (b, q) => b[0] >= q[0] && b[1] >= q[1] && b[2] <= q[2] && b[3] <= q[3];

// "Texto": linhas de letras vazadas 14x24 (contorno de 3 px) num balão branco, 10 px entre letras, 12 entre linhas.
function text(img, x0, y0, lines, cols) {
  for (let l = 0; l < lines; l++)
    for (let c = 0; c < cols; c++) {
      const x = x0 + c * 24, y = y0 + l * 36;
      fill(img, x, y, x + 14, y + 24, BLACK);
      fill(img, x + 3, y + 3, x + 11, y + 21, WHITE);
    }
  return [x0, y0, x0 + cols * 24 - 10, y0 + lines * 36 - 12];
}
const covers = (b, t) => b[0] <= t[0] && b[1] <= t[1] && b[2] >= t[2] && b[3] >= t[3];
const crosses = (b, t) => !covers(b, t) && b[0] < t[2] && t[0] < b[2] && b[1] < t[3] && t[1] < b[3];

test("acha os quadros na ordem de leitura: mangá da direita para a esquerda, HQ ao contrário", () => {
  for (const [dir, first] of [["rtl", [B, A]], ["ltr", [A, B]]]) {
    // sem texto, cada quadro vai inteiro: nada a ler de perto
    assert.deepEqual(pageBoxes(threePanels(), dir), [...first, C], dir);
  }
});

test("quadro com texto: partes legíveis, cortadas entre os balões, no sentido da leitura", () => {
  for (const dir of ["rtl", "ltr"]) {
    const img = threePanels(), t1 = text(img, 80, 700, 4, 8), t2 = text(img, 700, 1000, 6, 9), t3 = text(img, 300, 1350, 3, 7);
    const c = pageBoxes(img, dir).filter((b) => inside(b, C));
    assert.ok(c.length >= 2, dir + ": letra de 24 px numa página de 1200 não cabe legível com o quadro inteiro");
    for (const t of [t1, t2, t3]) {
      assert.ok(c.some((b) => covers(b, t)), dir + ": cada balão aparece inteiro em algum pedaço");
      assert.ok(!c.some((b) => crosses(b, t)), dir + ": nenhum corte atravessa um balão");
    }
    for (const b of c) assert.ok(Math.min(320 / (b[2] - b[0]), 240 / (b[3] - b[1])) * 24 >= 10 / 1.15, dir + ": letra >= ~10 px");
    const first = c.find((b) => covers(b, t1)), second = c.find((b) => covers(b, t2));
    assert.ok(c.indexOf(first) < c.indexOf(second), dir + ": de cima para baixo");
  }
});

test("texto fora de todos os quadros (legenda no branco) vira um pedaço próprio", () => {
  const img = threePanels(), t = text(img, 400, 1562, 1, 6);
  assert.ok(pageBoxes(img, "rtl").some((b) => covers(b, t) && !inside(b, C)));
});

test("traço fino (rabicho de balão) cruzando a calha não junta os quadros", () => {
  const img = fill(threePanels(), 500, 300, 700, 303, BLACK);
  assert.deepEqual(pageBoxes(img, "ltr").slice(0, 2), [A, B]);
});

test("página de margem preta: a calha preta também separa os quadros", () => {
  const img = page(1200, 1600, BLACK);
  [A, B, C].forEach((q) => fill(img, ...q, WHITE) && fill(img, q[0] + 200, q[1] + 200, q[0] + 300, q[1] + 260, [90, 90, 90]));
  assert.deepEqual(pageBoxes(img, "ltr"), [A, B, C]);
});

test("página sem quadros nem texto vai inteira", () => {
  assert.deepEqual(pageBoxes(page(600, 800), "ltr"), [[0, 0, 600, 800]]);
});

test("manhwa: janelas da largura da tira, de cima a baixo, sobrepostas, sem cortar balão", () => {
  const img = page(400, 2000), t = text(img, 40, 560, 4, 6);
  const boxes = pageBoxes(img, "vertical");
  assert.deepEqual([boxes[0][1], boxes.at(-1)[3]], [0, 2000]);
  for (let i = 0; i < boxes.length; i++) {
    assert.deepEqual([boxes[i][0], boxes[i][2]], [0, 400]);
    assert.ok(boxes[i][3] - boxes[i][1] <= 1.15 * 300, "cabe na tela " + i);
    if (i) assert.ok(boxes[i][1] < boxes[i - 1][3] && boxes[i][1] > boxes[i - 1][1], "sobreposição " + i);
    assert.ok(boxes[i][3] <= t[1] || boxes[i][3] >= t[3], "o fim da janela não corta o balão " + i);
  }
});

test("sugestão: preto e branco é mangá, colorido é HQ, tira alta é manhwa", () => {
  const gray = fill(page(300, 400), 0, 0, 100, 100, [100, 110, 120]);
  assert.deepEqual(suggest(gray), { gray: true, direction: "rtl" });
  assert.deepEqual(suggest(fill(page(300, 400), 0, 0, 1, 1, [200, 100, 100])), { gray: false, direction: "ltr" });
  assert.deepEqual(suggest(page(300, 700)), { gray: true, direction: "vertical" });
});

// Leitor mínimo do .cydq com as checagens do ComicFile.cpp (open, tile, overview, readThumb).
function readCydq(b) {
  const dv = new DataView(b.buffer, b.byteOffset, b.byteLength), u16 = (o) => dv.getUint16(o, true);
  const u32 = (o) => dv.getUint32(o, true), fits = (pos, n) => pos + n <= b.length;
  assert.equal(String.fromCharCode(...b.subarray(0, 4)), "CYDQ");
  assert.equal(b[4], 1);
  assert.ok(b[5] <= 1 && b[6] <= 2 && b[7] === 0 && u16(18) === 0);
  assert.deepEqual([u16(8), u16(10)], [320, 240]);
  const color = b[5], scr = color ? 77312 : 38400, n = u32(12), pages = u16(16);
  const [tilesAt, pagesAt, thumbAt] = [u32(20), u32(24), u32(28)];
  assert.ok(n >= 1 && n <= 65535 && pages >= 1 && fits(tilesAt, 16 * n) && fits(pagesAt, 4 * pages));
  const tiles = [];
  for (let i = 0; i < n; i++) {
    const o = tilesAt + 16 * i, t = { data: u32(o), page: u16(o + 4), hl: [u16(o + 8), u16(o + 10), u16(o + 12), u16(o + 14)] };
    assert.equal(u16(o + 6), 0);
    assert.ok(fits(t.data, scr) && t.page < pages, "pedaço " + i);
    assert.ok(t.hl[2] >= 1 && t.hl[3] >= 1 && t.hl[0] + t.hl[2] <= 320 && t.hl[1] + t.hl[3] <= 240, "realce " + i);
    tiles.push(t);
  }
  const overviews = [];
  for (let p = 0; p < pages; p++) {
    overviews.push(u32(pagesAt + 4 * p));
    assert.ok(fits(overviews[p], scr));
  }
  assert.equal(String.fromCharCode(...b.subarray(thumbAt, thumbAt + 4)), "T565");
  const thumb = { w: u16(thumbAt + 4), h: u16(thumbAt + 6), px: thumbAt + 8 };
  assert.ok(thumb.w <= 26 && thumb.h <= 34 && fits(thumb.px, thumb.w * thumb.h * 2));
  return { color, dir: b[6], scr, tiles, overviews, thumb, thumbAt };
}
const bytes = async (blob) => new Uint8Array(await blob.arrayBuffer());

test("cabeçalho, tabelas e telas seguem o formato byte a byte", async () => {
  const done = [];
  const blob = await convert([() => page(201, 240), async () => page(201, 240)], { direction: "rtl", gray: true },
    (d, t) => done.push([d, t]));
  const b = await bytes(blob), dv = new DataView(b.buffer);
  assert.deepEqual(done, [[1, 2], [2, 2]]);
  // 2 páginas sem quadros nem texto = 1 pedaço cada; miniatura 26x31 (a página encaixada em 26x34)
  assert.deepEqual([...b.subarray(0, 8)], [67, 89, 68, 81, 1, 0, 0, 0]);
  assert.deepEqual([dv.getUint32(12, true), dv.getUint16(16, true), dv.getUint32(20, true), dv.getUint32(24, true),
    dv.getUint32(28, true)], [2, 2, 32, 64, 72]);
  const f = readCydq(b);
  assert.deepEqual([f.thumb.w, f.thumb.h], [26, 31]);
  const dataAt = 72 + 8 + 26 * 31 * 2;
  assert.equal(b.length, dataAt + 4 * 38400);
  // as 4 telas (2 pedaços + 2 páginas) ocupam todo o resto do arquivo, sem se sobrepor
  const at = [...f.tiles.map((t) => t.data), ...f.overviews].sort((x, y) => x - y);
  assert.deepEqual(at, [0, 1, 2, 3].map((i) => dataAt + i * 38400));
  assert.deepEqual(f.tiles.map((t) => t.page), [0, 1]);
});

test("gray4: nibble alto é o pixel da esquerda; nível 15 = branco, fundo = nível 1", async () => {
  // página 201x240 encaixada sem escala, centrada em x = 59: o par (58, 59) é fundo + branco
  const b = await bytes(await convert([() => page(201, 240)], { direction: "ltr", gray: true }));
  const ov = readCydq(b).overviews[0];
  assert.deepEqual([b[ov], b[ov + 29], b[ov + 30], b[ov + 129], b[ov + 130]], [0x11, 0x1f, 0xff, 0xff, 0x11]);
});

test("pal8: paleta RGB565 little-endian, índice por pixel; miniatura big-endian", async () => {
  const b = await bytes(await convert([() => page(201, 240, [255, 0, 0])], { direction: "ltr", gray: false }));
  const f = readCydq(b), ov = f.overviews[0], color = (x) => [...b.subarray(ov + 2 * b[ov + 512 + x], ov + 2 * b[ov + 512 + x] + 2)];
  assert.equal(f.color, 1);
  assert.deepEqual(color(59), [0x00, 0xf8]); // vermelho 0xF800
  assert.deepEqual(color(58), [0x82, 0x10]); // fundo (16, 16, 18) = 0x1082
  assert.deepEqual([...b.subarray(f.thumb.px, f.thumb.px + 4)], [0xf8, 0x00, 0xf8, 0x00]);
});

test("ida e volta: realces no lugar do pedaço na página inteira e tudo dentro dos limites", async () => {
  const f = readCydq(await bytes(await convert([threePanels, () => page(600, 800)], { direction: "rtl", gray: true })));
  assert.equal(f.tiles.length, 3 + 1);
  // página 1200x1600 na tela: escala 0,15, x a partir de 70; B = [610, 40, 1160, 600]
  assert.deepEqual(f.tiles[0].hl, [162, 6, 83, 84]);
  const strip = readCydq(await bytes(await convert([() => page(400, 2000, [30, 120, 200])], { direction: "vertical", gray: false })));
  assert.equal(strip.dir, 2);
  assert.equal(strip.tiles.length, 8);
  assert.ok(strip.tiles.every((t, i) => !i || t.hl[1] < strip.tiles[i - 1].hl[1] + strip.tiles[i - 1].hl[3]));
});

function makeZip(files) {
  const local = [], central = [];
  let off = 0;
  for (const [name, text, method] of files) {
    const n = Buffer.from(name), data = Buffer.from(text), body = method ? deflateRawSync(data) : data;
    const lh = Buffer.alloc(30), ch = Buffer.alloc(46);
    lh.writeUInt32LE(0x04034b50, 0); lh.writeUInt16LE(method, 8); lh.writeUInt32LE(body.length, 18);
    lh.writeUInt32LE(data.length, 22); lh.writeUInt16LE(n.length, 26);
    ch.writeUInt32LE(0x02014b50, 0); ch.writeUInt16LE(method, 10); ch.writeUInt32LE(body.length, 20);
    ch.writeUInt32LE(data.length, 24); ch.writeUInt16LE(n.length, 28); ch.writeUInt32LE(off, 42);
    local.push(lh, n, body);
    central.push(ch, n);
    off += 30 + n.length + body.length;
  }
  const cd = Buffer.concat(central), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(files.length, 8); end.writeUInt16LE(files.length, 10);
  end.writeUInt32LE(cd.length, 12); end.writeUInt32LE(off, 16);
  return new Uint8Array(Buffer.concat([...local, cd, end]));
}

test("CBZ: só imagens, em ordem natural, guardadas ou comprimidas", async () => {
  const z = makeZip([["p10.png", "dez", 0], ["p2.jpg", "dois dois dois dois", 8], ["__MACOSX/._p2.jpg", "x", 0],
    [".capa.png", "x", 0], ["notas.txt", "x", 0], ["cap/p1.webp", "um", 8]]);
  const list = unzip(z);
  assert.deepEqual(list.map((e) => e.name), ["cap/p1.webp", "p2.jpg", "p10.png"]);
  const text = await Promise.all(list.map(async (e) => Buffer.from(await e.read()).toString()));
  assert.deepEqual(text, ["um", "dois dois dois dois", "dez"]);
});

test("CBR, PDF e arquivo que não é ZIP dão erro com o motivo", () => {
  const enc = (s) => new TextEncoder().encode(s + " ".repeat(40));
  assert.throws(() => unzip(enc("Rar!\x1a\x07")), /CBR \(RAR\)/);
  assert.throws(() => unzip(enc("%PDF-1.7")), /PDF/);
  assert.throws(() => unzip(enc("qualquer coisa")), /CBZ\/ZIP/);
});
