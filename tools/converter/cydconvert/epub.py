"""EPUB de entrada → EPUB otimizado para o aparelho (ADR-0008 §2, limites do ADR-0006).

O livro é lido de forma tolerante e reescrito do zero: `mimetype` STORED na frente, `container.xml`,
um OPF limpo, capítulos XHTML bem-formados em UTF-8 só com os elementos do RF-14, sumário (NCX no EPUB 2,
nav no EPUB 3) e, no máximo, uma imagem: a capa em JPEG baseline. Livros com DRM são recusados; o
conversor nunca tenta remover DRM.
"""
from __future__ import annotations

import hashlib
import io
import posixpath
import re
import uuid
import zipfile
import zlib
from dataclasses import dataclass, field
from urllib.parse import unquote, urldefrag

from . import cover as cover_mod
from .markup import (
    Node, collect_ids, css_class_styles, decode_markup, escape_attr, escape_text, parse_content,
    parse_raw, serialize, split_body,
)

DRM_MESSAGE = "Livro protegido por DRM — não suportado"
# Ofuscação de fonte (IDPF e Adobe) não é DRM: o aparelho ignora fontes embutidas (ADR-0006 §9).
FONT_OBFUSCATION = {"http://www.idpf.org/2008/embedding", "http://ns.adobe.com/pdf/enc#RC"}

MAX_SOURCE_ENTRY = 16 * 1024 * 1024   # leitura no PC; acima disso a entrada é tratada como zip bomb
DEVICE_ENTRY_MAX = 8 * 1024 * 1024    # ADR-0006 §2: tamanho descomprimido máximo por entrada
DEVICE_RATIO_MAX = 100                # ADR-0006 §2: taxa de compressão máxima
DEFAULT_MAX_CHAPTER = 256 * 1024      # PR-05: capítulos típicos têm até 200 KB de XHTML
FIXED_DATE = (1980, 1, 1, 0, 0, 0)
DEFAULT_MODIFIED = "2000-01-01T00:00:00Z"

XHTML_TYPES = {"application/xhtml+xml", "text/html", "application/x-dtbook+xml"}
IMAGE_EXT = (".jpg", ".jpeg", ".png", ".gif", ".webp", ".bmp")


class BookSkipped(Exception):
    """Livro ignorado de propósito (DRM, formato não suportado)."""


class BookError(Exception):
    """Livro ilegível (ZIP corrompido, sem OPF, sem capítulos…)."""


@dataclass
class EpubOptions:
    cover_size: tuple[int, int] = cover_mod.DEFAULT_COVER_SIZE
    max_chapter_bytes: int = DEFAULT_MAX_CHAPTER
    keep_cover: bool = True


@dataclass
class EpubResult:
    data: bytes
    title: str
    authors: list[str]
    version: str
    chapters: int
    warnings: list[str] = field(default_factory=list)


@dataclass
class _Doc:
    src: str
    parts: list
    title: str | None
    heading: str | None
    files: list[str] = field(default_factory=list)
    id_file: dict[str, str] = field(default_factory=dict)


@dataclass
class _TocEntry:
    label: str
    src: str
    fragment: str
    level: int


@dataclass
class _Book:
    version: str
    title: str
    authors: list[str]
    language: str
    identifier: str
    modified: str
    docs: list[_Doc]
    toc: list[_TocEntry]
    cover: bytes | None
    warnings: list[str]


# --------------------------------------------------------------------------------------------------
# ZIP de entrada
# --------------------------------------------------------------------------------------------------

class _EntryProblem(Exception):
    pass


def _norm(path: str) -> str | None:
    """Caminho dentro do container, ou None se escapa da raiz (path traversal, caso d14)."""
    path = path.replace("\\", "/")
    if not path or path.startswith("/") or re.match(r"^[A-Za-z]:", path):
        return None
    norm = posixpath.normpath(path)
    if norm == ".." or norm.startswith("../") or norm == ".":
        return None
    return norm


def _resolve(base_file: str, href: str) -> tuple[str | None, str]:
    path, frag = urldefrag(href.strip())
    if not path:
        return base_file, unquote(frag)
    return _norm(posixpath.join(posixpath.dirname(base_file), unquote(path))), unquote(frag)


