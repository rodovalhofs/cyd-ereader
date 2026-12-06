// Instalar: versão publicada, botão do ESP Web Tools (só se houver firmware) e o comando do esptool.
import { t, lang } from "./i18n.js";
import { loadFirmwareInfo } from "./firmware.js";

const versionEl = document.getElementById("fw-version");
const notesEl = document.getElementById("fw-notes");
const readyEl = document.getElementById("install-ready");
const missingEl = document.getElementById("install-missing");
const cmdEl = document.getElementById("esptool-cmd");
let info;

function formatDate(iso) {
  try {
    return new Intl.DateTimeFormat(lang() === "pt-BR" ? "pt-BR" : "en", { dateStyle: "medium" }).format(new Date(iso));
  } catch {
    return "";
  }
}

function render() {
  if (info === undefined) return; // ainda carregando: o texto do HTML ("Procurando…") fica
  if (!info) {
    versionEl.textContent = t("install.noVersion");
    readyEl.hidden = true;
    missingEl.hidden = false;
    return;
  }
  const date = info.date ? formatDate(info.date) : "";
  versionEl.textContent = date
    ? t("install.versionDate", { version: info.version, date })
    : t("install.version", { version: info.version });
  if (info.url) notesEl.href = info.url;
  readyEl.hidden = false;
  missingEl.hidden = true;
  cmdEl.textContent = `pip install esptool\nesptool --chip esp32 --port COM3 write-flash 0x0 ${info.file}`;
}

loadFirmwareInfo().then((i) => {
  info = i;
  // o texto inicial tem data-i18n; daqui em diante quem manda é o render()
  versionEl.removeAttribute("data-i18n");
  render();
});
document.addEventListener("langchange", render);
