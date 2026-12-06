// Enviar livros pela USB (Web Serial): conectar -> PING -> escolher arquivos -> coleção -> put de cada um,
// com progresso, velocidade, tempo restante, cancelar e relatório. Protocolo em lib/device.js.
import { t, lang } from "./i18n.js";
import { icon, snackbar } from "./app.js";
import { serialSupported, SerialConnection } from "./lib/serial.js";
import { DeviceError, compareVersions, PUT_MIN_VERSION } from "./lib/device.js";
import { buildRemotePath, parseCollection, PathError } from "./lib/fatname.js";
import { inspectBook, convert } from "./lib/books.js";
import { md5Hex } from "./lib/md5.js";

const $ = (id) => document.getElementById(id);
const els = {
  unsupported: $("serial-unsupported"),
  connect: $("connect"),
  disconnect: $("disconnect"),
  connStatus: $("conn-status"),
  dropzone: $("dropzone"),
  input: $("file-input"),
  list: $("file-list"),
  collection: $("collection"),
  datalist: $("collections"),
  send: $("send"),
  cancel: $("cancel"),
  sendStatus: $("send-status"),
  report: $("report"),
  reportCounts: $("report-counts"),
  reportList: $("report-list"),
  log: $("device-log"),
};

const RECENT_KEY = "cyd-collections";
const state = {
  conn: null,
  device: null, // { build, version }
  items: [], // { id, local, size, bytes, kind, error, warnings, state, target, sent, speed, message }
  sending: false,
  abort: null,
  nextId: 1,
  connStatus: { key: "send.notConnected", vars: {}, kind: "idle" },
  sendStatus: null,
  lastReport: null,
};

// ---- utilidades de formato --------------------------------------------------------------------
function fmtNumber(n, digits = 0) {
  return new Intl.NumberFormat(lang() === "pt-BR" ? "pt-BR" : "en", {
    maximumFractionDigits: digits,
    minimumFractionDigits: digits,
  }).format(n);
}
function fmtSize(bytes) {
  if (bytes < 1024) return `${fmtNumber(bytes)} ${t("unit.B")}`;
  if (bytes < 1024 * 1024) return `${fmtNumber(bytes / 1024, bytes < 10240 ? 1 : 0)} ${t("unit.KB")}`;
  return `${fmtNumber(bytes / 1048576, 1)} ${t("unit.MB")}`;
}
function fmtEta(seconds) {
  if (!Number.isFinite(seconds) || seconds < 0) return "–";
  const s = Math.ceil(seconds);
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;
}

function logLine(line) {
  const el = els.log;
  const lines = (el.textContent ? el.textContent.split("\n") : []).concat(line).slice(-200);
  el.textContent = lines.join("\n");
}

// ---- status ----------------------------------------------------------------------------------
const STATUS_ICON = { idle: "usb_off", busy: "sync", ok: "check_circle", error: "error", info: "info" };
function renderStatus(el, st) {
  if (!st) {
    el.replaceChildren();
    delete el.dataset.state;
    return;
  }
  el.dataset.state = st.kind;
  const span = document.createElement("span");
  span.textContent = t(st.key, st.vars);
  el.replaceChildren(icon(STATUS_ICON[st.kind] || "info"), span);
}
function setConnStatus(key, vars = {}, kind = "info") {
  state.connStatus = { key, vars, kind };
  renderStatus(els.connStatus, state.connStatus);
}
function setSendStatus(key, vars = {}, kind = "info") {
  state.sendStatus = key ? { key, vars, kind } : null;
  renderStatus(els.sendStatus, state.sendStatus);
}

// ---- coleções recentes -----------------------------------------------------------------------
function recentCollections() {
  try {
    const v = JSON.parse(localStorage.getItem(RECENT_KEY) || "[]");
    return Array.isArray(v) ? v.filter((x) => typeof x === "string").slice(0, 8) : [];
  } catch {
    return [];
  }
}
function rememberCollection(name) {
  if (!name) return;
  const list = [name, ...recentCollections().filter((c) => c !== name)].slice(0, 8);
  try { localStorage.setItem(RECENT_KEY, JSON.stringify(list)); } catch { /* ignora */ }
  renderDatalist();
}
function renderDatalist() {
  els.datalist.replaceChildren(...recentCollections().map((c) => Object.assign(document.createElement("option"), { value: c })));
}

