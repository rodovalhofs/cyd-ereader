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
// traços finos (rabicho de balão) que cruzam a calha. Devolve [x0, y0, x1, y1] sem ordem (ver readingOrder).
function panels(g, w, h) {
  const n = w * h, rest = new Uint8Array(n).fill(1), stack = new Int32Array(n), border = [];
  for (let x = 0; x < w; x++) border.push(x, n - w + x);
  for (let y = 0; y < h; y++) border.push(y * w, y * w + w - 1);
  // página de margem preta: a calha também é o preto (< 20) ligado à borda; só se a borda for quase toda preta,
  // senão a arte escura que sangra até a borda seria comida
  const tests = [(v) => v > 235];
  if (border.filter((i) => g[i] < 20).length > 0.5 * border.length) tests.push((v) => v < 20);
  for (const ok of tests) {
    let sp = 0;
    const gut = (i) => { if (rest[i] && ok(g[i])) { rest[i] = 0; stack[sp++] = i; } };
    for (const i of border) gut(i);
    while (sp) {
      const i = stack[--sp], x = i % w;
      if (x > 0) gut(i - 1);
      if (x < w - 1) gut(i + 1);
      if (i >= w) gut(i - w);
      if (i < n - w) gut(i + w);
    }
  }
  let sp = 0;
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
  return boxes.filter((c) => !boxes.some((o) => area(o) > area(c) && inter(c, o) > 0.4 * area(c)));
}

