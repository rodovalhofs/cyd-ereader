"""Leitura tolerante de XML/XHTML, normalização para o subconjunto do RF-14 e escrita bem-formada.

Tudo passa pelo `html.parser` da biblioteca padrão, que nunca desiste diante de marcação quebrada
(tags cruzadas, `&` solto, arquivo cortado no meio de uma tag). Dois modos:

- `parse_raw`: árvore genérica (OPF, container.xml, NCX, nav, encryption.xml), nomes em minúsculas;
- `parse_content`: XHTML de capítulo → árvore só com os elementos que o aparelho entende (RF-14),
  sem scripts, estilos, fontes nem imagens, com profundidade limitada (ADR-0006 §3, RNF-06).
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from html.parser import HTMLParser
from typing import Callable, Iterable, Union

from .textenc import decode_cp1252, detect_encoding

MAX_DEPTH = 24          # profundidade máxima de elementos no XHTML gerado (o excesso é achatado)
MAX_FRAMES = 512        # elementos abertos rastreados no parser (inclui os desembrulhados)
MAX_ID_LEN = 128
MAX_HREF_LEN = 2048

Child = Union["Node", str]


class Node:
    __slots__ = ("tag", "attrs", "children", "_size")

    def __init__(self, tag: str, attrs: dict | None = None, children: list | None = None):
        self.tag = tag
        self.attrs: dict[str, str] = attrs or {}
        self.children: list[Child] = children if children is not None else []
        self._size: int | None = None

    def shell(self, children: list[Child], first: bool) -> "Node":
        """Cópia rasa com outros filhos; o `id` fica só na primeira parte de um elemento dividido."""
        attrs = dict(self.attrs) if first else {k: v for k, v in self.attrs.items() if k != "id"}
        return Node(self.tag, attrs, children)

    def text(self) -> str:
        out: list[str] = []
        stack: list[Child] = [self]
        while stack:
            cur = stack.pop()
            if isinstance(cur, str):
                out.append(cur)
            else:
                stack.extend(reversed(cur.children))
        return "".join(out)

    def find_all(self, tag: str) -> Iterable["Node"]:
        stack: list[Child] = [self]
        while stack:
            cur = stack.pop()
            if isinstance(cur, Node):
                if cur.tag == tag:
                    yield cur
                stack.extend(reversed(cur.children))

    def find(self, tag: str) -> "Node | None":
        return next(iter(self.find_all(tag)), None)

    def get(self, name: str, default: str | None = None) -> str | None:
        return self.attrs.get(name, default)


# --------------------------------------------------------------------------------------------------
# Decodificação de documentos XML/XHTML
# --------------------------------------------------------------------------------------------------

_XML_DECL_ENC = re.compile(rb"""^\s*<\?xml[^>]*?encoding\s*=\s*["']([A-Za-z0-9._-]+)["']""")
_META_CHARSET = re.compile(rb"""<meta[^>]+charset\s*=\s*["']?([A-Za-z0-9._-]+)""", re.I)
_LATIN = {"iso-8859-1", "iso8859-1", "latin-1", "latin1", "l1", "windows-1252", "cp1252",
          "iso-8859-15", "iso8859-15", "us-ascii", "ascii"}


def decode_markup(data: bytes) -> tuple[str, str | None]:
    """Decodifica um documento XML/XHTML. Devolve (texto, aviso ou None).

    Ordem: BOM → declaração XML / meta charset → conferência dos bytes. Uma declaração "utf-8" com
    bytes que não são UTF-8 (caso d06) passa pela mesma heurística do TXT (ADR-0005 §7).
    """
    if data.startswith(b"\xef\xbb\xbf"):
        return data[3:].decode("utf-8", "replace"), None
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16", "replace"), None
    head = data[:1024]
    m = _XML_DECL_ENC.match(head) or _META_CHARSET.search(head)
    declared = m.group(1).decode("ascii").lower() if m else None
    if declared in _LATIN:
        return decode_cp1252(data), None
    if declared and declared not in ("utf-8", "utf8"):
        try:
            return data.decode(declared), None
        except (LookupError, UnicodeDecodeError):
            pass
    enc = detect_encoding(data)
    if enc == "utf-8":
        text = data.decode("utf-8", "replace")
        warn = "bytes UTF-8 inválidos trocados por U+FFFD" if "�" in text and b"\xef\xbf\xbd" not in data else None
        return text, warn
    return decode_cp1252(data), f"codificação declarada {declared or 'ausente'}, mas os bytes são {enc}: convertido"


_INVALID_XML_CHARS = re.compile("[^\t\n\r -퟿-�\U00010000-\U0010ffff]")


def clean_xml_text(text: str) -> str:
    return _INVALID_XML_CHARS.sub("", text)


# --------------------------------------------------------------------------------------------------
# Árvore genérica
# --------------------------------------------------------------------------------------------------

VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source",
        "track", "wbr", "image"}


