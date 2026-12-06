#!/usr/bin/env python3
"""Checagem barata do site montado (sem dependências): HTML bem formado, links e recursos locais,
ids repetidos, imagens sem alt, chaves de tradução e ícones do Material Symbols.

  python site/scripts/check.py _site
  python site/scripts/check.py site --fix-icons   # atualiza o icon_names das páginas depois de usar ícones novos
"""
import re
import sys
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import urlsplit, unquote

VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}
# Elementos com fim implícito que o HTML permite omitir (não usamos, mas não são erro).
OPTIONAL_END = {"li", "p", "option", "tr", "td", "th", "thead", "tbody"}
SITE_PREFIX = "/cyd-ereader/"


class Page(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.stack, self.errors, self.ids, self.refs, self.i18n, self.icons = [], [], [], [], [], set()
        self._icon = False

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        line = self.getpos()[0]
        if tag not in VOID:
            self.stack.append((tag, line))
        if "id" in a:
            self.ids.append((a["id"], line))
        for attr in ("href", "src"):
            if a.get(attr) and not (tag == "link" and a.get("rel") in ("canonical", "preconnect")):
                self.refs.append((a[attr], line))
        if tag == "img" and "alt" not in a:
            self.errors.append(f"linha {line}: <img> sem alt")
        for attr in ("data-i18n", "data-i18n-html"):
            if a.get(attr):
                self.i18n.append(a[attr])
        if a.get("data-i18n-attr"):
            self.i18n += [p.split("=")[1].strip() for p in a["data-i18n-attr"].split(",")]
        self._icon = tag == "span" and "msr" in (a.get("class") or "").split()

    def handle_endtag(self, tag):
        if tag in VOID:
            return
        while self.stack and self.stack[-1][0] != tag and self.stack[-1][0] in OPTIONAL_END:
            self.stack.pop()
        if not self.stack or self.stack[-1][0] != tag:
            self.errors.append(f"linha {self.getpos()[0]}: </{tag}> sem abertura correspondente")
            return
        self.stack.pop()

    def handle_data(self, data):
        if self._icon and data.strip():
            self.icons.add(data.strip())
            self._icon = False


def js_icon_names(root: Path) -> set:
    """Ícones usados pelo JS: chamadas icon("nome") e valores das tabelas *_ICON = { ...: "nome" }."""
    names = set()
    for js in (root / "assets/js").rglob("*.js"):
        src = js.read_text(encoding="utf-8")
        names |= set(re.findall(r'icon\("([a-z0-9_]+)"', src))
        for table in re.findall(r'_ICON\s*=\s*\{([^}]*)\}', src, re.S):
            names |= set(re.findall(r':\s*"([a-z0-9_]+)"', table))
    return names


def fix_icons(root: Path) -> None:
    """Reescreve o icon_names do link do Material Symbols em todas as páginas (subconjunto da fonte)."""
    used = js_icon_names(root)
    pages = sorted(root.glob("*.html"))
    for html in pages:
        p = Page()
        p.feed(html.read_text(encoding="utf-8"))
        used |= p.icons
    names = ",".join(sorted(used))
    for html in pages:
        text = html.read_text(encoding="utf-8")
        text = re.sub(r"icon_names=[a-z0-9_,]+", "icon_names=" + names, text)
        html.write_text(text, encoding="utf-8", newline="\n")
    print(f"icon_names: {len(used)} ícones em {len(pages)} páginas")


def main(root: Path) -> int:
    problems = []
    i18n_src = (root / "assets/js/i18n.js").read_text(encoding="utf-8")
    pt_block = i18n_src.split("const PT = {", 1)[1].split("\n};", 1)[0]
    pt_keys = set(re.findall(r'^\s*"([^"]+)":', pt_block, re.M))
    js_icons = js_icon_names(root)

    for html in sorted(root.glob("*.html")):
        text = html.read_text(encoding="utf-8")
        p = Page()
        p.feed(text)
        p.close()
        name = html.name
        problems += [f"{name}: {e}" for e in p.errors]
        for tag, line in p.stack:
            problems.append(f"{name}: <{tag}> da linha {line} não foi fechado")
        seen = {}
        for i, line in p.ids:
            if i in seen:
                problems.append(f"{name}: id repetido '{i}' (linhas {seen[i]} e {line})")
            seen[i] = line
        for key in p.i18n:
            if key not in pt_keys:
                problems.append(f"{name}: chave de tradução sem PT: {key}")
        m = re.search(r"icon_names=([a-z0-9_,]+)", text)
        font_icons = set(m.group(1).split(",")) if m else set()
        if m and m.group(1).split(",") != sorted(font_icons):
            problems.append(f"{name}: icon_names precisa estar em ordem alfabética")
        for ic in sorted((p.icons | js_icons) - font_icons):
            problems.append(f"{name}: ícone '{ic}' fora do icon_names da fonte")
        for ref, line in p.refs:
            u = urlsplit(ref)
            if u.scheme in ("http", "https", "mailto", "data") or ref.startswith("#"):
                if ref.startswith("#") and ref[1:] and ref[1:] not in seen:
                    problems.append(f"{name}:{line}: âncora inexistente {ref}")
                continue
            path = unquote(u.path)
            if path.startswith(SITE_PREFIX):
                path = path[len(SITE_PREFIX):]
            target = root / path.lstrip("/")
            if path == "" or path.endswith("/"):
                target = target / "index.html"
            if path.startswith("firmware/") and not (root / "firmware").exists():
                continue  # cópia sem firmware: o JS mostra o aviso
            if not target.exists():
                problems.append(f"{name}:{line}: link quebrado {ref}")

    for prob in problems:
        print("ERRO", prob)
    print(f"{len(list(root.glob('*.html')))} páginas, {len(problems)} problema(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    target = Path(args[0] if args else ".").resolve()
    if "--fix-icons" in sys.argv:
        fix_icons(target)
    sys.exit(main(target))
