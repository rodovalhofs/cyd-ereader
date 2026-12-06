// Início: mostra a versão do firmware publicada (se houver).
import { t } from "./i18n.js";
import { loadFirmwareInfo } from "./firmware.js";

const chip = document.getElementById("fw-chip");
const text = document.getElementById("fw-chip-text");
let info = null;

function render() {
  if (!info) return;
  text.textContent = t("fw.latest", { version: info.version });
  chip.hidden = false;
}

loadFirmwareInfo().then((i) => {
  info = i;
  render();
});
document.addEventListener("langchange", render);

// Demonstração de virar a página: duas capturas reais, troca instantânea (o aparelho não anima).
// Os botões cobrem os terços esquerdo e direito da tela, como no firmware (lib/reader/TapZone.h).
const pages = [document.getElementById("turn-1"), document.getElementById("turn-2")];
const prev = document.getElementById("turn-prev");
const next = document.getElementById("turn-next");
if (pages.every(Boolean) && prev && next) {
  let at = 0;
  const show = (i) => {
    at = Math.max(0, Math.min(pages.length - 1, i));
    pages.forEach((img, k) => { img.hidden = k !== at; });
    prev.disabled = at === 0;
    next.disabled = at === pages.length - 1;
  };
  prev.addEventListener("click", () => { show(at - 1); if (prev.disabled) next.focus(); });
  next.addEventListener("click", () => { show(at + 1); if (next.disabled) prev.focus(); });
  prev.hidden = false;
  next.hidden = false;
  show(0);
}