def local(name: str) -> str:
    return name.rsplit(":", 1)[-1]


class _RawBuilder(HTMLParser):
    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.root = Node("#root")
        self.stack = [self.root]
        self.ghost: dict[str, int] = {}

    def handle_starttag(self, tag, attrs):
        node = Node(local(tag), {k: (v or "") for k, v in attrs})
        node.attrs["#name"] = tag
        self.stack[-1].children.append(node)
        if tag in VOID and tag not in ("meta", "link"):
            return
        if len(self.stack) >= 64:
            self.ghost[tag] = self.ghost.get(tag, 0) + 1
            return
        self.stack.append(node)

    def handle_startendtag(self, tag, attrs):
        node = Node(local(tag), {k: (v or "") for k, v in attrs})
        node.attrs["#name"] = tag
        self.stack[-1].children.append(node)

    def handle_endtag(self, tag):
        if self.ghost.get(tag):
            self.ghost[tag] -= 1
            return
        for i in range(len(self.stack) - 1, 0, -1):
            if self.stack[i].attrs.get("#name") == tag:
                del self.stack[i:]
                return

    def handle_data(self, data):
        self.stack[-1].children.append(data)

    def handle_unknown_decl(self, data):
        if data.startswith("CDATA["):
            self.handle_data(data[6:])


def parse_raw(data: bytes | str) -> Node:
    """Árvore genérica e tolerante. Nomes de tag sem prefixo (`dc:title` → `title`), em minúsculas."""
    text = data if isinstance(data, str) else decode_markup(data)[0]
    builder = _RawBuilder()
    builder.feed(clean_xml_text(text))
    builder.close()
    return builder.root


# --------------------------------------------------------------------------------------------------
# Normalização de capítulo (RF-14)
# --------------------------------------------------------------------------------------------------

KEEP = {"p", "h1", "h2", "h3", "h4", "h5", "h6", "b", "strong", "i", "em", "ul", "ol", "li",
        "blockquote", "a", "div"}
RENAME = {
    "section": "div", "article": "div", "aside": "div", "header": "div", "footer": "div",
    "main": "div", "figure": "div", "nav": "div", "address": "div", "center": "div",
    "figcaption": "p", "dt": "p", "dd": "blockquote", "tr": "p", "caption": "p", "pre": "p",
    "cite": "i", "dfn": "i", "var": "i",
}
DROP = {"script", "style", "noscript", "svg", "object", "iframe", "video", "audio", "canvas",
        "template", "button", "select", "textarea", "map"}
IGNORE = {"html", "head", "body", "meta", "link", "base", "col", "colgroup", "tbody", "thead", "tfoot", "wbr",
          "source", "track", "param", "area", "input", "embed"}
IMAGES = {"img", "image"}
P_LIKE = {"p", "h1", "h2", "h3", "h4", "h5", "h6"}
BLOCKS = P_LIKE | {"div", "ul", "ol", "li", "blockquote", "hr"}
CONTAINERS = {"div", "blockquote", "li", "ul", "ol", "#body"}
INLINE_DROPPABLE = {"b", "strong", "i", "em", "a"}

_STYLE_ITALIC = re.compile(r"font-style\s*:\s*(italic|oblique)", re.I)
_STYLE_BOLD = re.compile(r"font-weight\s*:\s*(bold|bolder|[6-9]00)", re.I)
_WS = re.compile(r"[ \t\r\n\f]+")
_ID_OK = re.compile(r"^[^\s<>&\"']{1,%d}$" % MAX_ID_LEN)


def css_class_styles(css: str) -> dict[str, tuple[bool, bool]]:
    """Regras simples `.classe` / `tag.classe` com itálico ou negrito → {classe: (itálico, negrito)}.

    O aparelho não usa CSS (RF-14). Isso só preserva a ênfase que o livro faz por classe, trocando-a
    pelas tags `<i>` e `<b>`, que o aparelho entende.
    """
    css = re.sub(r"/\*.*?\*/", "", css, flags=re.S)
    styles: dict[str, tuple[bool, bool]] = {}
    for selectors, body in re.findall(r"([^{}@]+)\{([^{}]*)\}", css):
        italic = bool(_STYLE_ITALIC.search(body))
        bold = bool(_STYLE_BOLD.search(body))
        if not (italic or bold):
            continue
        for sel in selectors.split(","):
            m = re.fullmatch(r"\s*(?:[a-zA-Z0-9]+)?\.([\w-]+)\s*", sel)
            if m:
                old = styles.get(m.group(1), (False, False))
                styles[m.group(1)] = (old[0] or italic, old[1] or bold)
    return styles


