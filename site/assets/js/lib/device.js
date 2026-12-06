// Cliente do console serial do cyd-ereader: PING e put (gravar arquivo no microSD).
// Referência: tools/ota/serial_ota.py (cmd_ping, cmd_put), src/app/SerialOta.cpp (PING) e
// src/app/AppConsole.cpp (App::runPut). Protocolo, em linhas terminadas em "\n" a 115200 bps:
//
//   PC -> "PING"                          placa -> "PONG cyd-ereader <versão+build>"
//   PC -> "put <caminho> <bytes> <md5>"   placa -> "PUT READY" | "PUT FAIL <motivo>" | "ERRO ..."
//   PC -> blocos de até 2.048 B; após cada bloco a placa responde "PUT ACK <total>"
//   fim -> "PUT OK <bytes>" | "PUT FAIL <motivo> em <bytes>"
//
// A placa grava em <caminho>.part e só troca pelo destino se o MD5 bater. Se o PC parar no meio, a placa
// desiste depois de 10 s sem dados ("PUT FAIL timeout em N") e apaga o .part; é assim que se cancela.
//
// Independente do transporte: quem usa entrega os bytes recebidos em feed() e passa uma função write()
// que manda bytes para a placa (Web Serial no navegador; um mock nos testes).

import { Md5 } from "./md5.js";
import { maxPathBytesFor, utf8Length, PUT_MAX_BYTES, LINE_MAX } from "./fatname.js";

export const CHUNK = 2048; // SerialOta::kChunk
export const BAUD_RATE = 115200;
export const PUT_MIN_VERSION = "0.3.0"; // o comando put chegou na 0.3.0

export const TIMEOUTS = Object.freeze({
  pong: 5000,
  ready: 10000,
  ack: 15000,
  done: 15000,
  // Cancelar: a placa desiste após 10 s sem dados; espera um pouco mais pela linha "PUT FAIL timeout".
  cancelDrain: 14000,
});

export class DeviceError extends Error {
  /**
   * code: "timeout" | "fail" | "busy" | "unknown-command" | "cancelled" | "bad-request" | "closed"
   * reason: motivo vindo da placa (ex.: "sem_cartao", "md5", "livro_aberto"), se houver.
   */
  constructor(code, message, { reason = "", line = "", sent = 0 } = {}) {
    super(message);
    this.name = "DeviceError";
    this.code = code;
    this.reason = reason;
    this.line = line;
    this.sent = sent;
  }
}

/** Separa bytes recebidos em linhas (sem "\r"/"\n"); guarda o resto parcial para o próximo pedaço. */
export class LineSplitter {
  constructor() {
    this.decoder = new TextDecoder("utf-8", { fatal: false });
    this.partial = "";
  }

  push(bytes) {
    const text = this.partial + this.decoder.decode(bytes, { stream: true });
    const parts = text.split("\n");
    this.partial = parts.pop();
    if (this.partial.length > 4096) this.partial = ""; // lixo sem fim de linha (ex.: boot a 74880 bps)
    return parts.map((l) => l.replace(/\r+$/, ""));
  }
}

/** "PONG cyd-ereader 0.3.0+g1a2b3c4" -> { version: "0.3.0", build: "0.3.0+g1a2b3c4" } ou null. */
export function parsePong(line) {
  const m = /^PONG cyd-ereader (\S+)/.exec(line || "");
  if (!m) return null;
  const build = m[1];
  return { build, version: build.split("+")[0] };
}

/** Compara versões SemVer só por MAJOR.MINOR.PATCH (pré-release conta como menor). -1, 0 ou 1. */
export function compareVersions(a, b) {
  const parse = (v) => {
    const [core, pre] = String(v).split("+")[0].split("-");
    return { n: core.split(".").map((x) => parseInt(x, 10) || 0), pre: pre !== undefined };
  };
  const x = parse(a);
  const y = parse(b);
  for (let i = 0; i < 3; i += 1) {
    if ((x.n[i] || 0) !== (y.n[i] || 0)) return (x.n[i] || 0) < (y.n[i] || 0) ? -1 : 1;
  }
  if (x.pre !== y.pre) return x.pre ? -1 : 1;
  return 0;
}

