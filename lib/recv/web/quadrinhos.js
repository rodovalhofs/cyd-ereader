// Conversor de quadrinhos para o .cydq (issue #54), no navegador do celular: CBZ/ZIP ou imagens soltas viram telas
// 320x240 prontas (formato em lib/comic/src/comic/ComicFile.h). Núcleo puro sobre imagens RGBA {width, height,
// data} (testado no Node); só decodeImage depende do navegador. Mesmo algoritmo do protótipo em Python:
// quadros pelas calhas claras ligadas à borda, pedaços com sobreposição desviando da tinta, realce do traço.

const W = 320, H = 240, OVER = 0.12, BG = [16, 16, 18];
const DIRS = { rtl: 0, ltr: 1, vertical: 2 };

// Cinza como o "L" do Pillow (ITU-R 601-2, ponto fixo).
const lum = (r, g, b) => (r * 19595 + g * 38470 + b * 7471 + 0x8000) >> 16;

function luma(img) {
  const s = img.data, n = img.width * img.height, g = new Uint8Array(n);
  for (let i = 0; i < n; i++) g[i] = lum(s[4 * i], s[4 * i + 1], s[4 * i + 2]);
  return g;
}

/** Sugestão para a interface: cinza (16 tons) ou cor (paleta) e o sentido provável. Quem chama decide. */
export function suggest(img) {
  const s = img.data;
  let spread = 0;
  for (let i = 0; i < s.length && spread < 24; i += 4)
    spread = Math.max(spread, Math.max(s[i], s[i + 1], s[i + 2]) - Math.min(s[i], s[i + 1], s[i + 2]));
  const gray = spread < 24;
  return { gray, direction: img.height > 2.2 * img.width ? "vertical" : gray ? "rtl" : "ltr" };
}

// Erosão (all) ou dilatação binária por um quadrado k x k, separável; fora da imagem não conta (como o OpenCV).
function morph(src, w, h, k, all) {
  const r = k >> 1, out = src.slice(), acc = new Int32Array(Math.max(w, h) + 1);
  for (const [len, lines, step, stride] of [[w, h, 1, w], [h, w, w, 1]]) {
    const a = out.slice();
    for (let l = 0; l < lines; l++) {
      const base = l * stride;
      for (let i = 0; i < len; i++) acc[i + 1] = acc[i] + a[base + i * step];
      for (let i = 0; i < len; i++) {
        const lo = Math.max(0, i - r), hi = Math.min(len - 1, i + r), ones = acc[hi + 1] - acc[lo];
        out[base + i * step] = all ? +(ones === hi - lo + 1) : +(ones > 0);
      }
    }
  }
  return out;
}

