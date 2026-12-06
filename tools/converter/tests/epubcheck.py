"""Validação estrutural, independente do conversor, do EPUB que ele produz.

Usa só `zipfile` e `xml.etree` em modo estrito: o objetivo é conferir que o aparelho (expat, SAX) vai
conseguir ler o resultado, segundo os limites do ADR-0006.
"""
from __future__ import annotations

import io
import posixpath
import zipfile
from dataclasses import dataclass, field
from urllib.parse import unquote, urldefrag
from xml.etree import ElementTree as ET

NS = {
    "c": "urn:oasis:names:tc:opendocument:xmlns:container",
    "opf": "http://www.idpf.org/2007/opf",
    "dc": "http://purl.org/dc/elements/1.1/",
    "x": "http://www.w3.org/1999/xhtml",
    "ncx": "http://www.daisy.org/z3986/2005/ncx/",
}
ENTRY_MAX = 8 * 1024 * 1024   # ADR-0006 §2
RATIO_MAX = 100               # ADR-0006 §2
IMAGE_TYPES = ("image/jpeg", "image/png", "image/gif", "image/svg+xml", "image/webp")


@dataclass
class Epub:
    zf: zipfile.ZipFile
    opf_path: str
    opf: ET.Element
    version: str
    manifest: dict          # id -> (href completo, media-type, properties)
    spine: list             # hrefs completos
    toc_targets: list = field(default_factory=list)
    cover: str | None = None

    def read(self, name: str) -> bytes:
        return self.zf.read(name)

    def text(self) -> str:
        parts = []
        for href in self.spine:
            root = ET.fromstring(self.read(href))
            parts.append("".join(root.find("x:body", NS).itertext()))
        return "\n".join(parts)


def _resolve(base: str, href: str) -> str:
    path = unquote(urldefrag(href)[0])
    return posixpath.normpath(posixpath.join(posixpath.dirname(base), path))


def validate_epub(data: bytes) -> Epub:
    zf = zipfile.ZipFile(io.BytesIO(data))
    infos = zf.infolist()
    first = infos[0]
    assert first.filename == "mimetype", "mimetype tem de ser a primeira entrada"
    assert first.compress_type == zipfile.ZIP_STORED, "mimetype tem de ser STORED"
    assert not first.extra, "mimetype sem campo extra"
    assert zf.read("mimetype") == b"application/epub+zip"
    names = [i.filename for i in infos]
    assert len(names) == len(set(names)), "entradas duplicadas"
    for info in infos:
        assert info.flag_bits & 0x1 == 0, "entrada criptografada"
        assert info.compress_type in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)
        assert info.file_size <= ENTRY_MAX, f"{info.filename} passa de 8 MB"
        if info.compress_size:
            assert info.file_size / info.compress_size <= RATIO_MAX, f"{info.filename}: razão > 100:1"
        assert not info.filename.startswith(("/", "..")) and "\\" not in info.filename
        zf.read(info.filename)  # confere CRC
    assert zf.testzip() is None

    container = ET.fromstring(zf.read("META-INF/container.xml"))
    rootfile = container.find("c:rootfiles/c:rootfile", NS)
    opf_path = rootfile.get("full-path")
    assert rootfile.get("media-type") == "application/oebps-package+xml"
    opf = ET.fromstring(zf.read(opf_path))
    version = opf.get("version")
    assert version and version[0] in "23"
    uid = opf.get("unique-identifier")
    ids = [e for e in opf.iter(f"{{{NS['dc']}}}identifier") if e.get("id") == uid]
    assert ids and ids[0].text, "unique-identifier aponta para dc:identifier"
    assert opf.find("opf:metadata/dc:title", NS) is not None
    assert opf.find("opf:metadata/dc:language", NS) is not None

    manifest = {}
    for item in opf.find("opf:manifest", NS):
        href = _resolve(opf_path, item.get("href"))
        assert href in names, f"item do manifest ausente: {href}"
        manifest[item.get("id")] = (href, item.get("media-type"), item.get("properties") or "")
    spine_el = opf.find("opf:spine", NS)
    spine = []
    for ref in spine_el:
        assert ref.get("idref") in manifest, "itemref sem item"
        href, mt, _ = manifest[ref.get("idref")]
        assert mt == "application/xhtml+xml"
        spine.append(href)
    assert spine, "spine vazio"

    for href, mt, _ in manifest.values():
        if mt == "application/xhtml+xml":
            root = ET.fromstring(zf.read(href))  # bem-formado
            assert root.tag == f"{{{NS['x']}}}html"
            assert zf.read(href).startswith(b"<?xml"), "XHTML com declaração XML"
        assert mt not in ("text/css", "application/javascript", "text/javascript")
        assert "font" not in mt and not href.lower().endswith((".ttf", ".otf", ".woff", ".woff2"))

    epub = Epub(zf, opf_path, opf, version, manifest, spine)
    images = [(h, mt, p) for h, mt, p in manifest.values() if mt in IMAGE_TYPES]
    assert len(images) <= 1, "só a capa pode sobrar como imagem"
    if images:
        epub.cover = images[0][0]
        assert images[0][1] == "image/jpeg"
        meta = [m for m in opf.iter(f"{{{NS['opf']}}}meta") if m.get("name") == "cover"]
        cover_id = [i for i, v in manifest.items() if v[0] == epub.cover][0]
        assert meta and meta[0].get("content") == cover_id, "meta name=cover (EPUB 2)"
        if version.startswith("3"):
            assert "cover-image" in images[0][2]

    # sumário: NCX no EPUB 2, nav no EPUB 3; todos os destinos existem
    if version.startswith("2"):
        toc_id = spine_el.get("toc")
        ncx_href = manifest[toc_id][0]
        ncx = ET.fromstring(zf.read(ncx_href))
        for content in ncx.iter(f"{{{NS['ncx']}}}content"):
            epub.toc_targets.append(_resolve(ncx_href, content.get("src")))
    else:
        navs = [h for h, mt, p in manifest.values() if "nav" in p.split()]
        assert len(navs) == 1, "um documento nav"
        nav = ET.fromstring(zf.read(navs[0]))
        tocs = [n for n in nav.iter(f"{{{NS['x']}}}nav")
                if n.get("{http://www.idpf.org/2007/ops}type") == "toc"]
        assert tocs, 'nav epub:type="toc"'
        for a in tocs[0].iter(f"{{{NS['x']}}}a"):
            epub.toc_targets.append(_resolve(navs[0], a.get("href")))
    assert epub.toc_targets, "sumário com pelo menos uma entrada"
    for target in epub.toc_targets:
        assert target in spine, f"sumário aponta para fora do spine: {target}"
    return epub


def jpeg_info(data: bytes) -> tuple[int, int, bool]:
    """(largura, altura, progressivo) lendo os marcadores SOF do JPEG."""
    assert data[:2] == b"\xff\xd8"
    i = 2
    while i < len(data):
        assert data[i] == 0xFF
        marker = data[i + 1]
        length = int.from_bytes(data[i + 2:i + 4], "big")
        if marker in (0xC0, 0xC1, 0xC2):
            h = int.from_bytes(data[i + 5:i + 7], "big")
            w = int.from_bytes(data[i + 7:i + 9], "big")
            return w, h, marker == 0xC2
        i += 2 + length
    raise AssertionError("JPEG sem SOF")