// ---- arquivos --------------------------------------------------------------------------------
async function addFiles(fileList) {
  for (const file of fileList) {
    const bytes = new Uint8Array(await file.arrayBuffer());
    // Ponto de extensão: conversão no navegador (lib/books.js, `converters`), vazia por enquanto.
    const converted = await convert({ name: file.name, bytes });
    const check = inspectBook(converted.name, converted.bytes);
    state.items.push({
      id: state.nextId++,
      local: converted.name,
      size: converted.bytes.length,
      bytes: check.ok ? converted.bytes : null,
      kind: check.kind,
      error: check.error || null,
      warnings: check.warnings,
      state: check.ok ? "ready" : "rejected",
      target: null,
      sent: 0,
      speed: 0,
      message: null,
    });
  }
  els.report.hidden = true;
  updateTargets();
  render();
  const ready = state.items.filter((i) => i.state === "ready").length;
  setSendStatus(ready ? "send.ready" : "send.nothing", { n: ready }, ready ? "info" : "error");
}

/** Recalcula o caminho no cartão de cada livro (coleção atual, nomes seguros, sem repetir). */
function updateTargets() {
  let segments;
  try {
    segments = parseCollection(els.collection.value);
    els.collection.removeAttribute("aria-invalid");
  } catch (e) {
    els.collection.setAttribute("aria-invalid", "true");
    if (e instanceof PathError && !state.sending) setSendStatus("send.badCollection", {}, "error");
    return false;
  }
  const taken = new Set();
  for (const item of state.items) {
    if (item.state === "rejected") continue;
    try {
      item.target = buildRemotePath(item.local, segments, item.size, taken);
      if (item.error === "path-too-long") item.error = null;
    } catch (e) {
      item.target = null;
      item.error = e.code || "path-too-long";
    }
  }
  return true;
}

function removeItem(id) {
  state.items = state.items.filter((i) => i.id !== id);
  updateTargets();
  render();
}

const KIND_ICON = { txt: "description", epub: "auto_stories" };
const STATE_ICON = {
  rejected: "block",
  sending: "upload",
  done: "check_circle",
  error: "error",
  cancelled: "do_not_disturb_on",
  skipped: "do_not_disturb_on",
};

function itemStateText(item) {
  switch (item.state) {
    case "rejected": return t(`err.${item.error}`);
    case "ready":
    case "queued":
      if (item.error) return t(`err.${item.error}`);
      return item.warnings.length ? t(`warn.${item.warnings[0]}`) : t("file.queued");
    case "sending": {
      if (!item.sent || !item.speed) return t("file.sendingStart");
      const pct = Math.floor((100 * item.sent) / item.size);
      return t("file.sending", { pct, speed: fmtSize(item.speed), eta: fmtEta((item.size - item.sent) / item.speed) });
    }
    case "done": return t("file.done", { size: fmtSize(item.size) });
    case "error": return item.message || "";
    case "cancelled": return t("file.cancelled");
    case "skipped": return t("file.skipped");
    default: return "";
  }
}

function renderItem(item, { forReport = false } = {}) {
  const li = document.createElement("li");
  li.className = "md-list__item file-item";
  const visualState = (item.state === "ready" || item.state === "queued") && (item.warnings.length || item.error)
    ? (item.error ? "error" : "warn") : item.state;
  li.dataset.state = visualState;
  li.dataset.id = item.id;

  const lead = document.createElement("span");
  lead.className = "md-list__leading";
  lead.append(icon(STATE_ICON[item.state] || KIND_ICON[item.kind] || "description"));

  const meta = document.createElement("div");
  meta.className = "file-item__meta";
  const head = document.createElement("span");
  head.className = "md-list__headline";
  head.textContent = item.local;
  meta.append(head);
  if (item.target) {
    const target = document.createElement("span");
    target.className = "file-item__target";
    target.textContent = `${item.target.path} · ${fmtSize(item.size)}`;
    if (item.target.shortened) target.title = t("file.shortened");
    target.setAttribute("translate", "no");
    meta.append(target);
  }
  const st = document.createElement("span");
  st.className = "file-item__state";
  st.textContent = itemStateText(item);
  meta.append(st);
  if (!forReport && (item.state === "sending" || item.state === "done")) {
    const bar = document.createElement("progress");
    bar.className = "md-progress";
    bar.max = item.size;
    bar.value = item.sent;
    bar.setAttribute("aria-label", item.local);
    meta.append(bar);
  }
  li.append(lead, meta);

  if (!forReport && !state.sending && item.state !== "sending") {
    const rm = document.createElement("button");
    rm.type = "button";
    rm.className = "md-icon-btn md-list__action";
    rm.setAttribute("aria-label", t("file.remove", { name: item.local }));
    rm.title = rm.getAttribute("aria-label");
    rm.append(icon("close"));
    rm.addEventListener("click", () => removeItem(item.id));
    li.append(rm);
  } else {
    li.append(document.createElement("span"));
  }
  return li;
}

/** Atualiza só a linha do item (progresso sem redesenhar a lista toda: foco e leitores de tela agradecem). */
function renderOne(item) {
  const old = els.list.querySelector(`[data-id="${item.id}"]`);
  if (old) old.replaceWith(renderItem(item));
}