/** Cabeçalho do put, já com o "\n" antes (fecha qualquer linha pela metade) e depois. */
export function buildPutHeader(path, size, md5) {
  if (!path.startsWith("/")) throw new DeviceError("bad-request", "path must be absolute");
  if (!Number.isInteger(size) || size < 1 || size > PUT_MAX_BYTES) {
    throw new DeviceError("bad-request", `size must be 1..${PUT_MAX_BYTES} bytes`);
  }
  if (!/^[0-9a-f]{32}$/.test(md5)) throw new DeviceError("bad-request", "md5 must be 32 lowercase hex digits");
  if (/[\r\n]/.test(path)) throw new DeviceError("bad-request", "path has a line break");
  if (utf8Length(path) > maxPathBytesFor(size)) throw new DeviceError("bad-request", "path too long");
  const line = `put ${path} ${size} ${md5}`;
  if (utf8Length(line) > LINE_MAX) throw new DeviceError("bad-request", "command line too long");
  return `\n${line}\n`;
}

export class DeviceClient {
  /**
   * @param {(bytes: Uint8Array) => Promise<void>} write  manda bytes para a placa
   * @param {{ onLog?: (line: string) => void, now?: () => number, timeouts?: object }} [opts]
   */
  constructor(write, opts = {}) {
    this.write = write;
    this.onLog = opts.onLog || (() => {});
    this.now = opts.now || (() => Date.now());
    this.timeouts = { ...TIMEOUTS, ...(opts.timeouts || {}) };
    this.splitter = new LineSplitter();
    this.queue = [];
    this.waiter = null;
    this.closed = false;
    this.busy = false;
    this.encoder = new TextEncoder();
  }

  /** Bytes que chegaram da placa. */
  feed(bytes) {
    for (const line of this.splitter.push(bytes)) {
      if (this.waiter) {
        const w = this.waiter;
        this.waiter = null;
        w.resolve(line);
      } else {
        this.queue.push(line);
        if (this.queue.length > 500) this.queue.shift();
      }
    }
  }

  /** A porta fechou: quem estiver esperando recebe erro. */
  close() {
    this.closed = true;
    if (this.waiter) {
      const w = this.waiter;
      this.waiter = null;
      w.reject(new DeviceError("closed", "port closed"));
    }
  }

  discardPending() {
    this.queue.length = 0;
  }