class _Zip:
    def __init__(self, data: bytes):
        if not data:
            raise BookError("arquivo vazio (0 byte)")
        try:
            self.zf = zipfile.ZipFile(io.BytesIO(data))
            infos = self.zf.infolist()
        except Exception as exc:  # noqa: BLE001
            raise BookError(f"não é um ZIP válido: EPUB corrompido ou truncado ({_short(exc)})") from None
        self.index: dict[str, zipfile.ZipInfo] = {}
        self.folded: dict[str, zipfile.ZipInfo] = {}
        for info in infos:
            if info.is_dir():
                continue
            norm = _norm(info.filename)
            if norm is None:
                continue
            self.index.setdefault(norm, info)
            self.folded.setdefault(norm.casefold(), info)
        if not self.index:
            raise BookError("ZIP vazio")
        if any(i.flag_bits & 0x1 for i in self.index.values()):
            raise BookError("ZIP com senha/criptografia: não suportado")

    def find(self, path: str | None) -> zipfile.ZipInfo | None:
        if path is None:
            return None
        return self.index.get(path) or self.folded.get(path.casefold())

    def read(self, path: str | None, limit: int = MAX_SOURCE_ENTRY) -> bytes:
        info = self.find(path)
        if info is None:
            raise _EntryProblem("ausente no ZIP")
        if info.file_size > limit:
            raise _EntryProblem(f"grande demais (> {limit // (1024 * 1024)} MB descomprimidos)")
        try:
            with self.zf.open(info) as f:
                data = f.read(limit + 1)
                if len(data) > limit:
                    raise _EntryProblem(f"grande demais (> {limit // (1024 * 1024)} MB descomprimidos)")
                f.read(1)  # força a conferência do CRC no fim
            return data
        except _EntryProblem:
            raise
        except NotImplementedError:
            raise _EntryProblem("método de compressão não suportado") from None
        except zipfile.BadZipFile as exc:
            raise _EntryProblem("CRC-32 errado (corrompido)" if "CRC" in str(exc) else "corrompido") from None
        except Exception as exc:  # noqa: BLE001
            raise _EntryProblem(f"ilegível ({_short(exc)})") from None


def _short(exc: Exception) -> str:
    text = str(exc).strip() or type(exc).__name__
    return text[:80]


# --------------------------------------------------------------------------------------------------
# Leitura do livro
# --------------------------------------------------------------------------------------------------

def _check_drm(z: _Zip) -> None:
    if z.find("META-INF/sinf.xml") is not None:  # Apple FairPlay
        raise BookSkipped(DRM_MESSAGE)
    if z.find("META-INF/encryption.xml") is None:
        return
    try:
        root = parse_raw(z.read("META-INF/encryption.xml"))
    except _EntryProblem:
        raise BookSkipped(DRM_MESSAGE) from None
    if any(True for _ in root.find_all("encryptedkey")):
        raise BookSkipped(DRM_MESSAGE)
    for data in root.find_all("encrypteddata"):
        method = data.find("encryptionmethod")
        algorithm = (method.get("algorithm") or "").strip() if method is not None else ""
        if algorithm not in FONT_OBFUSCATION:
            raise BookSkipped(DRM_MESSAGE)


def _find_opf(z: _Zip, warnings: list[str]) -> str:
    reason = "sem META-INF/container.xml"
    if z.find("META-INF/container.xml") is not None:
        reason = "container.xml quebrado"
        try:
            root = parse_raw(z.read("META-INF/container.xml"))
            rootfiles = list(root.find_all("rootfile"))
            rootfiles.sort(key=lambda n: n.get("media-type") != "application/oebps-package+xml")
            for rf in rootfiles:
                path = _norm(unquote(rf.get("full-path") or ""))
                if z.find(path) is not None:
                    return path
                reason = "container.xml aponta para um OPF inexistente"
        except _EntryProblem as exc:
            reason = f"container.xml {exc}"
    opfs = sorted(n for n in z.index if n.lower().endswith(".opf"))
    if len(opfs) == 1:
        warnings.append(f"{reason}; usado o único OPF do ZIP ({opfs[0]})")
        return opfs[0]
    raise BookError(f"{reason}; " + ("nenhum OPF no ZIP" if not opfs else "vários OPF no ZIP"))