@dataclass
class Content:
    body: Node
    title: str | None
    text_chars: int
    images: int
    heading: str | None = None
    styles_seen: list[str] = field(default_factory=list)


def image_marker(alt: str | None) -> str:
    """Mesmo marcador que o aparelho mostra para imagem no texto (RF-14, ADR-0006 §8)."""
    alt = _WS.sub(" ", alt or "").strip()
    return f"[imagem: {alt}]" if alt else "[imagem]"


class _Frame:
    __slots__ = ("tag", "count")

    def __init__(self, tag: str, count: int):
        self.tag = tag
        self.count = count


class _ContentBuilder(HTMLParser):
    def __init__(self, class_styles: dict[str, tuple[bool, bool]]):
        super().__init__(convert_charrefs=True)
        self.class_styles = class_styles
        self.body = Node("#body")
        self.stack: list[Node] = [self.body]
        self.frames: list[_Frame] = []
        self.ghost: dict[str, int] = {}
        self.skip_tag: str | None = None
        self.skip_n = 0
        self.title: list[str] | None = None
        self.title_text: str | None = None
        self.text_chars = 0
        self.images = 0
        self.ids: set[str] = set()
        self.css: list[str] = []
        self.in_style = False

    # -- auxiliares --
    def _append(self, child: Child) -> None:
        self.stack[-1].children.append(child)

    def _clean_id(self, value: str | None) -> str | None:
        if not value:
            return None
        value = value.strip()
        if not _ID_OK.match(value) or value in self.ids:
            return None
        self.ids.add(value)
        return value

    def _close_frames_to(self, index: int) -> None:
        for frame in self.frames[index:]:
            if frame.count:
                del self.stack[-frame.count:]
        del self.frames[index:]

    def _implicit_close(self, target: str) -> None:
        for i in range(len(self.frames) - 1, -1, -1):
            frame = self.frames[i]
            if not frame.count:
                continue
            tag = self.stack[self._stack_index(i)].tag
            if target == "li" and tag == "li":
                self._close_frames_to(i)
                return
            if target != "li" and tag in P_LIKE:
                self._close_frames_to(i)
                return
            if tag in CONTAINERS:
                return

    def _stack_index(self, frame_index: int) -> int:
        """Índice, na pilha de nós, do primeiro nó aberto pelo frame `frame_index`."""
        pos = 1 + sum(f.count for f in self.frames[:frame_index])
        return pos

    def _wrappers(self, attrs: dict) -> list[str]:
        italic = bold = False
        style = attrs.get("style") or ""
        if style:
            italic = bool(_STYLE_ITALIC.search(style))
            bold = bool(_STYLE_BOLD.search(style))
        for cls in (attrs.get("class") or "").split():
            i, b = self.class_styles.get(cls, (False, False))
            italic, bold = italic or i, bold or b
        open_tags = {n.tag for n in self.stack}
        out = []
        if bold and not open_tags & {"b", "strong"}:
            out.append("b")
        if italic and not open_tags & {"i", "em"}:
            out.append("i")
        return out

    # -- eventos --
    def handle_starttag(self, tag, attrs):
        self._start(tag, attrs, void=tag in VOID)

    def handle_startendtag(self, tag, attrs):
        self._start(tag, attrs, void=True)

    def _start(self, tag, attr_list, void):
        tag = tag.lower()
        if self.skip_tag is not None:
            if tag == self.skip_tag and not void:
                self.skip_n += 1
            return
        if tag == "title" and self.title is None and self.title_text is None:
            if not void:
                self.title = []
            return
        if tag in DROP:
            if tag == "style" and not void:
                self.in_style = True
            if not void:
                self.skip_tag, self.skip_n = tag, 1
            return
        attrs = {k.lower(): (v or "") for k, v in attr_list}
        if tag in IMAGES:
            self.images += 1
            self._append(image_marker(attrs.get("alt")))
            return
        if tag in IGNORE:
            return
        if tag in ("br", "hr"):
            if tag == "hr":
                self._implicit_close("hr")
            self._append(Node(tag))
            return
        if void:
            # elemento vazio desconhecido (<a id="x"/>, <span/>): preserva só a âncora
            anchor = self._clean_id(attrs.get("id") or attrs.get("name"))
            if anchor:
                self._append(Node("a", {"id": anchor}))
            return

        target = tag if tag in KEEP else RENAME.get(tag)
        if len(self.stack) >= MAX_DEPTH or len(self.frames) >= MAX_FRAMES:
            self.ghost[tag] = self.ghost.get(tag, 0) + 1
            anchor = self._clean_id(attrs.get("id"))
            if anchor:
                self._append(Node("a", {"id": anchor}))
            return

        count = 0
        if target:
            if target in BLOCKS:
                self._implicit_close(target)
            node_attrs = {}
            anchor = self._clean_id(attrs.get("id") or (attrs.get("name") if target == "a" else None))
            if anchor:
                node_attrs["id"] = anchor
            if target == "a":
                href = attrs.get("href", "").strip()
                if href and len(href) <= MAX_HREF_LEN:
                    node_attrs["href"] = href
            node = Node(target, node_attrs)
            self._append(node)
            self.stack.append(node)
            count = 1
        else:
            anchor = self._clean_id(attrs.get("id"))
            if anchor:
                self._append(Node("a", {"id": anchor}))
        for wrap in self._wrappers(attrs):
            node = Node(wrap)
            self._append(node)
            self.stack.append(node)
            count += 1
        self.frames.append(_Frame(tag, count))

    def handle_endtag(self, tag):
        tag = tag.lower()
        if self.skip_tag is not None:
            if tag == self.skip_tag:
                self.skip_n -= 1
                if self.skip_n == 0:
                    self.skip_tag = None
                    self.in_style = False
            return
        if tag == "title" and self.title is not None:
            self.title_text = _WS.sub(" ", "".join(self.title)).strip() or None
            self.title = None
            return
        if self.ghost.get(tag):
            self.ghost[tag] -= 1
            return
        if tag in ("td", "th"):
            self._append(" ")
        for i in range(len(self.frames) - 1, -1, -1):
            if self.frames[i].tag == tag:
                self._close_frames_to(i)
                return

    def handle_data(self, data):
        if self.skip_tag is not None:
            if self.in_style:
                self.css.append(data)
            return
        if self.title is not None:
            self.title.append(data)
            return
        data = _WS.sub(" ", data)
        if not data:
            return
        self.text_chars += len(data.strip())
        self._append(data)

    def handle_unknown_decl(self, data):
        if data.startswith("CDATA["):
            self.handle_data(data[6:])