// Quadros = o que NÃO é calha. Calha = área clara (> 235) ligada à borda da página; a abertura morfológica apaga
// traços finos (rabicho de balão) que cruzam a calha. Devolve [x0, y0, x1, y1] na ordem de leitura.
function panels(g, w, h, rtl) {
  const n = w * h, rest = new Uint8Array(n).fill(1), stack = new Int32Array(n);
  let sp = 0;
  const gut = (i) => { if (rest[i] && g[i] > 235) { rest[i] = 0; stack[sp++] = i; } };
  for (let x = 0; x < w; x++) { gut(x); gut(n - w + x); }
  for (let y = 0; y < h; y++) { gut(y * w); gut(y * w + w - 1); }
  while (sp) {
    const i = stack[--sp], x = i % w;
    if (x > 0) gut(i - 1);
    if (x < w - 1) gut(i + 1);
    if (i >= w) gut(i - w);
    if (i < n - w) gut(i + w);
  }
  const k = Math.max(9, Math.floor(w / 90)) | 1, m = morph(morph(rest, w, h, k, true), w, h, k, false);
  let boxes = [];
  for (let s = 0; s < n; s++) {
    if (m[s] !== 1) continue;
    let area = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;
    const add = (j) => { if (m[j] === 1) { m[j] = 2; stack[sp++] = j; } };
    add(s);
    while (sp) {
      const i = stack[--sp], x = i % w, y = (i - x) / w;
      area++;
      x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y);
      if (x > 0) add(i - 1);
      if (x < w - 1) add(i + 1);
      if (i >= w) add(i - w);
      if (i < n - w) add(i + w);
    }
    if (area > 0.01 * n) boxes.push([x0, y0, x1 + 1, y1 + 1]);
  }
  const area = (c) => (c[2] - c[0]) * (c[3] - c[1]);
  const inter = (a, b) => Math.max(0, Math.min(a[2], b[2]) - Math.max(a[0], b[0])) *
    Math.max(0, Math.min(a[3], b[3]) - Math.max(a[1], b[1]));
  // balão que vaza do quadro vira um pedaço solto: some se estiver em boa parte dentro de um quadro maior
  boxes = boxes.filter((c) => !boxes.some((o) => area(o) > area(c) && inter(c, o) > 0.4 * area(c)));
  // faixas de cima para baixo (sobreposição vertical > metade); dentro da faixa, pelo sentido
  const bands = [];
  for (const c of boxes.sort((a, b) => a[1] - b[1])) {
    const f = bands.find((f) =>
      Math.min(c[3], Math.max(...f.map((q) => q[3]))) - Math.max(c[1], Math.min(...f.map((q) => q[1]))) >
      0.5 * (c[3] - c[1]));
    if (f) f.push(c); else bands.push([c]);
  }
  return bands.flatMap((f) => f.sort((a, b) => (rtl ? b[0] - a[0] : a[0] - b[0])));
}

// Perto de 'ideal' (± folga), a posição cujo perfil tem menos tinta: o corte desvia de balão e texto.
function cleanCut(prof, ideal, slack) {
  const a = Math.max(1, Math.trunc(ideal - slack)), b = Math.min(prof.length - 1, Math.trunc(ideal + slack));
  if (b <= a) return ideal;
  let m = a;
  for (let i = a + 1; i <= b; i++) if (prof[i] < prof[m]) m = i;
  return m;
}

// Fatia o quadro q em nx x ny pedaços (até 4 x 4) com sobreposição, o menor número com escala >= sMin.
function pieces(q, g, w, rtl, sMin) {
  const [x0, y0, x1, y1] = q, qw = x1 - x0, qh = y1 - y0;
  let best;
  for (let nx = 1; nx <= 4; nx++)
    for (let ny = 1; ny <= 4; ny++) {
      const pw = qw / (nx - (nx - 1) * OVER), ph = qh / (ny - (ny - 1) * OVER), s = Math.min(W / pw, H / ph);
      if (s >= sMin || nx * ny === 16) {
        if (!best || nx * ny < best.nx * best.ny || (nx * ny === best.nx * best.ny && s > best.s))
          best = { nx, ny, pw, ph, s };
        break;
      }
    }
  const { nx, ny, pw, ph } = best, cols = new Int32Array(qw), rows = new Int32Array(qh);
  if (nx * ny > 1)
    for (let y = 0; y < qh; y++)
      for (let x = 0; x < qw; x++) if (g[(y0 + y) * w + x0 + x] < 110) { cols[x]++; rows[y]++; }
  const xs = [], ys = [];
  for (let i = 0; i < nx; i++) xs.push(i && cleanCut(cols, Math.round(i * pw * (1 - OVER)), (pw * OVER) / 2));
  for (let j = 0; j < ny; j++) ys.push(j && cleanCut(rows, Math.round(j * ph * (1 - OVER)), (ph * OVER) / 2));
  const end = (v, i, n, p, len) =>
    i === n - 1 ? len : Math.min(len, Math.max(v[i] + Math.round(p), v[i + 1] + Math.round(p * OVER)));
  const out = [];
  for (let j = 0; j < ny; j++) {
    const line = xs.map((px, i) => [x0 + px, y0 + ys[j], x0 + end(xs, i, nx, pw, qw), y0 + end(ys, j, ny, ph, qh)]);
    out.push(...(rtl ? line.reverse() : line));
  }
  return out;
}