def _clean(text: str | None) -> str:
    return re.sub(r"\s+", " ", text or "").strip()


def _lang(value: str) -> str:
    value = _clean(value)
    return value if re.fullmatch(r"[A-Za-z]{1,8}(-[A-Za-z0-9]{1,8})*", value) else "und"


def _read_book(data: bytes, name: str, options: EpubOptions) -> _Book:
    warnings: list[str] = []
    z = _Zip(data)
    _check_drm(z)
    opf_path = _find_opf(z, warnings)
    try:
        opf = parse_raw(z.read(opf_path, limit=4 * 1024 * 1024))
    except _EntryProblem as exc:
        raise BookError(f"OPF {exc}") from None

    package = opf.find("package")
    version = "3.0" if package is not None and (package.get("version") or "").strip().startswith("3") else "2.0"
    stem = re.sub(r"\.epub$", "", posixpath.basename(name.replace("\\", "/")), flags=re.I)
    title = next((_clean(n.text()) for n in opf.find_all("title") if _clean(n.text())), "") or stem
    authors = [a for a in (_clean(n.text()) for n in opf.find_all("creator")) if a]
    lang_node = opf.find("language")
    language = _lang(lang_node.text() if lang_node is not None else "")
    uid = package.get("unique-identifier") if package is not None else None
    identifiers = list(opf.find_all("identifier"))
    ident = next((_clean(n.text()) for n in identifiers if uid and n.get("id") == uid and _clean(n.text())), "")
    ident = ident or next((_clean(n.text()) for n in identifiers if _clean(n.text())), "")
    ident = ident or f"urn:uuid:{uuid.UUID(bytes=hashlib.sha1(data).digest()[:16], version=5)}"
    modified = DEFAULT_MODIFIED
    cover_meta = None
    for meta in opf.find_all("meta"):
        if meta.get("name") == "cover":
            cover_meta = (meta.get("content") or "").strip()
        if meta.get("property") == "dcterms:modified":
            value = _clean(meta.text())
            if re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ", value):
                modified = value

    # manifesto
    items: dict[str, dict] = {}
    order: list[str] = []
    escaped = 0
    for item in opf.find_all("item"):
        item_id, href = item.get("id"), item.get("href")
        if not item_id or not href or item_id in items:
            continue
        path, _ = _resolve(opf_path, href)
        if path is None:
            escaped += 1
            continue
        items[item_id] = {"path": path, "type": (item.get("media-type") or "").strip().lower(),
                          "props": (item.get("properties") or "").split()}
        order.append(item_id)
    if escaped:
        warnings.append(f"{escaped} item(ns) do manifest fora do container ignorado(s)")
    nav_id = next((i for i in order if "nav" in items[i]["props"]), None)

    # spine
    spine = opf.find("spine")
    spine_ids: list[str] = []
    bad_refs = 0
    for ref in (spine.find_all("itemref") if spine is not None else []):
        idref = ref.get("idref")
        if idref in items and items[idref]["type"] in XHTML_TYPES:
            if idref not in spine_ids:
                spine_ids.append(idref)
        else:
            bad_refs += 1
    if bad_refs:
        warnings.append(f"{bad_refs} item(ns) do spine inválido(s) ignorado(s)")
    if not spine_ids:
        spine_ids = [i for i in order if items[i]["type"] in XHTML_TYPES and i != nav_id]
        if spine_ids:
            warnings.append("spine ausente ou vazio: usada a ordem do manifest")
    if not spine_ids:
        raise BookError("livro sem capítulos (spine vazio)")

    # estilos de ênfase por classe (CSS do livro)
    css = []
    for i in order:
        if items[i]["type"] == "text/css":
            try:
                css.append(z.read(items[i]["path"], limit=1024 * 1024).decode("utf-8", "replace"))
            except _EntryProblem:
                pass
    styles = css_class_styles("\n".join(css))

    docs = _build_docs(z, [items[i]["path"] for i in spine_ids], styles, options, warnings)
    if not docs:
        raise BookError("nenhum capítulo legível")

    toc = _read_toc(z, version, items, order, nav_id, spine, warnings)
    cover = _read_cover(z, opf, items, order, cover_meta, opf_path, options, warnings)
    return _Book(version, title, authors, language, ident, modified, docs, toc, cover, warnings)


