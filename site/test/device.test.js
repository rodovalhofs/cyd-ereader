// Enquadramento do protocolo put/PING contra uma placa simulada que segue o App::runPut
// (src/app/AppConsole.cpp) e o diag::LineReader (lib/diag/src/diag/Console.cpp).
import { test } from "node:test";
import assert from "node:assert/strict";
import { createHash, randomBytes } from "node:crypto";
import {
  DeviceClient, DeviceError, buildPutHeader, parsePong, compareVersions, LineSplitter, CHUNK,
} from "../assets/js/lib/device.js";

const md5 = (b) => createHash("md5").update(b).digest("hex");

/** Placa falsa: lê linhas como o LineReader (máx. 200) e grava arquivos como o runPut. */
class FakeBoard {
  constructor({ failReady = null, corrupt = false, silent = false, busy = false, chatter = false } = {}) {
    Object.assign(this, { failReady, corrupt, silent, busy, chatter });
    this.files = new Map();
    this.lines = [];
    this.writes = [];
    this.lineBuf = "";
    this.put = null; // { path, size, md5, got: [], chunkGot }
    this.client = null;
    this.timer = null;
  }

  emit(text) {
    setImmediate(() => this.client.feed(new TextEncoder().encode(text)));
  }

  write = async (bytes) => {
    this.writes.push(bytes.length);
    let i = 0;
    while (i < bytes.length) {
      if (this.put) {
        const p = this.put;
        const want = Math.min(CHUNK - p.chunkGot, p.size - p.total);
        const n = Math.min(want, bytes.length - i);
        p.parts.push(bytes.slice(i, i + n));
        p.chunkGot += n;
        p.total += n;
        i += n;
        this.armTimeout();
        if (p.chunkGot === Math.min(CHUNK, p.size - (p.total - p.chunkGot))) {
          p.chunkGot = 0;
          if (this.chatter) this.emit("HEAP agora free=1\n");
          this.emit(`PUT ACK ${p.total}\n`);
          if (p.total === p.size) this.finishPut();
        }
        continue;
      }
      const c = String.fromCharCode(bytes[i]);
      i += 1;
      if (c === "\n" || c === "\r") {
        const line = this.lineBuf;
        this.lineBuf = "";
        if (line) this.onLine(Buffer.from(line, "latin1").toString("utf8"));
      } else {
        this.lineBuf += c;
      }
    }
  };

  armTimeout() {
    clearTimeout(this.timer);
    this.timer = setTimeout(() => {
      if (!this.put) return;
      const total = this.put.total;
      this.put = null;
      this.emit(`PUT FAIL timeout em ${total}\n`);
    }, 80); // os 10 s do firmware, encurtados
  }

  onLine(line) {
    this.lines.push(line);
    if (this.silent) return;
    if (line === "PING") return this.emit("PONG cyd-ereader 0.3.0+g1a2b3c4\n");
    if (Buffer.byteLength(line) > 200) return; // LineReader descarta a linha inteira
    const m = /^put (\/.+) (\d+) ([0-9a-f]{32})$/.exec(line);
    if (!m) return this.emit(`ERRO comando '${line}' (digite help)\n`);
    if (this.busy) return this.emit("ERRO ocupado (calibracao do toque): so PING | OTA | REBOOT\n");
    if (this.failReady) return this.emit(`PUT FAIL ${this.failReady}\n`);
    this.put = { path: m[1], size: Number(m[2]), md5: m[3], parts: [], chunkGot: 0, total: 0 };
    this.armTimeout();
    this.emit("PUT READY\n");
  }

  finishPut() {
    clearTimeout(this.timer);
    const p = this.put;
    this.put = null;
    const data = Buffer.concat(p.parts);
    if (this.corrupt) data[0] ^= 0xff;
    if (md5(data) !== p.md5) return this.emit(`PUT FAIL md5 em ${p.total}\n`);
    this.files.set(p.path, data);
    this.emit(`PUT OK ${p.total}\n`);
  }
}

function connect(board, timeouts = {}) {
  const logs = [];
  const client = new DeviceClient(board.write, {
    onLog: (l) => logs.push(l),
    timeouts: { pong: 200, ready: 200, ack: 200, done: 200, cancelDrain: 500, ...timeouts },
  });
  board.client = client;
  return { client, logs };
}

test("PING devolve a versão", async () => {
  const board = new FakeBoard();
  const { client } = connect(board);
  const r = await client.ping();
  assert.equal(r.version, "0.3.0");
  assert.equal(r.build, "0.3.0+g1a2b3c4");
});

test("PING sem resposta vira timeout", async () => {
  const { client } = connect(new FakeBoard({ silent: true }));
  await assert.rejects(client.ping(), (e) => e instanceof DeviceError && e.code === "timeout");
});

