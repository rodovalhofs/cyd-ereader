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