def _build_docs(z: _Zip | None, srcs: list[str], styles: dict, options: EpubOptions,
                warnings: list[str], raw_docs: dict[str, bytes] | None = None) -> list[_Doc]:
    docs: list[_Doc] = []
    for src in srcs:
        label = posixpath.basename(src)
        try:
            raw = raw_docs[src] if raw_docs is not None else z.read(src)
        except _EntryProblem as exc:
            warnings.append(f"capítulo {label} {exc}: pulado")
            continue
        if not raw.strip():
            warnings.append(f"capítulo {label} vazio: pulado")
            continue
        text, warn = decode_markup(raw)
        if warn:
            warnings.append(f"capítulo {label}: {warn}")
        inline_css = "\n".join(re.findall(r"<style[^>]*>(.*?)</style>", text[:200000], re.S | re.I))
        doc_styles = {**styles, **css_class_styles(inline_css)} if inline_css else styles
        content = parse_content(text, doc_styles)
        if content.text_chars == 0:
            if not content.images:
                warnings.append(f"capítulo {label} sem texto: pulado")
            continue  # página só com imagem (capa, gravura): as imagens do texto saem (P-04)
        parts = split_body(content.body, options.max_chapter_bytes)
        docs.append(_Doc(src, parts, content.title, content.heading))
    return docs


def _read_toc(z: _Zip, version: str, items: dict, order: list[str], nav_id: str | None,
              spine: Node | None, warnings: list[str]) -> list[_TocEntry]:
    ncx_id = spine.get("toc") if spine is not None else None
    if ncx_id not in items:
        ncx_id = next((i for i in order if items[i]["type"] == "application/x-dtbncx+xml"), None)
    readers = [(nav_id, _parse_nav), (ncx_id, _parse_ncx)]
    if version.startswith("2"):
        readers.reverse()
    for item_id, reader in readers:
        if item_id is None:
            continue
        path = items[item_id]["path"]
        try:
            entries = reader(parse_raw(z.read(path, limit=4 * 1024 * 1024)), path)
        except _EntryProblem:
            entries = []
        if entries:
            return entries
    return []


def _parse_nav(root: Node, base: str) -> list[_TocEntry]:
    navs = list(root.find_all("nav"))
    if not navs:
        return []
    toc = next((n for n in navs if "toc" in (n.get("epub:type") or "").split()), navs[0])
    entries: list[_TocEntry] = []
    stack = [(toc, 0)]
    while stack:
        node, level = stack.pop()
        if node.tag == "a" and node.get("href"):
            path, frag = _resolve(base, node.get("href"))
            if path:
                entries.append(_TocEntry(_clean(node.text()), path, frag, level))
            continue
        child_level = level + 1 if node.tag == "ol" else level
        stack.extend((c, child_level) for c in reversed(node.children) if isinstance(c, Node))
    return entries


def _parse_ncx(root: Node, base: str) -> list[_TocEntry]:
    nav_map = root.find("navmap")
    if nav_map is None:
        return []
    entries: list[_TocEntry] = []
    stack = [(c, 0) for c in reversed(nav_map.children) if isinstance(c, Node) and c.tag == "navpoint"]
    while stack:
        point, level = stack.pop()
        label_node = next((c for c in point.children if isinstance(c, Node) and c.tag == "navlabel"), None)
        content = next((c for c in point.children if isinstance(c, Node) and c.tag == "content"), None)
        if content is not None and content.get("src"):
            path, frag = _resolve(base, content.get("src"))
            if path:
                entries.append(_TocEntry(_clean(label_node.text() if label_node else ""), path, frag, level))
        stack.extend((c, level + 1) for c in reversed(point.children)
                     if isinstance(c, Node) and c.tag == "navpoint")
    return entries


def _is_image(item: dict) -> bool:
    return item["type"].startswith("image/") or item["path"].lower().endswith(IMAGE_EXT)