def parse_content(text: str, class_styles: dict[str, tuple[bool, bool]] | None = None) -> Content:
    builder = _ContentBuilder(class_styles or {})
    builder.feed(clean_xml_text(text))
    builder.close()
    body = builder.body
    _prune(body)
    _wrap_inline(body)
    heading = None
    for h in ("h1", "h2", "h3"):
        node = body.find(h)
        if node is not None and node.text().strip():
            heading = _WS.sub(" ", node.text()).strip()
            break
    return Content(body, builder.title_text, builder.text_chars, builder.images, heading, builder.css)


def _prune(root: Node) -> None:
    """Tira inline vazio (sem id) e junta textos vizinhos, sem recursão."""
    order: list[Node] = []
    stack = [root]
    while stack:
        node = stack.pop()
        order.append(node)
        stack.extend(c for c in node.children if isinstance(c, Node))
    for node in reversed(order):
        merged: list[Child] = []
        for child in node.children:
            if isinstance(child, Node) and child.tag in INLINE_DROPPABLE and not child.children \
                    and "id" not in child.attrs:
                continue
            if isinstance(child, str) and merged and isinstance(merged[-1], str):
                merged[-1] = merged[-1] + child
            else:
                merged.append(child)
        node.children = merged


WRAP_IN = {"#body", "div", "blockquote"}


def _wrap_inline(root: Node) -> None:
    """Texto e inline soltos em body/div/blockquote viram `<p>` (XHTML 1.1 exige bloco ali)."""
    stack = [root]
    while stack:
        node = stack.pop()
        stack.extend(c for c in node.children if isinstance(c, Node))
        if node.tag not in WRAP_IN:
            continue
        has_block = any(isinstance(c, Node) and c.tag in BLOCKS for c in node.children)
        if node.tag == "div" and not has_block:
            continue  # div só com inline: o aparelho trata como bloco; não precisa de <p> extra
        out: list[Child] = []
        run: list[Child] = []

        def flush() -> None:
            if any(isinstance(c, Node) or c.strip() for c in run):
                out.append(Node("p", {}, list(run)))
            else:
                out.extend(run)
            run.clear()

        for child in node.children:
            if isinstance(child, Node) and child.tag in BLOCKS:
                flush()
                out.append(child)
            else:
                run.append(child)
        flush()
        node.children = out