function boxes(g, w, h, direction) {
  if (direction === "vertical") { // tira: largura da tela, janelas com 12% de sobreposição
    const k = W / w, alt = Math.round(h * k), step = Math.round(H * (1 - OVER)), ys = [];
    for (let y = 0; y < Math.max(1, alt - H); y += step) ys.push(y);
    ys.push(Math.max(0, alt - H));
    return [...new Set(ys)].map((y) => [0, Math.round(y / k), w, Math.round(Math.min(alt, y + H) / k)]);
  }
  const rtl = direction === "rtl", sMin = 2 * Math.min(240 / w, 320 / h); // ~2x a página inteira
  const out = panels(g, w, h, rtl).flatMap((q) => pieces(q, g, w, rtl, sMin));
  // nenhum quadro achado: a página em duas metades
  return out.length ? out : [[0, 0, w, (h >> 1) + (h >> 4)], [0, (h >> 1) - (h >> 4), w, h]];
}

/** Pedaços da página [x0, y0, x1, y1] na ordem de leitura; direction: "rtl" | "ltr" | "vertical". */
export const pageBoxes = (img, direction) => boxes(luma(img), img.width, img.height, direction);

// Reamostragem separável Lanczos 3 (como o LANCZOS do Pillow): a região box de im para ow x oh.
const sinc = (x) => (x ? Math.sin(Math.PI * x) / (Math.PI * x) : 1);
function taps(n, m) {
  const s = n / m, f = Math.max(s, 1), out = [];
  for (let o = 0; o < m; o++) {
    const c = (o + 0.5) * s, lo = Math.max(0, Math.floor(c - 3 * f + 0.5)), hi = Math.min(n, Math.floor(c + 3 * f + 0.5));
    const k = [];
    for (let i = lo; i < hi; i++) { const x = (i - c + 0.5) / f; k.push(Math.abs(x) < 3 ? sinc(x) * sinc(x / 3) : 0); }
    const sum = k.reduce((a, b) => a + b, 0);
    out.push([lo, k.map((v) => v / sum)]);
  }
  return out;
}

function resize(im, [x0, y0, x1, y1], ow, oh) {
  const { w, c, d } = im, bh = y1 - y0, hx = taps(x1 - x0, ow), vy = taps(bh, oh), row = ow * c;
  const t = new Float32Array(bh * row), o = new Uint8ClampedArray(oh * row);
  for (let y = 0; y < bh; y++)
    for (let x = 0; x < ow; x++) {
      const [lo, k] = hx[x], src = ((y0 + y) * w + x0 + lo) * c, dst = y * row + x * c;
      for (let ch = 0; ch < c; ch++) {
        let s = 0;
        for (let i = 0; i < k.length; i++) s += k[i] * d[src + i * c + ch];
        t[dst + ch] = s;
      }
    }
  for (let y = 0; y < oh; y++) {
    const [lo, k] = vy[y];
    for (let x = 0; x < row; x++) {
      let s = 0;
      for (let i = 0; i < k.length; i++) s += k[i] * t[(lo + i) * row + x];
      o[y * row + x] = s;
    }
  }
  return o;
}