def _read_cover(z: _Zip, opf: Node, items: dict, order: list[str], cover_meta: str | None, opf_path: str,
                options: EpubOptions, warnings: list[str]) -> bytes | None:
    if not options.keep_cover:
        return None
    candidates: list[str] = []
    candidates += [items[i]["path"] for i in order if "cover-image" in items[i]["props"]]
    if cover_meta:
        if cover_meta in items:
            candidates.append(items[cover_meta]["path"])
        else:  # alguns livros põem o href no lugar do id
            path, _ = _resolve(opf_path, cover_meta)
            if path:
                candidates.append(path)
    for ref in opf.find_all("reference"):
        if (ref.get("type") or "").lower() in ("cover", "coverimage") and ref.get("href"):
            path, _ = _resolve(opf_path, ref.get("href"))
            if path and path.lower().endswith(IMAGE_EXT):
                candidates.append(path)
            elif path:
                try:
                    page = parse_raw(z.read(path, limit=1024 * 1024))
                    img = page.find("img") or page.find("image")
                    src = img and (img.get("src") or img.get("xlink:href") or img.get("href"))
                    if src:
                        candidates.append(_resolve(path, src)[0])
                except _EntryProblem:
                    pass
    candidates += [items[i]["path"] for i in order
                   if _is_image(items[i]) and "cover" in (i + items[i]["path"]).lower()]
    seen = set()
    for path in candidates:
        if not path or path in seen:
            continue
        seen.add(path)
        try:
            raw = z.read(path, limit=32 * 1024 * 1024)
        except _EntryProblem as exc:
            warnings.append(f"capa {exc}: removida")
            continue
        jpeg, warn = cover_mod.make_cover(raw, options.cover_size)
        if warn:
            warnings.append(warn)
        if jpeg:
            return jpeg
        if cover_mod.Image is None:
            return None
    return None


# --------------------------------------------------------------------------------------------------
# Escrita
# --------------------------------------------------------------------------------------------------

def _xhtml_doc(version: str, lang: str, title: str, body: str) -> str:
    if version.startswith("3"):
        head = ('<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE html>\n'
                f'<html xmlns="http://www.w3.org/1999/xhtml" xml:lang="{lang}" lang="{lang}">\n')
    else:
        head = ('<?xml version="1.0" encoding="utf-8"?>\n'
                '<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.1//EN" '
                '"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd">\n'
                f'<html xmlns="http://www.w3.org/1999/xhtml" xml:lang="{lang}">\n')
    return f"{head}<head>\n<title>{escape_text(title)}</title>\n</head>\n<body>\n{body}\n</body>\n</html>\n"


_SCHEME = re.compile(r"^([a-zA-Z][a-zA-Z0-9+.-]*):")


def _assign_files(docs: list[_Doc]) -> None:
    n = 0
    for doc in docs:
        doc.files = []
        for part in doc.parts:
            n += 1
            fname = f"text/c{n:04d}.xhtml"
            doc.files.append(fname)
            for ident in collect_ids(part):
                doc.id_file.setdefault(ident, fname)


def _toc_tree(book: _Book) -> list[tuple[str, str, int]]:
    """(rótulo, href relativo a OEBPS/, nível) com níveis normalizados."""
    by_src = {d.src: d for d in book.docs}
    out: list[tuple[str, str, int]] = []
    for e in book.toc:
        doc = by_src.get(e.src)
        if doc is None:
            continue
        href = doc.id_file.get(e.fragment, doc.files[0]) + (f"#{e.fragment}" if e.fragment in doc.id_file else "")
        out.append((e.label, href, e.level))
    if not out:
        for i, doc in enumerate(book.docs, 1):
            out.append((doc.heading or doc.title or f"Capítulo {i}", doc.files[0], 0))
    normalized: list[tuple[str, str, int]] = []
    prev = -1
    base = min(level for _, _, level in out)
    for i, (label, href, level) in enumerate(out, 1):
        level = min(level - base, prev + 1, 5)
        normalized.append((label or f"Capítulo {i}", href, level))
        prev = level
    return normalized