function readingOrder(boxes, rtl) {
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

// Altura da letra na tela (px) que a leitura guiada garante: ~1,8 mm no painel de 2,8" deitado.
const LETTER = 10;

// Letras = componentes do tamanho de letra (0,8%..4% da largura), não mais largos que 1,6x a altura, não cheios:
// escuros (< 110) sobre fundo claro (média local > 175: balão) ou claros (> 160) sobre escuro (< 80: legenda
// vazada). Juntas em blocos de >= 2 letras próximas.
// Devolve os blocos [x0, y0, x1, y1] e a altura típica da letra (mediana; sem letras, 1/60 da largura).
function textBlocks(g, w, h) {
  const n = w * h, seen = new Uint8Array(n), stack = new Int32Array(n), ii = new Float64Array((w + 1) * (h + 1));
  for (let y = 0; y < h; y++)
    for (let x = 0, row = 0; x < w; x++) { row += g[y * w + x]; ii[(y + 1) * (w + 1) + x + 1] = ii[y * (w + 1) + x + 1] + row; }
  const r = Math.max(2, Math.round(0.015 * w));
  const mean = (x, y) => {
    const a = Math.max(0, x - r), b = Math.max(0, y - r), c = Math.min(w, x + r + 1), d = Math.min(h, y + r + 1);
    return (ii[d * (w + 1) + c] - ii[b * (w + 1) + c] - ii[d * (w + 1) + a] + ii[b * (w + 1) + a]) / ((c - a) * (d - b));
  };
  const lo = 0.008 * w, hi = 0.04 * w, gl = [];
  for (const dark of [true, false]) {
  const ink = dark ? (v) => v < 110 : (v) => v > 160, bg = dark ? (m) => m > 175 : (m) => m < 80;
  seen.fill(0);
  for (let s0 = 0; s0 < n; s0++) {
    if (seen[s0] || !ink(g[s0])) continue;
    let sp = 0, area = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;
    seen[s0] = 1; stack[sp++] = s0;
    while (sp) {
      const i = stack[--sp], x = i % w, y = (i - x) / w;
      area++;
      if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
      for (let dy = -1; dy <= 1; dy++)
        for (let dx = -1; dx <= 1; dx++) {
          const xx = x + dx, yy = y + dy, j = yy * w + xx;
          if (xx >= 0 && xx < w && yy >= 0 && yy < h && !seen[j] && ink(g[j])) { seen[j] = 1; stack[sp++] = j; }
        }
    }
    const bw = x1 - x0 + 1, bh = y1 - y0 + 1, mc = mean((x0 + x1) >> 1, (y0 + y1) >> 1);
    if (bh >= lo && bh <= hi && bw >= 0.15 * bh && bw <= 1.6 * bh && area < 0.75 * bw * bh && bg(mc))
      gl.push([x0, y0, x1 + 1, y1 + 1, dark ? mc : 255 - mc]); // [4] = contraste do fundo, nas duas polaridades
  }
  }
  const hs = gl.map((q) => q[3] - q[1]).sort((p, q) => p - q), a = hs.length >= 8 ? hs[hs.length >> 1] : w / 60;
  const up = gl.map((_, i) => i), find = (i) => (up[i] === i ? i : (up[i] = find(up[i])));
  const ex = 0.5 * a, ey = 0.6 * a; // entrelinha de balão chega a ~1 letra
  for (let i = 0; i < gl.length; i++)
    for (let j = i + 1; j < gl.length; j++) {
      const p = gl[i], q = gl[j];
      if (p[0] - ex < q[2] + ex && q[0] - ex < p[2] + ex && p[1] - ey < q[3] + ey && q[1] - ey < p[3] + ey) up[find(i)] = find(j);
    }
  const groups = new Map();
  // letra "de verdade": altura parecida com a típica e fundo bem claro (balão); só elas contam para o zoom
  const real = (q) => q[3] - q[1] >= 0.65 * a && q[3] - q[1] <= 1.5 * a && q[4] > 200;
  gl.forEach((q, i) => {
    const k = find(i), b = groups.get(k), v = +real(q);
    if (!b) groups.set(k, [q[0], q[1], q[2], q[3], 1, v]);
    else { b[0] = Math.min(b[0], q[0]); b[1] = Math.min(b[1], q[1]); b[2] = Math.max(b[2], q[2]); b[3] = Math.max(b[3], q[3]); b[4]++; b[5] += v; }
  });
  const m = Math.round(0.25 * a);
  // [x0, y0, x1, y1, letras típicas, letras]: com 2 componentes o corte já desvia; o zoom de leitura só vale com 3 letras
  // típicas (desenho também tem traços do tamanho de letra, mas raramente 3 iguais sobre fundo bem claro)
  const blocks = [...groups.values()].filter((b) => b[4] >= 2)
    .map((b) => [Math.max(0, b[0] - m), Math.max(0, b[1] - m), Math.min(w, b[2] + m), Math.min(h, b[3] + m), b[5], b[4]]);
  return { blocks, letter: a };
}

const overlaps = (a, b) => a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
const areaOf = (c) => (c[2] - c[0]) * (c[3] - c[1]);
const interOf = (a, b) => Math.max(0, Math.min(a[2], b[2]) - Math.max(a[0], b[0])) * Math.max(0, Math.min(a[3], b[3]) - Math.max(a[1], b[1]));

// Partição ótima da caixa b num eixo (horiz: faixas de cima para baixo; senão colunas no sentido da leitura), por
// programação dinâmica sobre as posições de corte. Custo, nesta ordem: corte que cruza texto, parte maior que maxLen
// (até +15%: a letra encolhe um pouco), número de partes, tinta na linha do corte. Corte forçado no texto: as duas
// partes se estendem até a borda do bloco (até OVER), e ele aparece inteiro em pelo menos uma delas.
function partition(b, horiz, maxLen, g, w, blocks, rtl) {
  const [x0, y0, x1, y1] = b, a0 = horiz ? y0 : x0, L = (horiz ? y1 : x1) - a0, other = horiz ? x1 - x0 : y1 - y0;
  if (L <= maxLen) return [b];
  const prof = new Float64Array(L + 1), cut = new Float64Array(L + 1);
  for (let y = y0; y < y1; y++)
    for (let x = x0; x < x1; x++) if (g[y * w + x] < 110) prof[(horiz ? y : x) - a0]++;
  // cruzar texto de verdade (2+ letras típicas) é o pior; bloco de 0 letras típicas é quase sempre traço da arte
  const cross = blocks.filter((t) => overlaps(t, b))
    .map((t) => (horiz ? [t[1] - a0, t[3] - a0, t[4]] : [t[0] - a0, t[2] - a0, t[4]]));
  const near = Math.round(0.02 * w);
  for (let c = 1; c < L; c++) {
    cut[c] = (100 * prof[c]) / other;
    for (const [p, q, n] of cross) {
      if (p < c && c < q) cut[c] += n >= 2 ? 1e7 : n ? 3e3 : 300;
      else if (n >= 2 && c > p - near && c < q + near) cut[c] += 400; // rente ao texto: talvez a entrelinha de um balão
    }
  }
  const big = Math.floor(1.15 * maxLen), lo = Math.max(1, Math.floor(0.2 * maxLen));
  const best = new Float64Array(L + 1).fill(Infinity), from = new Int32Array(L + 1);
  best[0] = 0;
  for (let j = lo; j <= L; j++)
    for (let i = Math.max(0, j - big); i <= j - lo; i++) {
      if (best[i] === Infinity) continue;
      const k = best[i] + cut[i] + 1e3 + (j - i > maxLen ? 2e3 : 500 * (1 - (j - i) / maxLen) ** 2); // partes parelhas: lasca custa quase uma parte
      if (k < best[j]) { best[j] = k; from[j] = i; }
    }
  const cs = [];
  for (let j = L; j > 0; j = from[j]) cs.unshift(from[j]);
  const segs = cs.map((c, i) => {
    let u = c, v = i + 1 < cs.length ? cs[i + 1] : L;
    const ov = Math.round(OVER * maxLen);
    for (const [p, q, n] of cross) {
      if (!n) continue;
      if (p < u && u < q) u = Math.max(u - ov, p);
      if (p < v && v < q) v = Math.min(v + ov, q);
    }
    return horiz ? [x0, y0 + u, x1, y0 + v] : [x0 + u, y0, x0 + v, y1];
  });
  segs.cost = best[L];
  return !horiz && rtl ? segs.reverse() : segs;
}

// Leitura guiada: o quadro inteiro se não tem texto ou se a letra cabe legível (>= LETTER px); senão, partes que
// cabem, cortadas entre os balões. Parte vazia (< 1,5% de tinta, sem texto) sai. Parte pequena não amplia além de
// 1,6x o necessário: a caixa cresce em volta, dentro do quadro (contexto em vez de pixels esticados).
function guided(q, g, w, h, blocks, sReq, rtl) {
  const out = [], maxW = W / sReq, maxH = H / sReq, cap = 1.6 * sReq;
  const split = (b, depth = 0) => {
    const bw = b[2] - b[0], bh = b[3] - b[1];
    if (depth > 6 || (bw <= 1.15 * maxW && bh <= 1.15 * maxH && Math.min(W / bw, H / bh) >= sReq / 1.15) ||
        !blocks.some((t) => t[4] >= 3 && overlaps(t, b))) return void out.push(b);
    // empate (mesmo número de partes, nada cruzado): faixas antes de colunas, a ordem natural da leitura
    const hz = partition(b, true, maxH, g, w, blocks, rtl), vt = partition(b, false, maxW, g, w, blocks, rtl);
    vt.cost += 500;
    const ps = [hz, vt].filter((p) => p.length > 1).sort((p, q) => p.cost - q.cost);
    if (!ps.length) return void out.push(b);
    // parte que a extensão em volta de um texto devolveu do mesmo tamanho não divide de novo (sem laço)
    for (const p of ps[0]) p[2] - p[0] < bw || p[3] - p[1] < bh ? split(p, depth + 1) : out.push(p);
  };
  split(q);
  if (out.length === 1) return out; // quadro inteiro fica, mesmo quase vazio (céu, pausa)
  return out.filter((b) => {
    if (blocks.some((t) => overlaps(t, b))) return true;
    let ink = 0;
    for (let y = b[1]; y < b[3]; y++) for (let x = b[0]; x < b[2]; x++) if (g[y * w + x] < 110) ink++;
    return ink >= 0.015 * areaOf(b);
  }).map((b) => {
    const bw = b[2] - b[0], bh = b[3] - b[1];
    if (Math.min(W / bw, H / bh) <= cap) return b;
    const nw = Math.min(q[2] - q[0], Math.ceil(W / cap)), nh = Math.min(q[3] - q[1], Math.ceil(H / cap));
    const cx = Math.min(q[2] - nw, Math.max(q[0], Math.round((b[0] + b[2] - nw) / 2)));
    const cy = Math.min(q[3] - nh, Math.max(q[1], Math.round((b[1] + b[3] - nh) / 2)));
    return [cx, cy, cx + nw, cy + nh];
  });
}

function boxes(g, w, h, direction) {
  const { blocks, letter } = textBlocks(g, w, h), sReq = LETTER / letter;
  if (direction === "vertical") { // tira: largura da tela, cortada entre os balões; cada janela repete o fim da
    const k = W / w, ov = Math.round((OVER * H) / k); // anterior (continuidade ao rolar)
    return partition([0, 0, w, h], true, H / k - ov, g, w, blocks, false)
      .map((b, i) => (i ? [b[0], Math.max(0, b[1] - ov), b[2], b[3]] : b));
  }
  const rtl = direction === "rtl", ps = panels(g, w, h), qs = ps.map((q) => q.slice());
  // Cada texto vai inteiro para o quadro com que mais se sobrepõe (balão que vaza não fica partido entre dois);
  // texto fora de todos os quadros (legenda no branco) vira um quadro próprio, com uma letra de margem.
  const m = Math.round(letter);
  for (const t of blocks) {
    let k = -1, best = 0;
    ps.forEach((q, i) => { const v = interOf(t, q); if (v > best) { best = v; k = i; } });
    if (k >= 0) {
      const b = qs[k];
      b[0] = Math.min(b[0], t[0]); b[1] = Math.min(b[1], t[1]); b[2] = Math.max(b[2], t[2]); b[3] = Math.max(b[3], t[3]);
    } else if (t[5] >= 3) qs.push([Math.max(0, t[0] - m), Math.max(0, t[1] - m), Math.min(w, t[2] + m), Math.min(h, t[3] + m)]);
  }
  const out = readingOrder(qs, rtl).flatMap((q) => guided(q, g, w, h, blocks, sReq, rtl));
  // nenhum quadro achado: a página inteira em leitura guiada (nunca uma página sem pedaço)
  return out.length ? out : guided([0, 0, w, h], g, w, h, blocks, sReq, rtl);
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
