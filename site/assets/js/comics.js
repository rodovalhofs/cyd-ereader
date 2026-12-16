// Converter quadrinhos no site (issue #58): CBZ/ZIP ou imagens -> .cydq, no navegador, e baixar o arquivo.
// O conversor é o mesmo da página de envio da placa (lib/recv/web/quadrinhos.js, copiado pelo assemble.py).
import { t, lang } from "./i18n.js";
import { icon, snackbar } from "./app.js";
import { unzip, decodeImage, suggest, convert, pageBoxes } from "./lib/quadrinhos.js";

const $ = (id) => document.getElementById(id);
const els = {
  dropzone: $("dropzone"),
  input: $("file-input"),
  list: $("file-list"),
  direction: $("direction"),
  convert: $("convert"),
  cancel: $("cancel"),
  status: $("conv-status"),
};
const IMG = /\.(jpe?g|png|webp|gif)$/i;
const state = { items: [], busy: false, stop: false, nextId: 1 };

/** Nome do quadrinho a partir das imagens soltas: o começo comum ("Vol 3 - 001.jpg" -> "Vol 3"). */
function commonName(names) {
  let c = names.length ? names[0].replace(IMG, "") : "";
  for (const n of names) while (!n.startsWith(c)) c = c.slice(0, -1);
  c = c.replace(/[\s_.(\[#-]*\d*$/, "").trim();
  return c.length > 1 ? c : "";
}

function fmtMB(bytes) {
  return new Intl.NumberFormat(lang() === "pt-BR" ? "pt-BR" : "en", { maximumFractionDigits: 1 }).format(bytes / 1048576);
}

function add(files) {
  const img = files.filter((f) => IMG.test(f.name)).sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }));
  if (img.length) {
    const name = (commonName(img.map((f) => f.name)) || t("comics.untitled")) + ".cydq";
    state.items.push({ id: state.nextId++, name, pages: async () => img.map((f) => () => decodeImage(f)) });
  }
  for (const f of files) {
    if (IMG.test(f.name)) continue;
    const name = f.name.replace(/\.[^.]+$/, ".cydq");
    if (!/\.(cbz|zip)$/i.test(f.name)) {
      state.items.push({ id: state.nextId++, name: f.name, error: t("comics.badType") });
      continue;
    }
    state.items.push({
      id: state.nextId++, name,
      pages: async () => unzip(new Uint8Array(await f.arrayBuffer())).map((e) => async () => decodeImage(await e.read())),
    });
  }
  render();
}

// Guarda a chave, não o texto: a linha acompanha a troca de idioma.
function setStatus(key, vars = {}, kind = "info") {
  state.status = [key, vars, kind];
  els.status.dataset.state = kind;
  const s = document.createElement("span");
  s.textContent = t(key, vars);
  els.status.replaceChildren(icon({ busy: "sync", ok: "check_circle", error: "error" }[kind] || "info"), s);
}

function stateText(it) {
  if (it.error) return it.error;
  if (it.url) return t("comics.ready", { size: fmtMB(it.size) });
  if (it.done !== undefined) {
    const left = it.done < it.total && it.done ? Math.ceil(((Date.now() - it.t0) / it.done) * (it.total - it.done) / 60000) : 0;
    return t(left ? "comics.progressLeft" : "comics.progress", { done: it.done, total: it.total, min: left });
  }
  return it.started ? t("comics.reading") : t("file.queued");
}

function renderItem(it) {
  const li = document.createElement("li");
  li.className = "md-list__item file-item";
  li.dataset.id = it.id;
  li.dataset.state = it.error ? "error" : it.url ? "done" : "ready";
  const lead = document.createElement("span");
  lead.className = "md-list__leading";
  lead.append(icon(it.error ? "error" : it.url ? "check_circle" : "photo_library"));
  const meta = document.createElement("div");
  meta.className = "file-item__meta";
  const head = document.createElement("span");
  head.className = "md-list__headline";
  head.textContent = it.name;
  const st = document.createElement("span");
  st.className = "file-item__state";
  st.textContent = stateText(it);
  meta.append(head, st);
  if (it.done !== undefined && !it.url && !it.error) {
    const bar = document.createElement("progress");
    bar.className = "md-progress";
    bar.max = it.total;
    bar.value = it.done;
    bar.setAttribute("aria-label", it.name);
    meta.append(bar);
  }
  if (it.preview) meta.append(it.preview);
  if (it.url) {
    const a = document.createElement("a");
    a.className = "md-btn md-btn--filled";
    a.href = it.url;
    a.download = it.name;
    const s = document.createElement("span");
    s.textContent = t("comics.download");
    a.append(icon("download"), s);
    meta.append(a);
  }
  li.append(lead, meta);
  if (!state.busy || it.url || it.error) {
    const rm = document.createElement("button");
    rm.type = "button";
    rm.className = "md-icon-btn md-list__action";
    rm.setAttribute("aria-label", t("file.remove", { name: it.name }));
    rm.title = rm.getAttribute("aria-label");
    rm.append(icon("close"));
    rm.addEventListener("click", () => {
      if (it.url) URL.revokeObjectURL(it.url);
      state.items = state.items.filter((x) => x !== it);
      render();
    });
    li.append(rm);
  } else li.append(document.createElement("span"));
  return li;
}

function renderOne(it) {
  els.list.querySelector(`[data-id="${it.id}"]`)?.replaceWith(renderItem(it));
}

function render() {
  els.list.replaceChildren(...state.items.map(renderItem));
  els.convert.disabled = state.busy || !state.items.some((i) => !i.url && !i.error);
  els.cancel.hidden = !state.busy;
  els.input.disabled = state.busy;
  els.dropzone.setAttribute("aria-disabled", String(state.busy));
}

// Prévia: as 3 primeiras telas de uma página de dentro, recortadas como na placa.
function preview(img, direction, gray) {
  const src = new OffscreenCanvas(img.width, img.height), box = document.createElement("div");
  src.getContext("2d").putImageData(img, 0, 0);
  box.className = "comic-preview";
  for (const [x0, y0, x1, y1] of pageBoxes(img, direction).slice(0, 3)) {
    const c = document.createElement("canvas"), g = c.getContext("2d");
    const k = Math.min(320 / (x1 - x0), 240 / (y1 - y0)), w = (x1 - x0) * k, h = (y1 - y0) * k;
    c.width = 320;
    c.height = 240;
    c.setAttribute("aria-hidden", "true");
    g.fillStyle = "#101012";
    g.fillRect(0, 0, 320, 240);
    if (gray) g.filter = "grayscale(1)";
    g.drawImage(src, x0, y0, x1 - x0, y1 - y0, (320 - w) / 2, (240 - h) / 2, w, h);
    box.append(c);
  }
  return box;
}

// Cinza ou cor e o sentido vêm de páginas de dentro: a capa colorida não decide o volume inteiro.
async function convertOne(it) {
  it.started = true;
  renderOne(it);
  const pages = await it.pages();
  if (!pages.length) throw new Error(t("comics.noImages"));
  const a = await pages[Math.min(1, pages.length - 1)](), b = await pages[pages.length >> 1]();
  const sa = suggest(a), gray = sa.gray && suggest(b).gray, direction = els.direction.value || sa.direction;
  it.preview = preview(a, direction, gray);
  it.t0 = Date.now();
  it.total = pages.length;
  it.done = 0;
  let lastPaint = 0;
  const blob = await convert(pages, { direction, gray }, (done) => {
    if (state.stop) throw new Error(t("comics.cancelled"));
    it.done = done;
    if (Date.now() - lastPaint > 250 || done === it.total) {
      lastPaint = Date.now();
      renderOne(it);
    }
  });
  it.size = blob.size;
  it.url = URL.createObjectURL(blob);
}

async function convertAll() {
  if (state.busy) return;
  state.busy = true;
  state.stop = false;
  render();
  let ok = 0;
  for (const it of state.items) {
    if (it.url || it.error) continue;
    if (state.stop) break;
    setStatus("comics.converting", { name: it.name }, "busy");
    try {
      await convertOne(it);
      ok++;
    } catch (e) {
      it.error = e?.message || String(e);
      it.done = undefined;
    }
    renderOne(it);
  }
  state.busy = false;
  render();
  setStatus("comics.done", { n: ok }, ok ? "ok" : "error");
  snackbar(t("comics.done", { n: ok }));
}

function init() {
  els.convert.addEventListener("click", convertAll);
  els.cancel.addEventListener("click", () => {
    state.stop = true;
    setStatus("comics.cancelling", {}, "busy");
  });
  els.input.addEventListener("change", () => {
    add([...els.input.files]);
    els.input.value = "";
  });
  const dz = els.dropzone;
  const isFiles = (e) => [...(e.dataTransfer?.types || [])].includes("Files");
  for (const type of ["dragenter", "dragover"]) {
    dz.addEventListener(type, (e) => {
      if (!isFiles(e) || state.busy) return;
      e.preventDefault();
      e.dataTransfer.dropEffect = "copy";
      dz.classList.add("is-dragover");
    });
  }
  for (const type of ["dragleave", "dragend"]) dz.addEventListener(type, () => dz.classList.remove("is-dragover"));
  dz.addEventListener("drop", (e) => {
    dz.classList.remove("is-dragover");
    if (!isFiles(e) || state.busy) return;
    e.preventDefault();
    add([...e.dataTransfer.files]);
  });
  addEventListener("dragover", (e) => { if (isFiles(e)) e.preventDefault(); });
  addEventListener("drop", (e) => { if (isFiles(e)) e.preventDefault(); });
  addEventListener("beforeunload", (e) => { if (state.busy) e.preventDefault(); });
  document.addEventListener("langchange", () => {
    render();
    if (state.status) setStatus(...state.status);
  });
  render();
}

init();