def _nav(book: _Book, toc: list[tuple[str, str, int]]) -> str:
    out = ['<nav epub:type="toc" id="toc">\n<h1>Sumário</h1>\n<ol>']
    level = 0
    open_li = False
    for label, href, lv in toc:
        if lv > level:
            out.append("<ol>" * (lv - level))
        else:
            if open_li:
                out.append("</li>")
            for _ in range(level - lv):
                out.append("</ol></li>")
        out.append(f'\n<li><a href="{escape_attr(href)}">{escape_text(label)}</a>')
        open_li = True
        level = lv
    if open_li:
        out.append("</li>")
    out.append("</ol></li>" * level)
    out.append("\n</ol>\n</nav>")
    doc = _xhtml_doc("3.0", book.language, "Sumário", "".join(out))
    return doc.replace('<html xmlns="http://www.w3.org/1999/xhtml"',
                       '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"', 1)


def _ncx(book: _Book, toc: list[tuple[str, str, int]]) -> str:
    out = []
    depth = max(lv for _, _, lv in toc) + 1
    stack: list[int] = []
    for i, (label, href, lv) in enumerate(toc, 1):
        while stack and stack[-1] >= lv:
            out.append("</navPoint>")
            stack.pop()
        out.append(f'<navPoint id="np{i}" playOrder="{i}"><navLabel><text>{escape_text(label)}</text></navLabel>'
                   f'<content src="{escape_attr(href)}"/>')
        stack.append(lv)
    out.extend("</navPoint>" for _ in stack)
    return ('<?xml version="1.0" encoding="utf-8"?>\n'
            '<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">\n<head>\n'
            f'<meta name="dtb:uid" content="{escape_attr(book.identifier)}"/>\n'
            f'<meta name="dtb:depth" content="{depth}"/>\n'
            '<meta name="dtb:totalPageCount" content="0"/>\n<meta name="dtb:maxPageNumber" content="0"/>\n'
            f'</head>\n<docTitle><text>{escape_text(book.title)}</text></docTitle>\n'
            f'<navMap>\n{"".join(out)}\n</navMap>\n</ncx>\n')


def _opf(book: _Book, part_files: list[str]) -> str:
    epub3 = book.version.startswith("3")
    meta = [f'<dc:identifier id="bookid">{escape_text(book.identifier)}</dc:identifier>',
            f"<dc:title>{escape_text(book.title)}</dc:title>"]
    meta += [f"<dc:creator>{escape_text(a)}</dc:creator>" for a in book.authors]
    meta.append(f"<dc:language>{book.language}</dc:language>")
    if epub3:
        meta.append(f'<meta property="dcterms:modified">{book.modified}</meta>')
    if book.cover:
        meta.append('<meta name="cover" content="cover-image"/>')
    manifest = []
    if epub3:
        manifest.append('<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>')
    else:
        manifest.append('<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>')
    for f in part_files:
        manifest.append(f'<item id="{f[5:-6]}" href="{f}" media-type="application/xhtml+xml"/>')
    if book.cover:
        props = ' properties="cover-image"' if epub3 else ""
        manifest.append(f'<item id="cover-image" href="images/cover.jpg" media-type="image/jpeg"{props}/>')
    spine_attr = "" if epub3 else ' toc="ncx"'
    spine = "".join(f'\n    <itemref idref="{f[5:-6]}"/>' for f in part_files)
    nl = "\n    "
    return ('<?xml version="1.0" encoding="utf-8"?>\n'
            f'<package xmlns="http://www.idpf.org/2007/opf" version="{book.version}" unique-identifier="bookid">\n'
            '  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:opf="http://www.idpf.org/2007/opf">\n'
            f"    {nl.join(meta)}\n  </metadata>\n"
            f"  <manifest>\n    {nl.join(manifest)}\n  </manifest>\n"
            f"  <spine{spine_attr}>{spine}\n  </spine>\n</package>\n")


def _container() -> str:
    return ('<?xml version="1.0" encoding="utf-8"?>\n'
            '<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">\n'
            '  <rootfiles>\n'
            '    <rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/>\n'
            '  </rootfiles>\n</container>\n')


def _rewriter(doc: _Doc, by_src: dict[str, _Doc]):
    def rewrite(href: str) -> str | None:
        m = _SCHEME.match(href)
        if m:
            return href if m.group(1).lower() in ("http", "https", "mailto") else None
        path, frag = _resolve(doc.src, href)
        target = by_src.get(path) if path else None
        if target is None:
            return None
        if frag and frag in target.id_file:
            return f"{posixpath.basename(target.id_file[frag])}#{frag}"
        return posixpath.basename(target.files[0])
    return rewrite