# --------------------------------------------------------------------------------------------------
# Escrita
# --------------------------------------------------------------------------------------------------

def escape_text(s: str) -> str:
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def escape_attr(s: str) -> str:
    return escape_text(s).replace('"', "&quot;")


SELF_CLOSING = {"br", "hr"}


def serialize(node: Child, out: list[str], rewrite: Callable[[str], str | None] | None = None) -> None:
    """XHTML bem-formado. `rewrite` traduz hrefs (None = remove o link)."""
    if isinstance(node, str):
        out.append(escape_text(node))
        return
    attrs = node.attrs
    if node.tag == "a" and rewrite is not None and "href" in attrs:
        new = rewrite(attrs["href"])
        attrs = {k: v for k, v in attrs.items() if k != "href"}
        if new:
            attrs["href"] = new
    if node.tag == "a" and not attrs:
        for child in node.children:
            serialize(child, out, rewrite)
        return
    attr_text = "".join(f' {k}="{escape_attr(v)}"' for k, v in attrs.items())
    if node.tag in SELF_CLOSING:
        out.append(f"<{node.tag}{attr_text}/>")
        return
    out.append(f"<{node.tag}{attr_text}>")
    for child in node.children:
        serialize(child, out, rewrite)
    out.append(f"</{node.tag}>")


# --------------------------------------------------------------------------------------------------
# Divisão de capítulos grandes
# --------------------------------------------------------------------------------------------------

def size_of(node: Child) -> int:
    """Tamanho aproximado (bytes UTF-8) do XHTML serializado, com cache por nó."""
    if isinstance(node, str):
        return len(escape_text(node).encode("utf-8"))
    if node._size is None:
        overhead = 2 * len(node.tag) + 5 + sum(len(k) + len(escape_attr(v).encode("utf-8")) + 4
                                               for k, v in node.attrs.items())
        node._size = overhead + sum(size_of(c) for c in node.children)
    return node._size


def _split_text(text: str, limit: int) -> list[str]:
    out: list[str] = []
    cur: list[str] = []
    cur_size = 0
    for token in re.split(r"(\s+)", text):
        if not token:
            continue
        t_size = size_of(token)
        if t_size > limit:  # palavra enorme sem espaço: corte duro, por caractere
            step = max(1, limit // 6)
            pieces = [token[i:i + step] for i in range(0, len(token), step)]
        else:
            pieces = [token]
        for piece in pieces:
            p_size = size_of(piece)
            if cur and cur_size + p_size > limit:
                out.append("".join(cur))
                cur, cur_size = [], 0
            cur.append(piece)
            cur_size += p_size
    if cur:
        out.append("".join(cur))
    return out


def _pieces(node: Child, limit: int) -> list[Child]:
    if size_of(node) <= limit:
        return [node]
    if isinstance(node, str):
        return list(_split_text(node, limit))
    if node.tag in SELF_CLOSING:
        return [node]
    inner = max(1024, limit - (size_of(Node(node.tag, node.attrs)) + 16))
    groups = pack([p for c in node.children for p in _pieces(c, inner)], inner)
    return [node.shell(g, i == 0) for i, g in enumerate(groups)]


def pack(children: list[Child], limit: int) -> list[list[Child]]:
    groups: list[list[Child]] = [[]]
    size = 0
    for child in children:
        s = size_of(child)
        if groups[-1] and size + s > limit:
            groups.append([])
            size = 0
        groups[-1].append(child)
        size += s
    return groups


def split_body(body: Node, limit: int) -> list[list[Child]]:
    """Divide o corpo em partes de até ~`limit` bytes, cortando entre blocos (e dentro deles, se preciso)."""
    if size_of(body) <= limit:
        return [body.children]
    pieces = [p for c in body.children for p in _pieces(c, limit)]
    return pack(pieces, limit)


def collect_ids(children: list[Child]) -> set[str]:
    ids: set[str] = set()
    stack = list(children)
    while stack:
        cur = stack.pop()
        if isinstance(cur, Node):
            if "id" in cur.attrs:
                ids.add(cur.attrs["id"])
            stack.extend(cur.children)
    return ids