function render() {
  els.list.replaceChildren(...state.items.map((i) => renderItem(i)));
  const sendable = state.items.some((i) => (i.state === "ready" || i.state === "queued") && i.target && !i.error);
  const connected = Boolean(state.conn && state.device && compareVersions(state.device.version, PUT_MIN_VERSION) >= 0);
  els.send.disabled = state.sending || !sendable || !connected;
  els.send.title = !connected ? t("send.needConnect") : !sendable ? t("send.nothing") : "";
  els.cancel.hidden = !state.sending;
  els.collection.disabled = state.sending;
  els.input.disabled = state.sending;
  els.dropzone.setAttribute("aria-disabled", String(state.sending));
  els.connect.hidden = Boolean(state.conn);
  els.disconnect.hidden = !state.conn;
  els.disconnect.disabled = state.sending;
  maybeWarnEpub();
}

function maybeWarnEpub() {
  const hasEpub = state.items.some((i) => i.kind === "epub" && i.state !== "rejected");
  const id = "epub-hint";
  let hint = document.getElementById(id);
  const show = hasEpub && state.device && compareVersions(state.device.version, "0.4.0") < 0;
  if (!show) {
    hint?.remove();
    return;
  }
  if (!hint) {
    hint = document.createElement("div");
    hint.id = id;
    hint.className = "md-notice md-notice--warn";
    els.list.after(hint);
  }
  const p = document.createElement("p");
  p.textContent = t("send.epubHidden", { version: state.device.version });
  const div = document.createElement("div");
  div.append(p);
  hint.replaceChildren(icon("info"), div);
}

// ---- conexão ---------------------------------------------------------------------------------
async function connect() {
  setConnStatus("send.connecting", {}, "busy");
  const conn = new SerialConnection({
    onLog: logLine,
    onClose: (lost) => {
      if (state.conn !== conn) return;
      state.conn = null;
      state.device = null;
      if (lost) setConnStatus("send.lost", {}, "error");
      state.abort?.abort();
      render();
    },
  });
  try {
    await conn.request();
  } catch (e) {
    if (e?.name === "NotFoundError") setConnStatus("send.portCancelled", {}, "idle");
    else setConnStatus("send.portBusy", {}, "error");
    render();
    return;
  }
  state.conn = conn;
  setConnStatus("send.pinging", {}, "busy");
  render();
  try {
    const info = await conn.client.ping();
    state.device = info;
    if (compareVersions(info.version, PUT_MIN_VERSION) < 0) setConnStatus("send.oldFirmware", { build: info.build }, "error");
    else setConnStatus("send.connected", { build: info.build }, "ok");
  } catch {
    await conn.close();
    state.conn = null;
    setConnStatus("send.noPong", {}, "error");
  }
  render();
}

async function disconnect() {
  const conn = state.conn;
  state.conn = null;
  state.device = null;
  await conn?.close();
  setConnStatus("send.disconnected", {}, "idle");
  render();
}

// ---- envio -----------------------------------------------------------------------------------
function failMessage(err) {
  if (!(err instanceof DeviceError)) return t("fail.generic", { line: String(err?.message || err) });
  if (err.code === "fail" && err.reason && t(`fail.${err.reason}`) !== `fail.${err.reason}`) return t(`fail.${err.reason}`);
  if (err.code === "busy") return t("fail.busy");
  if (err.code === "timeout") return t("fail.timeoutNoAnswer");
  if (err.code === "unknown-command") return t("fail.unknown-command");
  if (err.code === "closed") return t("fail.closed");
  return t("fail.generic", { line: err.line || err.message });
}

/** Erros depois dos quais não adianta seguir com os próximos livros. */
function isFatal(err) {
  if (!(err instanceof DeviceError)) return true;
  if (["timeout", "closed", "busy", "unknown-command"].includes(err.code)) return true;
  return err.reason === "sem_cartao";
}

async function sendAll() {
  if (state.sending || !state.conn) return;
  if (!updateTargets()) return;
  const queue = state.items.filter((i) => (i.state === "ready" || i.state === "queued") && i.target && !i.error);
  if (!queue.length) return;
  rememberCollection(parseCollection(els.collection.value).join("/"));
  for (const i of queue) i.state = "queued";
  state.sending = true;
  state.abort = new AbortController();
  els.report.hidden = true;
  render();

  let stop = false;
  for (const [n, item] of queue.entries()) {
    if (stop || state.abort.signal.aborted || !state.conn) {
      item.state = "skipped";
      continue;
    }
    item.state = "sending";
    item.sent = 0;
    item.speed = 0;
    setSendStatus("send.sending", { i: n + 1, n: queue.length, name: item.target.name }, "busy");
    renderOne(item);
    const t0 = performance.now();
    let lastPaint = 0;
    try {
      await state.conn.client.put(item.target.path, item.bytes, {
        md5: md5Hex(item.bytes),
        signal: state.abort.signal,
        onProgress: ({ sent }) => {
          const now = performance.now();
          const elapsed = (now - t0) / 1000;
          item.sent = sent;
          if (elapsed > 0.2 && sent > 0) {
            const inst = sent / elapsed;
            item.speed = item.speed ? item.speed * 0.7 + inst * 0.3 : inst;
          }
          if (now - lastPaint > 150 || sent === item.size) {
            lastPaint = now;
            renderOne(item);
          }
        },
      });
      item.state = "done";
      item.sent = item.size;
    } catch (err) {
      if (err instanceof DeviceError && err.code === "cancelled") {
        item.state = "cancelled";
        stop = true;
      } else {
        item.state = "error";
        item.error = null;
        item.message = failMessage(err);
        if (isFatal(err)) stop = true;
      }
    }
    renderOne(item);
  }

  state.sending = false;
  state.abort = null;
  showReport(queue);
  render();
}