test("put grava o arquivo em blocos de 2.048 B com ACK e MD5", async () => {
  const board = new FakeBoard({ chatter: true });
  const { client, logs } = connect(board);
  const data = new Uint8Array(randomBytes(CHUNK * 3 + 517));
  const progress = [];
  const r = await client.put("/books/Clássicos/Dom Casmurro.txt", data, { onProgress: (p) => progress.push(p.sent) });
  assert.equal(r.bytes, data.length);
  assert.equal(r.md5, md5(data));
  assert.deepEqual(board.files.get("/books/Clássicos/Dom Casmurro.txt"), Buffer.from(data));
  assert.deepEqual(progress, [0, 2048, 4096, 6144, 6661]);
  // cabeçalho em UTF-8 com \n antes e depois; depois só blocos de no máximo 2.048 B
  assert.equal(board.lines[0], `put /books/Clássicos/Dom Casmurro.txt ${data.length} ${md5(data)}`);
  assert.ok(board.writes.slice(1).every((n) => n <= CHUNK));
  assert.ok(logs.includes("HEAP agora free=1")); // linhas alheias vão para o log, sem atrapalhar
});

test("arquivo de exatamente um bloco e de 1 byte", async () => {
  for (const n of [CHUNK, 1]) {
    const board = new FakeBoard();
    const { client } = connect(board);
    const data = new Uint8Array(randomBytes(n));
    await client.put("/books/a.txt", data);
    assert.equal(board.files.get("/books/a.txt").length, n);
  }
});

test("PUT FAIL no início traz o motivo (ex.: sem cartão)", async () => {
  const { client } = connect(new FakeBoard({ failReady: "sem_cartao" }));
  await assert.rejects(client.put("/books/a.txt", new Uint8Array([1])), (e) => e.code === "fail" && e.reason === "sem_cartao");
});

test("MD5 diferente na placa: PUT FAIL md5", async () => {
  const { client } = connect(new FakeBoard({ corrupt: true }));
  await assert.rejects(client.put("/books/a.txt", new Uint8Array(randomBytes(3000))), (e) => e.reason === "md5");
});

test("placa ocupada (calibração): ERRO ocupado", async () => {
  const { client } = connect(new FakeBoard({ busy: true }));
  await assert.rejects(client.put("/books/a.txt", new Uint8Array([1])), (e) => e.code === "busy");
});

test("firmware sem o comando: timeout no READY", async () => {
  const { client } = connect(new FakeBoard({ silent: true }));
  await assert.rejects(client.put("/books/a.txt", new Uint8Array([1])), (e) => e.code === "timeout");
});

test("cancelar para entre blocos e espera a placa descartar o .part", async () => {
  const board = new FakeBoard();
  const { client } = connect(board);
  const ctrl = new AbortController();
  const data = new Uint8Array(randomBytes(CHUNK * 4));
  const p = client.put("/books/big.txt", data, {
    onProgress: ({ sent }) => { if (sent >= CHUNK) ctrl.abort(); },
    signal: ctrl.signal,
  });
  await assert.rejects(p, (e) => e.code === "cancelled" && e.sent === CHUNK);
  assert.equal(board.files.size, 0);
  assert.equal(board.put, null); // a placa saiu do modo binário (PUT FAIL timeout)
  // e a conexão continua utilizável
  await client.put("/books/ok.txt", new Uint8Array([65]));
  assert.ok(board.files.has("/books/ok.txt"));
});

test("cabeçalho: validações", () => {
  const h = "0123456789abcdef0123456789abcdef";
  assert.equal(buildPutHeader("/books/a b.txt", 10, h), `\nput /books/a b.txt 10 ${h}\n`);
  assert.throws(() => buildPutHeader("books/a.txt", 10, h), /absolute/);
  assert.throws(() => buildPutHeader("/books/a.txt", 0, h), /size/);
  assert.throws(() => buildPutHeader("/books/a.txt", 16 * 1024 * 1024 + 1, h), /size/);
  assert.throws(() => buildPutHeader("/books/a.txt", 10, h.toUpperCase()), /md5/);
  assert.throws(() => buildPutHeader("/books/a\n.txt", 10, h), /line break/);
  assert.throws(() => buildPutHeader("/books/" + "x".repeat(160), 10, h), /too long/);
});

test("linhas partidas entre pedaços, CRLF e UTF-8 partido", () => {
  const s = new LineSplitter();
  const bytes = new TextEncoder().encode("PONG cyd-ereader 0.3.0\r\nOlá ção\nPUT A");
  const out = [];
  for (let i = 0; i < bytes.length; i += 3) out.push(...s.push(bytes.subarray(i, i + 3)));
  assert.deepEqual(out, ["PONG cyd-ereader 0.3.0", "Olá ção"]);
  assert.deepEqual(s.push(new TextEncoder().encode("CK 1\n")), ["PUT ACK 1"]);
});

test("PONG e versões", () => {
  assert.deepEqual(parsePong("PONG cyd-ereader 0.4.0-rc.1+gabc.dirty"), { build: "0.4.0-rc.1+gabc.dirty", version: "0.4.0-rc.1" });
  assert.equal(parsePong("HEAP x"), null);
  assert.equal(compareVersions("0.3.0", "0.3.0"), 0);
  assert.equal(compareVersions("0.2.9", "0.3.0"), -1);
  assert.equal(compareVersions("0.10.0", "0.9.9"), 1);
  assert.equal(compareVersions("0.4.0-rc.1", "0.4.0"), -1);
});
