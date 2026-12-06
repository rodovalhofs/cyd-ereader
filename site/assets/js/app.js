// Casca comum das páginas: idioma, tema (automático/claro/escuro), barra superior e snackbar.
import { detectLang, setLang, lang, t } from "./i18n.js";

const THEME_KEY = "cyd-theme";
const THEMES = ["auto", "light", "dark"];
const THEME_ICON = { auto: "brightness_auto", light: "light_mode", dark: "dark_mode" };
const NEXT_THEME = { auto: "light", light: "dark", dark: "auto" };

/** <span class="msr">nome</span> (ícone do Material Symbols, decorativo). */
export function icon(name, cls = "") {
  const s = document.createElement("span");
  s.className = cls ? `msr ${cls}` : "msr";
  s.setAttribute("aria-hidden", "true");
  s.setAttribute("translate", "no");
  s.textContent = name;
  return s;
}

function currentTheme() {
  const v = document.documentElement.dataset.theme;
  return THEMES.includes(v) ? v : "auto";
}

function applyTheme(theme, persist) {
  const root = document.documentElement;
  if (theme === "auto") delete root.dataset.theme;
  else root.dataset.theme = theme;
  if (persist) {
    try {
      if (theme === "auto") localStorage.removeItem(THEME_KEY);
      else localStorage.setItem(THEME_KEY, theme);
    } catch { /* ignora */ }
  }
  const btn = document.getElementById("theme-toggle");
  if (btn) {
    btn.replaceChildren(icon(THEME_ICON[theme]));
    btn.setAttribute("aria-label", t(`theme.${theme}`));
    btn.title = t(`theme.${theme}`);
  }
  // cor da barra do navegador no celular acompanha o tema escolhido
  const surface = getComputedStyle(root).getPropertyValue("--md-sys-color-surface").trim();
  if (surface) {
    for (const m of document.querySelectorAll('meta[name="theme-color"]')) {
      if (theme === "auto") m.content = m.media.includes("dark") ? "#151312" : "#fef8f6";
      else m.content = surface;
    }
  }
}

function updateLangButton() {
  const btn = document.getElementById("lang-toggle");
  if (!btn) return;
  const label = t("lang.switchTo");
  btn.setAttribute("aria-label", label);
  btn.title = label;
  btn.lang = lang() === "en" ? "pt-BR" : "en";
  const badge = document.getElementById("lang-badge");
  if (badge) badge.textContent = lang() === "en" ? "PT" : "EN";
}

let snackTimer = 0;
/** Mensagem curta no rodapé (role=status: leitores de tela anunciam). */
export function snackbar(message, ms = 4000) {
  const el = document.getElementById("snackbar");
  if (!el) return;
  el.textContent = message;
  el.classList.add("is-open");
  clearTimeout(snackTimer);
  snackTimer = setTimeout(() => el.classList.remove("is-open"), ms);
}

function init() {
  setLang(detectLang(), { persist: false });
  updateLangButton();
  applyTheme(currentTheme(), false);

  document.getElementById("lang-toggle")?.addEventListener("click", () => {
    setLang(lang() === "en" ? "pt-BR" : "en");
  });
  document.addEventListener("langchange", () => {
    updateLangButton();
    applyTheme(currentTheme(), false);
  });
  document.getElementById("theme-toggle")?.addEventListener("click", () => {
    const next = NEXT_THEME[currentTheme()];
    applyTheme(next, true);
    snackbar(t(`theme.set.${next}`), 2000);
  });
  // tema do sistema mudou com o site em "automático": nada a fazer no CSS, só a cor da barra
  matchMedia("(prefers-color-scheme: dark)").addEventListener?.("change", () => applyTheme(currentTheme(), false));

  const bar = document.getElementById("topbar");
  if (bar) {
    const onScroll = () => bar.classList.toggle("is-scrolled", window.scrollY > 4);
    addEventListener("scroll", onScroll, { passive: true });
    onScroll();
  }
}

init();