function cancel() {
  if (!state.sending || !state.abort) return;
  state.abort.abort();
  els.cancel.disabled = true;
  setSendStatus("send.cancelling", {}, "busy");
  setTimeout(() => { els.cancel.disabled = false; }, 15000);
}

function showReport(queue) {
  const rejected = state.items.filter((i) => i.state === "rejected");
  // cópia: a lista de espera continua mudando, o relatório não
  const items = [...queue, ...rejected].map((i) => ({ ...i, bytes: null }));
  const ok = queue.filter((i) => i.state === "done").length;
  const fail = queue.filter((i) => i.state === "error").length;
  const skip = items.length - ok - fail;
  state.lastReport = { items, ok, fail, skip };
  renderReport();
  els.report.hidden = false;
  setSendStatus("send.done", { ok, fail, skip }, fail ? "error" : "ok");
  els.report.focus({ preventScroll: false });
  snackbar(t("send.done", { ok, fail, skip }));
  // os enviados saem da lista de espera; falhas e cancelados ficam para tentar de novo
  state.items = state.items.filter((i) => i.state !== "done");
  for (const i of state.items) if (i.state !== "rejected") i.state = "ready";
}

function renderReport() {
  const r = state.lastReport;
  if (!r) return;
  const chip = (ic, text) => {
    const c = document.createElement("span");
    c.className = "md-chip md-chip--static";
    const s = document.createElement("span");
    s.textContent = text;
    c.append(icon(ic), s);
    return c;
  };
  els.reportCounts.replaceChildren(
    chip("check_circle", t("report.ok", { n: r.ok })),
    chip("error", t("report.fail", { n: r.fail })),
    chip("do_not_disturb_on", t("report.skip", { n: r.skip })),
  );
  els.reportList.replaceChildren(...r.items.map((i) => renderItem(i, { forReport: true })));
}

// ---- eventos ---------------------------------------------------------------------------------
function init() {
  renderDatalist();
  if (!serialSupported()) {
    els.unsupported.hidden = false;
    els.connect.disabled = true;
  }
  els.connect.addEventListener("click", connect);
  els.disconnect.addEventListener("click", disconnect);
  els.send.addEventListener("click", sendAll);
  els.cancel.addEventListener("click", cancel);
  els.collection.addEventListener("input", () => {
    if (updateTargets() && state.sendStatus?.key === "send.badCollection") setSendStatus(null);
    render();
  });
  els.input.addEventListener("change", async () => {
    await addFiles([...els.input.files]);
    els.input.value = "";
  });

  const dz = els.dropzone;
  const isFiles = (e) => [...(e.dataTransfer?.types || [])].includes("Files");
  for (const type of ["dragenter", "dragover"]) {
    dz.addEventListener(type, (e) => {
      if (!isFiles(e) || state.sending) return;
      e.preventDefault();
      e.dataTransfer.dropEffect = "copy";
      dz.classList.add("is-dragover");
    });
  }
  for (const type of ["dragleave", "dragend"]) dz.addEventListener(type, () => dz.classList.remove("is-dragover"));
  dz.addEventListener("drop", async (e) => {
    dz.classList.remove("is-dragover");
    if (!isFiles(e) || state.sending) return;
    e.preventDefault();
    await addFiles([...e.dataTransfer.files]);
  });
  // soltar fora da área não deve abrir o arquivo no lugar da página
  addEventListener("dragover", (e) => { if (isFiles(e)) e.preventDefault(); });
  addEventListener("drop", (e) => { if (isFiles(e)) e.preventDefault(); });

  addEventListener("beforeunload", (e) => {
    if (state.sending) e.preventDefault();
  });
  document.addEventListener("langchange", () => {
    render();
    renderStatus(els.connStatus, state.connStatus);
    renderStatus(els.sendStatus, state.sendStatus);
    renderReport();
  });
  render();
}

init();
