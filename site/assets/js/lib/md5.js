// MD5 (RFC 1321) para Uint8Array, em JS puro. O firmware confere o MD5 do arquivo recebido (comando put);
// a Web Crypto API não oferece MD5. Não é uso criptográfico: só integridade da transferência.
// Incremental (update/digest) para arquivos grandes sem copiar tudo de novo.

const S = [
  7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
  5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
];
const K = new Int32Array(64);
for (let i = 0; i < 64; i += 1) K[i] = Math.floor(Math.abs(Math.sin(i + 1)) * 2 ** 32) | 0;

export class Md5 {
  constructor() {
    this.h = new Int32Array([0x67452301, 0xefcdab89 | 0, 0x98badcfe | 0, 0x10325476]);
    this.block = new Uint8Array(64);
    this.blockLen = 0;
    this.total = 0;
    this.words = new Int32Array(16);
  }

  update(bytes) {
    let i = 0;
    this.total += bytes.length;
    while (i < bytes.length) {
      const n = Math.min(64 - this.blockLen, bytes.length - i);
      this.block.set(bytes.subarray(i, i + n), this.blockLen);
      this.blockLen += n;
      i += n;
      if (this.blockLen === 64) {
        this.compress(this.block);
        this.blockLen = 0;
      }
    }
    return this;
  }

  compress(b) {
    const w = this.words;
    for (let i = 0; i < 16; i += 1) {
      w[i] = b[i * 4] | (b[i * 4 + 1] << 8) | (b[i * 4 + 2] << 16) | (b[i * 4 + 3] << 24);
    }
    let [a, bb, c, d] = this.h;
    for (let i = 0; i < 64; i += 1) {
      let f;
      let g;
      if (i < 16) { f = (bb & c) | (~bb & d); g = i; }
      else if (i < 32) { f = (d & bb) | (~d & c); g = (5 * i + 1) % 16; }
      else if (i < 48) { f = bb ^ c ^ d; g = (3 * i + 5) % 16; }
      else { f = c ^ (bb | ~d); g = (7 * i) % 16; }
      const tmp = d;
      d = c;
      c = bb;
      const x = (a + f + K[i] + w[g]) | 0;
      bb = (bb + ((x << S[i]) | (x >>> (32 - S[i])))) | 0;
      a = tmp;
    }
    this.h[0] = (this.h[0] + a) | 0;
    this.h[1] = (this.h[1] + bb) | 0;
    this.h[2] = (this.h[2] + c) | 0;
    this.h[3] = (this.h[3] + d) | 0;
  }

  /** Hexadecimal minúsculo (32 dígitos), como o firmware espera. */
  hex() {
    const bits = this.total * 8;
    const pad = new Uint8Array(((this.blockLen < 56 ? 56 : 120) - this.blockLen) + 8);
    pad[0] = 0x80;
    const view = new DataView(pad.buffer);
    view.setUint32(pad.length - 8, bits >>> 0, true);
    view.setUint32(pad.length - 4, Math.floor(bits / 2 ** 32), true);
    this.update(pad);
    let out = "";
    for (const v of this.h) {
      for (let k = 0; k < 4; k += 1) out += ((v >>> (k * 8)) & 0xff).toString(16).padStart(2, "0");
    }
    return out;
  }
}

/** MD5 de um Uint8Array/ArrayBuffer inteiro, em hexadecimal minúsculo. */
export function md5Hex(data) {
  const bytes = data instanceof Uint8Array ? data : new Uint8Array(data);
  return new Md5().update(bytes).hex();
}