  nextLine(timeoutMs) {
    if (this.queue.length) return Promise.resolve(this.queue.shift());
    if (this.closed) return Promise.reject(new DeviceError("closed", "port closed"));
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        if (this.waiter && this.waiter.resolve === done) this.waiter = null;
        resolve(null);
      }, Math.max(0, timeoutMs));
      const done = (line) => { clearTimeout(timer); resolve(line); };
      const fail = (err) => { clearTimeout(timer); reject(err); };
      this.waiter = { resolve: done, reject: fail };
    });
  }

  /**
   * Lê linhas até `match(line)` devolver algo diferente de undefined (o resultado) ou o tempo acabar
   * (null). Linhas que não interessam vão para onLog, como o wait_for do serial_ota.py.
   */
  async waitFor(match, timeoutMs) {
    const end = this.now() + timeoutMs;
    for (;;) {
      const left = end - this.now();
      if (left <= 0) return null;
      const line = await this.nextLine(left);
      if (line === null) return null;
      const r = match(line);
      if (r !== undefined) return r;
      if (line) this.onLog(line);
    }
  }

  async sendText(text) {
    await this.write(this.encoder.encode(text));
  }

  /** PING -> { build, version, line }. Erro "timeout" se a placa não responder (dormindo, ocupada...). */
  async ping() {
    this.discardPending();
    await this.sendText("\nPING\n");
    const line = await this.waitFor((l) => (l.startsWith("PONG") ? l : undefined), this.timeouts.pong);
    if (!line) throw new DeviceError("timeout", "no PONG");
    const info = parsePong(line);
    if (!info) throw new DeviceError("fail", "unexpected PONG", { line });
    return { ...info, line };
  }

  /**
   * Grava `data` (Uint8Array) em `path` no cartão.
   * onProgress({ sent, total }) após cada ACK. signal (AbortSignal) cancela entre blocos: a função então
   * espera a placa descartar o arquivo parcial e lança DeviceError("cancelled").
   * Retorna { bytes, md5 }.
   */
  async put(path, data, { onProgress, signal, md5 } = {}) {
    if (this.busy) throw new DeviceError("bad-request", "another transfer is running");
    this.busy = true;
    try {
      const hash = md5 || new Md5().update(data).hex();
      const header = buildPutHeader(path, data.length, hash);
      if (signal?.aborted) throw new DeviceError("cancelled", "cancelled before start");
      this.discardPending();
      await this.sendText(header);

      const ready = await this.waitFor((l) => {
        if (l.startsWith("PUT READY")) return { ok: true, line: l };
        if (l.startsWith("PUT FAIL")) return { ok: false, line: l };
        if (l.startsWith("ERRO")) return { ok: false, line: l };
        return undefined;
      }, this.timeouts.ready);
      if (!ready) throw new DeviceError("timeout", "no answer to put (firmware without the command?)");
      if (!ready.ok) throw lineError(ready.line, 0);

      let sent = 0;
      onProgress?.({ sent, total: data.length });
      while (sent < data.length) {
        if (signal?.aborted) {
          await this.drainAfterCancel();
          throw new DeviceError("cancelled", "cancelled", { sent });
        }
        const chunk = data.subarray(sent, Math.min(sent + CHUNK, data.length));
        await this.write(chunk);
        sent += chunk.length;
        const ack = await this.waitFor((l) => {
          if (l.startsWith("PUT ACK")) return { ok: true, line: l };
          if (l.startsWith("PUT FAIL")) return { ok: false, line: l };
          return undefined;
        }, this.timeouts.ack);
        if (!ack) throw new DeviceError("timeout", `no ACK after ${sent} bytes`, { sent });
        if (!ack.ok) throw lineError(ack.line, sent);
        const acked = parseInt(ack.line.slice("PUT ACK".length), 10);
        if (acked !== sent) throw new DeviceError("fail", `ACK ${acked} != ${sent}`, { line: ack.line, sent });
        onProgress?.({ sent, total: data.length });
      }

      const done = await this.waitFor((l) => {
        if (l.startsWith("PUT OK")) return { ok: true, line: l };
        if (l.startsWith("PUT FAIL")) return { ok: false, line: l };
        return undefined;
      }, this.timeouts.done);
      if (!done) throw new DeviceError("timeout", "no final confirmation", { sent });
      if (!done.ok) throw lineError(done.line, sent);
      return { bytes: data.length, md5: hash };
    } finally {
      this.busy = false;
    }
  }

  /** Depois de parar de mandar blocos: espera o "PUT FAIL timeout" da placa (ela apaga o .part). */
  async drainAfterCancel() {
    const line = await this.waitFor((l) => (l.startsWith("PUT FAIL") ? l : undefined), this.timeouts.cancelDrain);
    return line;
  }
}

function lineError(line, sent) {
  // "PUT FAIL md5 em 1234" -> reason "md5"; "ERRO ocupado (...)" -> busy; "ERRO comando 'put ...'" -> sintaxe.
  if (line.startsWith("PUT FAIL")) {
    const reason = line.slice("PUT FAIL".length).trim().split(/\s+/)[0] || "";
    return new DeviceError("fail", line, { reason, line, sent });
  }
  if (line.startsWith("ERRO ocupado")) return new DeviceError("busy", line, { reason: "ocupado", line, sent });
  return new DeviceError("unknown-command", line, { line, sent });
}
