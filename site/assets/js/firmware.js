// Firmware publicado junto com o site (o workflow do Pages copia os assets da última Release para
// /firmware/ e gera o manifest.json do ESP Web Tools e o release.json com a data e o link das notas).

let cache = null;

/** { version, file, date?, url? } ou null se esta cópia do site não tiver firmware. */
export function loadFirmwareInfo() {
  cache ??= (async () => {
    try {
      const res = await fetch("firmware/manifest.json", { cache: "no-cache" });
      if (!res.ok) return null;
      const manifest = await res.json();
      const part = manifest?.builds?.[0]?.parts?.[0];
      if (!manifest?.version || !part?.path) return null;
      const info = { version: String(manifest.version), file: String(part.path) };
      try {
        const r = await fetch("firmware/release.json", { cache: "no-cache" });
        if (r.ok) Object.assign(info, await r.json());
      } catch { /* opcional */ }
      return info;
    } catch {
      return null;
    }
  })();
  return cache;
}