// Realce do traço: autocontraste por canal (corta 0,5% de cada ponta) + máscara de nitidez (raio 1, 80%, limiar 2).
const GAUSS = [0.0545, 0.2442, 0.4026, 0.2442, 0.0545];
function enhance(d, w, h, c) {
  const cut = Math.floor(w * h * 0.005);
  for (let ch = 0; ch < c; ch++) {
    const hist = new Uint32Array(256);
    for (let i = ch; i < d.length; i += c) hist[d[i]]++;
    let lo = 0, hi = 255;
    for (let s = hist[0]; s <= cut && lo < 255; ) s += hist[++lo];
    for (let s = hist[255]; s <= cut && hi > 0; ) s += hist[--hi];
    if (hi <= lo) continue;
    const lut = new Uint8ClampedArray(256), sc = 255 / (hi - lo);
    for (let v = 0; v < 256; v++) lut[v] = Math.trunc(v * sc - lo * sc);
    for (let i = ch; i < d.length; i += c) d[i] = lut[d[i]];
  }
  const a = new Float32Array(d.length), b = new Float32Array(d.length);
  for (const [src, dst, step, max, at] of [[d, a, c, w, (i) => (i / c | 0) % w], [a, b, w * c, h, (i) => (i / c / w) | 0]])
    for (let i = 0; i < d.length; i++) {
      const p = at(i);
      let s = 0;
      for (let t = -2; t <= 2; t++) s += GAUSS[t + 2] * src[i + (Math.min(max - 1, Math.max(0, p + t)) - p) * step];
      dst[i] = s;
    }
  for (let i = 0; i < d.length; i++) {
    const diff = d[i] - Math.round(b[i]);
    if (Math.abs(diff) >= 2) d[i] = d[i] + diff * 0.8;
  }
}

// A região box da página encaixada na tela (o maior tamanho que cabe), realçada e centrada no fundo escuro.
function place(im, box) {
  const bw = box[2] - box[0], bh = box[3] - box[1], k = Math.min(W / bw, H / bh), c = im.c;
  const ow = Math.max(1, Math.round(bw * k)), oh = Math.max(1, Math.round(bh * k)), ox = (W - ow) >> 1, oy = (H - oh) >> 1;
  const r = resize(im, box, ow, oh), out = new Uint8Array(W * H * c);
  enhance(r, ow, oh, c);
  for (let i = 0; i < out.length; i++) out[i] = c === 1 ? lum(...BG) : BG[i % 3];
  for (let y = 0; y < oh; y++) out.set(r.subarray(y * ow * c, (y + 1) * ow * c), ((oy + y) * W + ox) * c);
  return { d: out, k, ox, oy };
}

const rgb565 = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);

// gray4: 2 px por byte, nibble alto = pixel da esquerda, nível = round(v * 15 / 255).
function gray4(d) {
  const o = new Uint8Array((W * H) / 2), q = (v) => ((v * 15 + 127) / 255) | 0;
  for (let i = 0; i < o.length; i++) o[i] = (q(d[2 * i]) << 4) | q(d[2 * i + 1]);
  return o;
}

// pal8: paleta de 256 RGB565 (LE) por corte mediano sobre as cores já em RGB565, + 1 índice por pixel.
function pal8(d) {
  const n = W * H, out = new Uint8Array(512 + n), key = new Uint16Array(n), hist = new Uint32Array(65536);
  for (let i = 0; i < n; i++) hist[(key[i] = rgb565(d[3 * i], d[3 * i + 1], d[3 * i + 2]))]++;
  const ch = [(k) => (k >> 11) << 3, (k) => ((k >> 5) & 63) << 2, (k) => (k & 31) << 3];
  const all = [];
  for (let k = 0; k < 65536; k++) if (hist[k]) all.push(k);
  const sum = (cs) => cs.reduce((a, k) => a + hist[k], 0), boxes = [{ cs: all, n: n }];
  while (boxes.length < 256) { // divide a caixa com mais pixels no canal de maior amplitude, na mediana
    let b = null;
    for (const x of boxes) if (x.cs.length > 1 && (!b || x.n > b.n)) b = x;
    if (!b) break;
    const span = ch.map((f) => b.cs.reduce((a, k) => Math.max(a, f(k)), 0) - b.cs.reduce((a, k) => Math.min(a, f(k)), 255));
    const f = ch[span.indexOf(Math.max(...span))];
    b.cs.sort((p, q) => f(p) - f(q));
    let m = 0;
    for (let acc = 0; m < b.cs.length - 2 && (acc += hist[b.cs[m]]) < b.n / 2; ) m++;
    const rest = b.cs.splice(m + 1);
    boxes.push({ cs: rest, n: sum(rest) });
    b.n -= boxes[boxes.length - 1].n;
  }
  const idx = new Uint8Array(65536);
  boxes.forEach((b, i) => {
    const m = [0, 1, 2].map((j) => Math.round(b.cs.reduce((a, k) => a + ch[j](k) * hist[k], 0) / b.n));
    const v = rgb565(...m);
    out[2 * i] = v & 255; out[2 * i + 1] = v >> 8;
    for (const k of b.cs) idx[k] = i;
  });
  for (let i = 0; i < n; i++) out[512 + i] = idx[key[i]];
  return out;
}