def _zip_entry(zf: zipfile.ZipFile, name: str, data: bytes, force_store: bool = False) -> None:
    info = zipfile.ZipInfo(name, date_time=FIXED_DATE)
    info.create_system = 0
    info.external_attr = 0
    compress = not force_store and len(data) > 0
    if compress:
        packed = zlib.compressobj(9, zlib.DEFLATED, -15)
        size = len(packed.compress(data) + packed.flush())
        # ADR-0006 §2: o aparelho recusa entrada com razão acima de 100:1; nesse caso vai sem compressão.
        compress = size < len(data) and len(data) / max(size, 1) <= DEVICE_RATIO_MAX - 1
    info.compress_type = zipfile.ZIP_DEFLATED if compress else zipfile.ZIP_STORED
    zf.writestr(info, data, compresslevel=9 if compress else None)


def _write_book(book: _Book) -> bytes:
    _assign_files(book.docs)
    by_src = {d.src: d for d in book.docs}
    toc = _toc_tree(book)
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as zf:
        _zip_entry(zf, "mimetype", b"application/epub+zip", force_store=True)
        _zip_entry(zf, "META-INF/container.xml", _container().encode("utf-8"))
        part_files = [f for d in book.docs for f in d.files]
        _zip_entry(zf, "OEBPS/content.opf", _opf(book, part_files).encode("utf-8"))
        if book.version.startswith("3"):
            _zip_entry(zf, "OEBPS/nav.xhtml", _nav(book, toc).encode("utf-8"))
        else:
            _zip_entry(zf, "OEBPS/toc.ncx", _ncx(book, toc).encode("utf-8"))
        for doc in book.docs:
            rewrite = _rewriter(doc, by_src)
            for fname, part in zip(doc.files, doc.parts):
                out: list[str] = []
                for child in part:
                    serialize(child, out, rewrite)
                xhtml = _xhtml_doc(book.version, book.language, doc.title or book.title, "".join(out).strip())
                data = xhtml.encode("utf-8")
                if len(data) > DEVICE_ENTRY_MAX:  # não deve acontecer com a divisão; trava de segurança
                    raise BookError(f"capítulo acima de 8 MB mesmo após a divisão ({fname})")
                _zip_entry(zf, f"OEBPS/{fname}", data)
        if book.cover:
            _zip_entry(zf, "OEBPS/images/cover.jpg", book.cover)
    return buf.getvalue()


# --------------------------------------------------------------------------------------------------
# API
# --------------------------------------------------------------------------------------------------

def optimize_epub(data: bytes, name: str, options: EpubOptions | None = None) -> EpubResult:
    """Converte um EPUB. Levanta `BookSkipped` (DRM) ou `BookError` (ilegível), sempre com o motivo."""
    options = options or EpubOptions()
    book = _read_book(data, name, options)
    out = _write_book(book)
    return EpubResult(out, book.title, book.authors, book.version, sum(len(d.files) for d in book.docs),
                      book.warnings)


def html_to_epub(data: bytes, name: str, options: EpubOptions | None = None) -> EpubResult:
    """Um arquivo HTML vira um EPUB 3 de um capítulo (dividido se for grande)."""
    options = options or EpubOptions()
    warnings: list[str] = []
    stem = re.sub(r"\.x?html?$", "", posixpath.basename(name.replace("\\", "/")), flags=re.I)
    text, _ = decode_markup(data)
    title = _clean(parse_content(text[:65536]).title) or stem
    docs = _build_docs(None, ["index.html"], {}, options, warnings, raw_docs={"index.html": data})
    if not docs:
        raise BookError("HTML sem texto")
    ident = f"urn:uuid:{uuid.UUID(bytes=hashlib.sha1(data).digest()[:16], version=5)}"
    lang_m = re.search(r"<html[^>]*\blang\s*=\s*[\"']([^\"']+)", text[:4096], re.I)
    book = _Book("3.0", title, [], _lang(lang_m.group(1)) if lang_m else "und", ident, DEFAULT_MODIFIED,
                 docs, [], None, warnings)
    out = _write_book(book)
    return EpubResult(out, title, [], "3.0", sum(len(d.files) for d in docs), warnings)