// Miniatura da capa no formato do thumb.565: "T565" + largura, altura (LE) + pixels RGB565 big-endian (painel).
function thumb(im) {
  const k = Math.min(26 / im.w, 34 / im.h), tw = Math.max(1, Math.round(im.w * k)), th = Math.max(1, Math.round(im.h * k));
  const r = resize(im, [0, 0, im.w, im.h], tw, th), out = new Uint8Array(8 + tw * th * 2), dv = new DataView(out.buffer);
  out.set([84, 53, 54, 53]);
  dv.setUint16(4, tw, true); dv.setUint16(6, th, true);
  for (let i = 0; i < tw * th; i++) {
    const p = r.subarray(i * im.c, i * im.c + im.c);
    dv.setUint16(8 + 2 * i, im.c === 1 ? rgb565(p[0], p[0], p[0]) : rgb565(p[0], p[1], p[2]));
  }
  return out;
}

/**
 * Converte as páginas (lista de funções que devolvem, ou prometem, a imagem RGBA da página, na ordem) num Blob
 * .cydq. gray: 16 tons (gray4) ou paleta (pal8); direction: "rtl" | "ltr" | "vertical". Uma página decodificada
 * por vez: na memória ficam só as telas prontas. progress(feitas, total) depois de cada página.
 */
export async function convert(pages, { direction, gray }, progress) {
  if (!(direction in DIRS)) throw new Error("sentido inválido: " + direction);
  if (!pages.length || pages.length > 65535) throw new Error("o quadrinho precisa ter de 1 a 65.535 páginas");
  const encode = gray ? gray4 : pal8, scr = gray ? 38400 : 77312, tiles = [], pageAt = [], parts = [];
  let th, pos = 0;
  for (let p = 0; p < pages.length; p++) {
    const img = await pages[p](), w = img.width, h = img.height, g = luma(img);
    let im = { w, h, c: 1, d: g };
    if (!gray) {
      const d = new Uint8Array(w * h * 3);
      for (let i = 0, s = img.data; i < w * h; i++) { d[3 * i] = s[4 * i]; d[3 * i + 1] = s[4 * i + 1]; d[3 * i + 2] = s[4 * i + 2]; }
      im = { w, h, c: 3, d };
    }
    if (!p) th = thumb(im);
    const ov = place(im, [0, 0, w, h]), screens = [];
    for (const b of boxes(g, w, h, direction)) {
      const x = Math.min(W - 1, ov.ox + Math.round(b[0] * ov.k)), y = Math.min(H - 1, ov.oy + Math.round(b[1] * ov.k));
      tiles.push([pos, p, x, y, Math.min(W - x, Math.max(1, Math.round((b[2] - b[0]) * ov.k))),
        Math.min(H - y, Math.max(1, Math.round((b[3] - b[1]) * ov.k)))]);
      screens.push(encode(place(im, b).d));
      pos += scr;
    }
    pageAt.push(pos);
    screens.push(encode(ov.d));
    pos += scr;
    parts.push(new Blob(screens)); // o navegador pode guardar o Blob fora da memória do JS
    progress?.(p + 1, pages.length);
    await new Promise((r) => setTimeout(r)); // devolve a vez à página: a barra anda e nada trava
  }
  if (tiles.length > 65535) throw new Error("pedaços demais (máx. 65.535): divida o volume");
  const tilesAt = 32, pagesAt = tilesAt + 16 * tiles.length, thumbAt = pagesAt + 4 * pageAt.length;
  const base = thumbAt + th.length, head = new Uint8Array(thumbAt), dv = new DataView(head.buffer);
  head.set([67, 89, 68, 81, 1, gray ? 0 : 1, DIRS[direction]]);
  dv.setUint16(8, W, true); dv.setUint16(10, H, true); dv.setUint32(12, tiles.length, true);
  dv.setUint16(16, pageAt.length, true); dv.setUint32(20, tilesAt, true); dv.setUint32(24, pagesAt, true);
  dv.setUint32(28, thumbAt, true);
  tiles.forEach(([at, p, x, y, w, h], i) => {
    const o = tilesAt + 16 * i;
    dv.setUint32(o, base + at, true); dv.setUint16(o + 4, p, true);
    [x, y, w, h].forEach((v, j) => dv.setUint16(o + 8 + 2 * j, v, true));
  });
  pageAt.forEach((at, i) => dv.setUint32(pagesAt + 4 * i, base + at, true));
  return new Blob([head, th, ...parts]);
}

const ZIP_ERR = "não é um CBZ/ZIP válido";
/**
 * Entradas de imagem de um CBZ/ZIP (bytes: Uint8Array), em ordem natural do nome: [{name, read()}], read()
 * descomprime sob demanda. Ignora __MACOSX e arquivos ocultos. CBR (RAR) e PDF dão erro com o motivo.
 */
export function unzip(bytes) {
  const tag = String.fromCharCode(...bytes.subarray(0, 4));
  if (tag.startsWith("Rar!")) throw new Error("CBR (RAR) não é suportado: converta para CBZ (ZIP) antes");
  if (tag === "%PDF") throw new Error("PDF não é suportado aqui: use o conversor do site");
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), len = bytes.length;
  let e = len - 22;
  while (e >= Math.max(0, len - 65557) && dv.getUint32(e, true) !== 0x06054b50) e--;
  if (e < Math.max(0, len - 65557)) throw new Error(ZIP_ERR);
  const list = [], td = new TextDecoder();
  for (let i = 0, at = dv.getUint32(e + 16, true); i < dv.getUint16(e + 10, true); i++) {
    if (at + 46 > len || dv.getUint32(at, true) !== 0x02014b50) throw new Error(ZIP_ERR);
    const method = dv.getUint16(at + 10, true), size = dv.getUint32(at + 20, true), nl = dv.getUint16(at + 28, true);
    const local = dv.getUint32(at + 42, true), name = td.decode(bytes.subarray(at + 46, at + 46 + nl));
    at += 46 + nl + dv.getUint16(at + 30, true) + dv.getUint16(at + 32, true);
    if (!/\.(jpe?g|png|webp|gif)$/i.test(name) || /(^|\/)(__MACOSX\/|\.)/.test(name)) continue;
    list.push({
      name,
      async read() {
        if (local + 30 > len || dv.getUint32(local, true) !== 0x04034b50) throw new Error(ZIP_ERR);
        const from = local + 30 + dv.getUint16(local + 26, true) + dv.getUint16(local + 28, true);
        if (from + size > len) throw new Error(ZIP_ERR);
        const raw = bytes.subarray(from, from + size);
        if (method === 0) return raw;
        if (method !== 8) throw new Error(name + ": compressão não suportada (" + method + ")");
        const s = new Blob([raw]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
        return new Uint8Array(await new Response(s).arrayBuffer());
      },
    });
  }
  const cmp = new Intl.Collator(undefined, { numeric: true, sensitivity: "base" }).compare;
  return list.sort((a, b) => cmp(a.name, b.name));
}

/** Navegador: decodifica JPEG/PNG/WebP/GIF (Blob ou bytes) para RGBA {width, height, data}. */
export async function decodeImage(src) {
  const bmp = await createImageBitmap(src instanceof Blob ? src : new Blob([src]));
  const cv = new OffscreenCanvas(bmp.width, bmp.height), cx = cv.getContext("2d");
  cx.drawImage(bmp, 0, 0);
  bmp.close();
  return cx.getImageData(0, 0, cv.width, cv.height);
}
