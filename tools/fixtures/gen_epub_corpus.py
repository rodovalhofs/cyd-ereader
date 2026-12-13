#!/usr/bin/env python3
"""Gera o corpus de EPUBs de teste em test/fixtures/epub/ (RNF-06, RF-13 a RF-20).

Somente biblioteca padrão (Python 3.12). Determinístico e idempotente:
- datas fixas nos cabeçalhos ZIP; nada de relógio, nada de aleatoriedade sem semente;
- o ZIP é montado byte a byte por um escritor próprio (não usa zipfile para escrever),
  para permitir os defeitos de propósito (CRC errado, data descriptor, Zip64 etc.);
- arquivos .epub antigos que não estão mais na lista de casos são apagados.

Também gera test/fixtures/epub/MANIFEST.md (legível) e manifest.json (para testes
automatizados no PC), ambos a partir da mesma tabela de casos.

Uso:  python -I tools/fixtures/gen_epub_corpus.py

Todo o texto, as imagens e o código deste arquivo foram produzidos pelo projeto e são
distribuídos sob a licença do repositório (GPL-3.0). Ver test/fixtures/README.md.
"""

from __future__ import annotations

import hashlib
import json
import pathlib
import random
import struct
import sys
import urllib.parse
import zipfile
import zlib
from dataclasses import dataclass, field
from typing import Callable

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "test" / "fixtures" / "epub"

ABRIR = "ABRIR"
DEGRADADO = "DEGRADADO"
REJEITAR = "REJEITAR"

MSG_ERRO = "Não foi possível abrir este livro"
MSG_DRM = "Livro protegido por DRM — não suportado"

# ===========================================================================
# Texto original do projeto (português), usado nos capítulos
# ===========================================================================
PARAGRAPHS = [
    "O farol da ilha do Mel acendia-se sempre às seis e meia, com a pontualidade de um funcionário "
    "público exemplar. Dona Benedita, que morava na casa logo abaixo, dizia que acertava o relógio "
    "por ele — e o relógio dela nunca atrasou.",
    "Naquela manhã de agosto, porém, o céu amanheceu tão carregado que o faroleiro, seu Anísio, "
    "resolveu acender a lanterna mais cedo. Foi a primeira vez em trinta anos que alguém viu a luz "
    "girar antes do almoço.",
    "“Isso é sinal de mau tempo”, sentenciou a vizinha, fechando as janelas uma a uma. “Quando o "
    "farol erra a hora, o mar já decidiu alguma coisa.”",
    "Os pescadores riram, mas recolheram as redes. No fim da tarde, quando a chuva chegou de lado, "
    "trazida por um vento que arrancava telhas e dobrava coqueiros, ninguém mais ria: estavam todos "
    "em terra, secos e a salvo, graças à superstição de uma velha e à prudência de um faroleiro.",
    "Anos depois, já aposentado, seu Anísio contava a história aos netos com pequenas variações. Às "
    "vezes era um navio que se salvava; às vezes, uma baleia que encalhava na praia; mas o farol "
    "aceso antes do almoço estava sempre lá, firme, no centro da narrativa.",
    "A memória, afinal, não é um arquivo: é uma conversa que mantemos com o passado, e cada vez que "
    "a retomamos mudamos um pouco as palavras… sem mudar, quase nunca, o sentido.",
    "Quanto a dona Benedita, nunca admitiu ter acertado a previsão por acaso. “Acaso não existe”, "
    "repetia, enquanto passava o café. “O que existe é gente que presta atenção e gente que não presta.”",
    "E o farol, indiferente a tudo isso, continuou a girar sua luz sobre o mar, noite após noite, "
    "como se nada no mundo fosse mais importante do que avisar aos barcos onde fica a terra.",
]

FIXED_UUID = "urn:uuid:3f1c9a2e-0000-4000-8000-c7d0e7ead001"
MODIFIED = "2026-01-01T00:00:00Z"

# ===========================================================================
# Imagens geradas (PNG e JPEG baseline) — só stdlib
# ===========================================================================


def png_chunk(kind: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def make_png(w: int, h: int) -> bytes:
    """PNG RGB 8 bits com um gradiente simples (capa de teste)."""
    rows = []
    for y in range(h):
        row = bytearray([0])  # filtro None
        for x in range(w):
            row += bytes((40 + (x * 200) // max(1, w - 1), 60, 80 + (y * 160) // max(1, h - 1)))
        rows.append(bytes(row))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr)
            + png_chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + png_chunk(b"IEND", b""))


def make_png_huge_header() -> bytes:
    """PNG cujo IHDR declara 30000x30000 px, mas com IDAT minúsculo (só 1 linha)."""
    w = h = 30000
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    idat = zlib.compress(b"\x00" + b"\x80" * 30, 9)
    return b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", idat) + png_chunk(b"IEND", b"")


def _huff_codes(bits: list[int], vals: list[int]) -> dict[int, tuple[int, int]]:
    codes: dict[int, tuple[int, int]] = {}
    code = 0
    k = 0
    for length in range(1, 17):
        for _ in range(bits[length - 1]):
            codes[vals[k]] = (code, length)
            code += 1
            k += 1
        code <<= 1
    return codes


_DC_BITS = [0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0]  # tabela DC de luminância padrão
_DC_VALS = list(range(12))
_AC_BITS = [0, 1] + [0] * 14  # tabela AC mínima: só o símbolo EOB (0x00), código "00"
_AC_VALS = [0x00]


def make_jpeg(w: int, h: int, declared_w: int | None = None, declared_h: int | None = None) -> bytes:
    """JPEG baseline, 1 componente (tons de cinza), só coeficientes DC.

    Cada bloco 8x8 tem um tom uniforme, formando um xadrez em degradê. w e h devem ser
    múltiplos de 8. declared_w/declared_h permitem mentir no SOF0 (caso de teste).
    """
    assert w % 8 == 0 and h % 8 == 0
    dc_codes = _huff_codes(_DC_BITS, _DC_VALS)
    ac_codes = _huff_codes(_AC_BITS, _AC_VALS)

    def seg(marker: int, payload: bytes) -> bytes:
        return struct.pack(">HH", marker, len(payload) + 2) + payload

    out = bytearray(b"\xff\xd8")
    out += seg(0xFFE0, b"JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00")
    out += seg(0xFFDB, b"\x00" + b"\x01" * 64)  # tabela de quantização toda 1
    out += seg(0xFFC0, struct.pack(">BHHBBBB", 8, declared_h or h, declared_w or w, 1, 1, 0x11, 0))
    out += seg(0xFFC4, b"\x00" + bytes(_DC_BITS) + bytes(_DC_VALS))
    out += seg(0xFFC4, b"\x10" + bytes(_AC_BITS) + bytes(_AC_VALS))
    out += seg(0xFFDA, b"\x01\x01\x00\x00\x3f\x00")

    acc = 0
    nbits = 0
    data = bytearray()

    def put(code: int, length: int) -> None:
        nonlocal acc, nbits
        acc = (acc << length) | code
        nbits += length
        while nbits >= 8:
            nbits -= 8
            byte = (acc >> nbits) & 0xFF
            data.append(byte)
            if byte == 0xFF:
                data.append(0x00)  # byte stuffing
        acc &= (1 << nbits) - 1

    prev = 0
    bw, bh = w // 8, h // 8
    for by in range(bh):
        for bx in range(bw):
            shade = 30 + ((bx + by) * 190) // max(1, bw + bh - 2)
            if (bx + by) % 2:
                shade = 255 - shade
            dc = 8 * (shade - 128)
            diff = dc - prev
            prev = dc
            cat = abs(diff).bit_length()
            put(*dc_codes[cat])
            if cat:
                put(diff if diff >= 0 else diff + (1 << cat) - 1, cat)
            put(*ac_codes[0x00])  # EOB
    if nbits:
        put((1 << (8 - nbits)) - 1, 8 - nbits)  # completa com 1s
    out += data + b"\xff\xd9"
    return bytes(out)


# ===========================================================================
# Escritor de ZIP próprio (controle total do formato)
# ===========================================================================
DOS_TIME = 12 << 11                                # 12:00:00
DOS_DATE = ((2026 - 1980) << 9) | (1 << 5) | 1     # 01/01/2026


def deflate(data: bytes) -> bytes:
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return c.compress(data) + c.flush()


@dataclass
class Entry:
    name: str | bytes
    data: bytes
    method: int = 8                 # 0 = stored, 8 = deflate, outros = inválidos/não suportados
    dd: bool = False                # data descriptor (bit 3)
    dd_sig: bool = True             # data descriptor com assinatura PK\x07\x08
    crc: int | None = None          # sobrescreve o CRC declarado
    usize: int | None = None        # sobrescreve o tamanho descomprimido declarado
    payload: bytes | None = None    # sobrescreve os bytes gravados (comprimidos)
    local_extra: bytes = b""
    central_extra: bytes | None = None
    flags: int = 0
    utf8: bool | None = None
    zip64: bool = False


def build_zip(entries: list[Entry], *, comment: bytes = b"", zip64_eocd: bool = False,
              cd_garbage: bool = False) -> bytes:
    out = bytearray()
    cd = bytearray()
    for e in entries:
        name = e.name.encode("utf-8") if isinstance(e.name, str) else e.name
        utf8 = e.utf8 if e.utf8 is not None else (isinstance(e.name, str) and not e.name.isascii())
        flags = e.flags | (0x0800 if utf8 else 0) | (0x0008 if e.dd else 0)
        if e.payload is not None:
            payload = e.payload
        elif e.method == 8:
            payload = deflate(e.data)
        else:
            payload = e.data
        crc = zlib.crc32(e.data) if e.crc is None else e.crc
        usize = len(e.data) if e.usize is None else e.usize
        csize = len(payload)
        need = 45 if e.zip64 else 20
        offset = len(out)

        lextra = e.local_extra
        if e.zip64:
            lextra = struct.pack("<HHQQ", 0x0001, 16, usize, csize) + lextra
            l_cs = l_us = 0xFFFFFFFF
        else:
            l_cs, l_us = csize, usize
        l_crc = crc
        if e.dd:
            l_crc, l_cs, l_us = 0, 0, 0
        out += struct.pack("<IHHHHHIIIHH", 0x04034B50, need, flags, e.method, DOS_TIME, DOS_DATE,
                           l_crc, l_cs, l_us, len(name), len(lextra))
        out += name + lextra + payload
        if e.dd:
            if e.dd_sig:
                out += struct.pack("<I", 0x08074B50)
            out += struct.pack("<III", crc, csize, usize)

        cextra = e.local_extra if e.central_extra is None else e.central_extra
        if e.zip64:
            cextra = struct.pack("<HHQQQ", 0x0001, 24, usize, csize, offset) + cextra
            c_cs = c_us = c_off = 0xFFFFFFFF
        else:
            c_cs, c_us, c_off = csize, usize, offset
        cd += struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 20, need, flags, e.method, DOS_TIME,
                          DOS_DATE, crc, c_cs, c_us, len(name), len(cextra), 0, 0, 0, 0, c_off)
        cd += name + cextra

    if cd_garbage:
        rnd = random.Random(1306)
        cd = bytearray(rnd.randrange(256) for _ in range(len(cd)))
    cd_off = len(out)
    out += cd
    n = len(entries)
    if zip64_eocd:
        z64 = len(out)
        out += struct.pack("<IQHHIIQQQQ", 0x06064B50, 44, 45, 45, 0, 0, n, n, len(cd), cd_off)
        out += struct.pack("<IIQI", 0x07064B50, 0, z64, 1)
        out += struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, 0xFFFF, 0xFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
                           len(comment))
    else:
        out += struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, n, n, len(cd), cd_off, len(comment))
    out += comment
    return bytes(out)


# ===========================================================================
# Montagem de EPUB
# ===========================================================================
MIMETYPE = b"application/epub+zip"


def esc(s: str) -> str:
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def container_xml(opf_path: str) -> bytes:
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">\n'
        "  <rootfiles>\n"
        f'    <rootfile full-path="{esc(opf_path)}" media-type="application/oebps-package+xml"/>\n'
        "  </rootfiles>\n"
        "</container>\n"
    ).encode()


def xhtml(title: str, body: str, version: int = 3, encoding: str = "utf-8") -> str:
    if version == 3:
        head = ('<?xml version="1.0" encoding="%s"?>\n<!DOCTYPE html>\n'
                '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" '
                'xml:lang="pt-BR" lang="pt-BR">\n' % encoding)
    else:
        head = ('<?xml version="1.0" encoding="%s"?>\n'
                '<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.1//EN" '
                '"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd">\n'
                '<html xmlns="http://www.w3.org/1999/xhtml" xml:lang="pt-BR">\n' % encoding)
    return (head + f"<head>\n<title>{esc(title)}</title>\n</head>\n<body>\n{body}\n</body>\n</html>\n")


def chapter_body(i: int, title: str, n_par: int = 4, sections: int = 0) -> str:
    parts = [f'<h1 id="c{i}">{esc(title)}</h1>']
    for k in range(n_par):
        parts.append(f"<p>{esc(PARAGRAPHS[(i + k) % len(PARAGRAPHS)])}</p>")
    for s in range(1, sections + 1):
        parts.append(f'<h2 id="s{s}">Seção {i}.{s}</h2>')
        parts.append(f"<p>{esc(PARAGRAPHS[(i + s + 3) % len(PARAGRAPHS)])}</p>")
    return "\n".join(parts)


@dataclass
class TocNode:
    label: str
    href: str
    children: list["TocNode"] = field(default_factory=list)


def nav_xhtml(toc: list[TocNode]) -> bytes:
    def ol(nodes: list[TocNode], ind: str) -> str:
        lines = [f"{ind}<ol>"]
        for n in nodes:
            if n.children:
                lines.append(f'{ind}  <li><a href="{esc(n.href)}">{esc(n.label)}</a>')
                lines.append(ol(n.children, ind + "    "))
                lines.append(f"{ind}  </li>")
            else:
                lines.append(f'{ind}  <li><a href="{esc(n.href)}">{esc(n.label)}</a></li>')
        lines.append(f"{ind}</ol>")
        return "\n".join(lines)

    body = '<nav epub:type="toc" id="toc">\n<h1>Sumário</h1>\n' + ol(toc, "") + "\n</nav>"
    return xhtml("Sumário", body).encode()


def ncx(toc: list[TocNode], title: str) -> bytes:
    order = [0]

    def points(nodes: list[TocNode], ind: str) -> str:
        out = []
        for n in nodes:
            order[0] += 1
            o = order[0]
            out.append(f'{ind}<navPoint id="np{o}" playOrder="{o}">')
            out.append(f"{ind}  <navLabel><text>{esc(n.label)}</text></navLabel>")
            out.append(f'{ind}  <content src="{esc(n.href)}"/>')
            if n.children:
                out.append(points(n.children, ind + "  "))
            out.append(f"{ind}</navPoint>")
        return "\n".join(out)

    def depth(nodes: list[TocNode]) -> int:
        return 1 + max((depth(n.children) for n in nodes if n.children), default=0)

    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">\n'
        "<head>\n"
        f'  <meta name="dtb:uid" content="{FIXED_UUID}"/>\n'
        f'  <meta name="dtb:depth" content="{depth(toc)}"/>\n'
        '  <meta name="dtb:totalPageCount" content="0"/>\n'
        '  <meta name="dtb:maxPageNumber" content="0"/>\n'
        "</head>\n"
        f"<docTitle><text>{esc(title)}</text></docTitle>\n"
        "<navMap>\n" + points(toc, "  ") + "\n</navMap>\n</ncx>\n"
    ).encode()


@dataclass
class Item:
    id: str
    href: str            # como aparece no OPF (relativo ao OPF; pode estar percent-encoded)
    media: str
    props: str = ""


def opf_xml(version: int, items: list[Item], spine: list[str], *, title: str | None, author: str | None,
            toc_id: str | None, cover_id: str | None = None, guide: str = "",
            spine_xml: str | None = None) -> bytes:
    md = []
    md.append(f'  <dc:identifier id="uid">{FIXED_UUID}</dc:identifier>')
    if title is not None:
        md.append(f"  <dc:title>{esc(title)}</dc:title>")
    if author is not None:
        if version == 2:
            md.append(f'  <dc:creator opf:role="aut">{esc(author)}</dc:creator>')
        else:
            md.append(f"  <dc:creator>{esc(author)}</dc:creator>")
    md.append("  <dc:language>pt-BR</dc:language>")
    if version == 3:
        md.append(f'  <meta property="dcterms:modified">{MODIFIED}</meta>')
    if cover_id and version == 2:
        md.append(f'  <meta name="cover" content="{cover_id}"/>')
    man = []
    for it in items:
        p = f' properties="{it.props}"' if it.props else ""
        man.append(f'  <item id="{it.id}" href="{esc(it.href)}" media-type="{it.media}"{p}/>')
    if spine_xml is None:
        toc_attr = f' toc="{toc_id}"' if toc_id else ""
        spine_xml = (f"<spine{toc_attr}>\n"
                     + "\n".join(f'  <itemref idref="{s}"/>' for s in spine) + "\n</spine>")
    ver = "2.0" if version == 2 else "3.0"
    ns_opf = ' xmlns:opf="http://www.idpf.org/2007/opf"' if version == 2 else ""
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        f'<package xmlns="http://www.idpf.org/2007/opf" version="{ver}" unique-identifier="uid">\n'
        f'<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"{ns_opf}>\n' + "\n".join(md) + "\n</metadata>\n"
        "<manifest>\n" + "\n".join(man) + "\n</manifest>\n"
        + spine_xml + "\n" + guide + "</package>\n"
    ).encode()


class Book:
    """EPUB válido configurável. `files` é uma lista ordenada (nome, bytes)."""

    def __init__(self, *, version: int = 3, nav: bool = True, ncx_: bool = False, chapters: int = 3,
                 cover: str | None = None, opf_dir: str = "OEBPS", title: str = "O Farol da Ilha",
                 author: str | None = "Projeto cyd-ereader", sections: int = 0,
                 chapter_names: list[str] | None = None, encode_hrefs: bool = False,
                 no_title: bool = False, extra_items: list[tuple[Item, bytes]] | None = None):
        self.version = version
        self.opf_dir = opf_dir
        self.prefix = f"{opf_dir}/" if opf_dir else ""
        self.opf_path = f"{self.prefix}content.opf"
        self.files: list[tuple[str, bytes]] = [("mimetype", MIMETYPE),
                                               ("META-INF/container.xml", container_xml(self.opf_path))]
        items: list[Item] = []
        spine: list[str] = []
        toc: list[TocNode] = []
        cover_id = None
        guide = ""

        if cover:
            img = make_png(48, 72) if cover == "png" else make_jpeg(48, 72)
            ext, media = ("png", "image/png") if cover == "png" else ("jpg", "image/jpeg")
            cover_id = "capa-img"
            items.append(Item(cover_id, f"imagens/capa.{ext}", media, "cover-image" if version == 3 else ""))
            self.files.append((f"{self.prefix}imagens/capa.{ext}", img))
            body = f'<div class="capa"><img src="imagens/capa.{ext}" alt="Capa"/></div>'
            items.append(Item("capa", "capa.xhtml", "application/xhtml+xml"))
            self.files.append((f"{self.prefix}capa.xhtml", xhtml("Capa", body, version).encode()))
            spine.append("capa")
            if version == 2:
                guide = '<guide>\n  <reference type="cover" title="Capa" href="capa.xhtml"/>\n</guide>\n'

        for i in range(1, chapters + 1):
            fname = chapter_names[i - 1] if chapter_names else f"capitulo{i:02d}.xhtml"
            href = urllib.parse.quote(fname) if encode_hrefs and i % 2 == 1 else fname
            ctitle = f"Capítulo {i}"
            data = xhtml(ctitle, chapter_body(i, ctitle, sections=sections), version).encode()
            cid = f"cap{i:02d}"
            items.append(Item(cid, href, "application/xhtml+xml"))
            spine.append(cid)
            self.files.append((f"{self.prefix}{fname}", data))
            kids = [TocNode(f"Seção {i}.{s}", f"{href}#s{s}") for s in range(1, sections + 1)]
            toc.append(TocNode(ctitle, href, kids))

        for it, data in extra_items or []:
            items.append(it)
            self.files.append((f"{self.prefix}{urllib.parse.unquote(it.href)}", data))

        toc_id = None
        if nav and version == 3:
            items.insert(0, Item("nav", "nav.xhtml", "application/xhtml+xml", "nav"))
            self.files.append((f"{self.prefix}nav.xhtml", nav_xhtml(toc)))
        if ncx_ or version == 2:
            toc_id = "ncx"
            items.append(Item("ncx", "toc.ncx", "application/x-dtbncx+xml"))
            self.files.append((f"{self.prefix}toc.ncx", ncx(toc, title)))

        self.items, self.spine, self.toc_id, self.cover_id, self.guide = items, spine, toc_id, cover_id, guide
        self.title = None if no_title else title
        self.author = None if no_title else author
        self.set_opf()

    def set_opf(self, **kw) -> None:
        data = opf_xml(self.version, self.items, self.spine, title=self.title, author=self.author,
                       toc_id=self.toc_id, cover_id=self.cover_id, guide=self.guide, **kw)
        self.put(self.opf_path, data, insert_at=2)

    def get(self, name: str) -> bytes:
        return dict(self.files)[name]

    def put(self, name: str, data: bytes, insert_at: int | None = None) -> None:
        for k, (n, _) in enumerate(self.files):
            if n == name:
                self.files[k] = (name, data)
                return
        if insert_at is None:
            self.files.append((name, data))
        else:
            self.files.insert(insert_at, (name, data))

    def drop(self, name: str) -> None:
        self.files = [(n, d) for n, d in self.files if n != name]

    def ch(self, i: int) -> str:
        return f"{self.prefix}capitulo{i:02d}.xhtml"

    def entries(self, **overrides) -> list[Entry]:
        """Converte em entradas ZIP. `overrides` mapeia nome -> dict de campos de Entry."""
        out = []
        for n, d in self.files:
            kw = {"method": 0 if n == "mimetype" else 8}
            kw.update(overrides.get(n, {}))
            out.append(Entry(n, d, **kw))
        return out

    def zip(self, **kw) -> bytes:
        return build_zip(self.entries(), **kw)


def rnd_bytes(seed: int, n: int) -> bytes:
    r = random.Random(seed)
    return bytes(r.randrange(256) for _ in range(n))


# ===========================================================================
# Casos
# ===========================================================================
@dataclass
class Case:
    file: str
    category: str
    tests: str
    expected: str
    build: Callable[[], bytes]
    ideal: str = ""
    message: str = ""
    marker_absent: str = ""   # texto que NUNCA deve aparecer na tela


CASES: list[Case] = []


def case(file: str, category: str, tests: str, expected: str, *, ideal: str = "", message: str = "",
         marker_absent: str = ""):
    def deco(fn: Callable[[], bytes]):
        if category == REJEITAR and not message:
            msg = MSG_ERRO
        else:
            msg = message
        CASES.append(Case(file, category, tests, expected, fn, ideal, msg, marker_absent))
        return fn
    return deco


# ---------------------------------------------------------------- válidos --
@case("v01_epub2_ncx.epub", ABRIR, "EPUB 2.0.1 mínimo válido, 3 capítulos, sumário em NCX, DOCTYPE XHTML 1.1.",
      "Abre; título/autor do OPF na biblioteca; sumário com 3 entradas (NCX).")
def _():
    return Book(version=2, chapters=3).zip()


@case("v02_epub3_nav.epub", ABRIR, "EPUB 3 mínimo válido só com documento nav (sem NCX).",
      "Abre; sumário vem do nav (3 entradas).")
def _():
    return Book(version=3, nav=True, chapters=3).zip()


@case("v03_epub3_nav_e_ncx.epub", ABRIR, "EPUB 3 com nav e NCX ao mesmo tempo (padrão do Gutenberg epub3).",
      "Abre; usa o nav (preferência EPUB 3) e ignora o NCX sem erro.")
def _():
    return Book(version=3, nav=True, ncx_=True, chapters=3).zip()


@case("v04_epub3_capa_png.epub", ABRIR, "EPUB 3 com capa PNG 48x72 (manifest properties=\"cover-image\") e capa.xhtml.",
      "Abre; capa.xhtml mostra a imagem ou o marcador \"[imagem]\" (P-04); miniatura opcional (RF-19).")
def _():
    return Book(version=3, cover="png", chapters=2).zip()


@case("v05_epub2_capa_jpeg.epub", ABRIR, "EPUB 2 com capa JPEG baseline 48x72 em tons de cinza (<meta name=\"cover\"> + <guide>).",
      "Abre; capa reconhecida pelo meta cover; imagem ou \"[imagem]\".")
def _():
    return Book(version=2, cover="jpeg", chapters=2).zip()


@case("v06_epub3_sumario_aninhado_12cap.epub", ABRIR,
      "12 capítulos, sumário aninhado em 2 níveis (nav + NCX) com âncoras (#s1, #s2).",
      "Abre; sumário mostra hierarquia (ou achatada); entrada com âncora leva ao capítulo certo.")
def _():
    return Book(version=3, nav=True, ncx_=True, chapters=12, sections=2).zip()


@case("v07_entradas_stored.epub", ABRIR, "Todas as entradas sem compressão (método 0, STORED).",
      "Abre normalmente (leitura sem inflate).")
def _():
    b = Book(version=3, chapters=3)
    return build_zip([Entry(n, d, method=0) for n, d in b.files])


@case("v08_data_descriptor_deflate.epub", ABRIR,
      "Entradas DEFLATE com bit 3 (data descriptor com assinatura); CRC e tamanhos zerados no cabeçalho local.",
      "Abre; o leitor usa o diretório central para tamanhos/CRC.")
def _():
    b = Book(version=3, chapters=3)
    return build_zip([Entry(n, d, method=0 if n == "mimetype" else 8, dd=(n != "mimetype")) for n, d in b.files])


@case("v09_data_descriptor_stored_sem_assinatura.epub", ABRIR,
      "Entradas STORED com data descriptor SEM assinatura (combinação que leitores só de streaming não conseguem delimitar).",
      "Abre usando o diretório central. Leitor só de streaming falharia: o parser deve usar o diretório central.")
def _():
    b = Book(version=3, chapters=3)
    return build_zip([Entry(n, d, method=0, dd=(n != "mimetype"), dd_sig=False) for n, d in b.files])


@case("v10_nomes_internos_acentuados.epub", ABRIR,
      "Nomes de entradas com acentos (flag UTF-8, bit 11); hrefs no OPF ora percent-encoded, ora UTF-8 cru.",
      "Abre os 3 capítulos; resolve href percent-encoded e UTF-8 para o mesmo nome de entrada.")
def _():
    names = ["Capítulo_1_Introdução.xhtml", "Capítulo_2_Coração.xhtml", "Capítulo_3_Ação_Æøå_Łódź.xhtml"]
    return Book(version=3, chapters=3, chapter_names=names, encode_hrefs=True, ncx_=True).zip()


@case("v11_nome_do_arquivo_acentuado_Coração_Ação.epub", ABRIR,
      "Nome do ARQUIVO .epub com acentos (nome longo FAT32/LFN). Conteúdo é um EPUB 3 válido.",
      "Aparece na biblioteca com o nome correto (RF-04) e abre.")
def _():
    return Book(version=3, chapters=2, title="Coração & Ação").zip()


@case("v12_zip64.epub", ABRIR,
      "Registros Zip64: EOCD64 + localizador, campos do EOCD em 0xFFFF/0xFFFFFFFF, extra 0x0001 com tamanhos/offset.",
      "Abre se o parser suporta Zip64; senão REJEITA com mensagem amigável. Nunca trava.",
      ideal="Abrir (arquivos pequenos com Zip64 existem na prática, gerados por ferramentas de streaming).")
def _():
    b = Book(version=3, chapters=3)
    return build_zip([Entry(n, d, method=0 if n == "mimetype" else 8, zip64=(n != "mimetype")) for n, d in b.files],
                     zip64_eocd=True)


@case("v13_opf_na_raiz.epub", ABRIR, "OPF na raiz do ZIP (full-path=\"content.opf\"), sem pasta OEBPS.",
      "Abre; hrefs resolvidos em relação à raiz.")
def _():
    return Book(version=3, chapters=3, opf_dir="").zip()


@case("v14_comentario_eocd_64k.epub", ABRIR,
      "EOCD com comentário de 65.535 bytes (o máximo); obriga a busca reversa do EOCD a varrer ~64 KB.",
      "Abre; a busca do EOCD lê o fim do arquivo em blocos, sem alocar 64 KB de uma vez se não couber.")
def _():
    comment = (b"Comentario de teste do corpus cyd-ereader. " * 2000)[:65535]
    return Book(version=3, chapters=2).zip(comment=comment)


@case("v15_extra_local_difere_central.epub", ABRIR,
      "Campo extra do cabeçalho local (0x5455 de 9 bytes + 0x7875) diferente do central (0x5455 de 5 bytes), como no Info-ZIP.",
      "Abre; o início dos dados é calculado pelo comprimento do extra LOCAL, não do central.")
def _():
    b = Book(version=3, chapters=3)
    lx = struct.pack("<HHBII", 0x5455, 9, 3, 1767268800, 1767268800) + struct.pack("<HHBBIBI", 0x7875, 11, 1, 4, 1000, 4, 1000)
    cx = struct.pack("<HHBI", 0x5455, 5, 3, 1767268800)
    return build_zip([Entry(n, d, method=0 if n == "mimetype" else 8, local_extra=lx, central_extra=cx)
                      for n, d in b.files])


@case("v16_xhtml_bom_doctype_entidades.epub", ABRIR,
      "Capítulo XHTML 1.1 com BOM UTF-8, DOCTYPE externo e entidades HTML nomeadas (&nbsp; &mdash; &hellip; &laquo; &ccedil;...).",
      "Abre; BOM ignorado; entidades nomeadas comuns convertidas (RF-14); DTD externo nunca é baixado.")
def _():
    b = Book(version=2, chapters=2)
    body = ("<h1>Entidades</h1>\n<p>Espa&ccedil;o&nbsp;inquebr&aacute;vel, travess&atilde;o &mdash; meia-risca &ndash; "
            "retic&ecirc;ncias&hellip; &laquo;aspas&raquo; &ldquo;curvas&rdquo; &lsquo;simples&rsquo; "
            "&copy; &reg; &deg; &frac12; &euro; &amp; &lt;tag&gt; &#233; &#xE7; &#8212;</p>")
    b.put(b.ch(1), b"\xef\xbb\xbf" + xhtml("Entidades", body, version=2).encode())
    return b.zip()


@case("v17_xhtml_latin1_declarado.epub", DEGRADADO,
      "Capítulo com <?xml encoding=\"ISO-8859-1\"?> e bytes realmente em ISO-8859-1 (declaração correta, mas não UTF-8).",
      "No mínimo abre com acentos trocados por substituto visível; nunca trava.",
      ideal="ABRIR: transcodificar ISO-8859-1/windows-1252 declarados para UTF-8 (tabela de 256 entradas).")
def _():
    b = Book(version=2, chapters=2)
    body = "<h1>Codificação Latin-1</h1>\n<p>Ação, coração, pão, mãe, avó, você, à, é, ü, Ç, «aspas».</p>"
    b.put(b.ch(1), xhtml("Latin-1", body, version=2, encoding="ISO-8859-1").encode("iso-8859-1"))
    return b.zip()


@case("v18_sem_metadados.epub", ABRIR, "OPF sem dc:title e sem dc:creator.",
      "Abre; biblioteca usa o nome do arquivo como título (RF-19).")
def _():
    return Book(version=3, chapters=2, no_title=True).zip()


@case("v19_titulo_gigante_latinA.epub", ABRIR,
      "Título de ~600 caracteres e autor com Latin Extended-A (Ł ř Ğ ş Ō ő ű).",
      "Abre; título truncado com reticências na biblioteca; glifos do RNF-11 corretos.")
def _():
    title = ("Memórias de Ŀeitura: Ćrônica Łonga de Ŧítulos Ŝem Ƒim — " * 12)[:600]
    return Book(version=3, chapters=2, title=title, author="Łukasz Dvořák, Ğüneş Şahin, Ōtomo Ősz Űrös").zip()


@case("v20_entrada_duplicada.epub", ABRIR,
      "Duas entradas ZIP com o mesmo nome (OEBPS/capitulo02.xhtml), conteúdos diferentes.",
      "Abre; usa uma das versões de forma determinística (primeira ou última); sem travar.")
def _():
    b = Book(version=3, chapters=3)
    dup = xhtml("Duplicado", "<h1>Versão duplicada</h1>\n<p>Segunda entrada com o mesmo nome.</p>").encode()
    b.files.insert(5, (b.ch(2), dup))
    return b.zip()


@case("v21_ofuscacao_fonte_idpf.epub", ABRIR,
      "META-INF/encryption.xml só com ofuscação de fonte IDPF (http://www.idpf.org/2008/embedding) — não é DRM.",
      "Abre normalmente; ignora a fonte embutida; NÃO mostra a mensagem de DRM.")
def _():
    font_item = Item("fonte", "fontes/fonte.otf", "font/otf")
    b = Book(version=3, chapters=2, extra_items=[(font_item, rnd_bytes(21, 1024))])
    enc = ('<?xml version="1.0" encoding="UTF-8"?>\n'
           '<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" '
           'xmlns:enc="http://www.w3.org/2001/04/xmlenc#">\n'
           '  <enc:EncryptedData>\n'
           '    <enc:EncryptionMethod Algorithm="http://www.idpf.org/2008/embedding"/>\n'
           '    <enc:CipherData><enc:CipherReference URI="OEBPS/fontes/fonte.otf"/></enc:CipherData>\n'
           '  </enc:EncryptedData>\n'
           '</encryption>\n').encode()
    b.files.insert(2, ("META-INF/encryption.xml", enc))
    return b.zip()


@case("v22_formatacao_rf14.epub", ABRIR,
      "Um capítulo com cada elemento do RF-14: h1–h6, b/i/strong/em, br, hr, ul/ol, blockquote, entidades, "
      "tag desconhecida, script, style, tabela e img.",
      "Abre; formatação conforme RF-14: script/style descartados, texto de tag desconhecida aparece, "
      "tabela vira texto linear, img vira \"[imagem]\".", marker_absent="NAO_DEVE_APARECER")
def _():
    b = Book(version=3, chapters=2)
    body = """<h1>Título h1</h1><h2>Título h2</h2><h3>Título h3</h3><h4>Título h4</h4><h5>Título h5</h5><h6>Título h6</h6>
<p>Texto <b>negrito</b>, <i>itálico</i>, <strong>forte</strong>, <em>ênfase</em>, <b><i>negrito itálico</i></b>.</p>
<p>Linha um<br/>linha dois depois de br.</p>
<hr/>
<ul><li>Item de lista um</li><li>Item de lista dois</li></ul>
<ol><li>Primeiro numerado</li><li>Segundo numerado</li></ol>
<blockquote><p>Citação em bloco com recuo.</p></blockquote>
<p>Entidades: &amp; &lt; &gt; &quot; &#233; &#x00E7; &#8212; &#x2026;</p>
<p><desconhecida>Texto dentro de tag desconhecida deve aparecer.</desconhecida></p>
<script>var x = "NAO_DEVE_APARECER";</script>
<style>p { color: red; } /* NAO_DEVE_APARECER */</style>
<table><tr><th>Coluna A</th><th>Coluna B</th></tr><tr><td>célula 1</td><td>célula 2</td></tr></table>
<p>Antes da imagem <img src="imagens/inexistente.png" alt="ilustração"/> depois da imagem.</p>
<p>Hífen suave: para\u00adle\u00adle\u00adpí\u00adpe\u00addo.</p>"""
    b.put(b.ch(1), xhtml("Formatação", body).encode())
    return b.zip()


# ------------------------------------------------------- mimetype (tolerância) --
@case("m01_sem_mimetype.epub", ABRIR, "ZIP sem a entrada mimetype.",
      "Abre (tolerância: o que importa é META-INF/container.xml).")
def _():
    b = Book(version=3, chapters=2)
    b.drop("mimetype")
    return b.zip()


@case("m02_mimetype_nao_primeiro.epub", ABRIR, "mimetype presente, mas não é a primeira entrada.",
      "Abre (tolerância).")
def _():
    b = Book(version=3, chapters=2)
    m = b.files.pop(0)
    b.files.insert(2, m)
    return b.zip()


@case("m03_mimetype_comprimido.epub", ABRIR, "mimetype com compressão DEFLATE (a especificação exige STORED).",
      "Abre (tolerância).")
def _():
    b = Book(version=3, chapters=2)
    return build_zip(b.entries(mimetype={"method": 8}))


@case("m04_mimetype_conteudo_errado.epub", ABRIR, "mimetype com conteúdo \"application/zip\\n\".",
      "Abre (tolerância); no máximo registra aviso no log serial.")
def _():
    b = Book(version=3, chapters=2)
    b.put("mimetype", b"application/zip\n")
    return b.zip()


# --------------------------------------------------------- estrutura (rejeitar) --
@case("r01_sem_container_xml.epub", REJEITAR, "Falta META-INF/container.xml.",
      "Rejeita com mensagem amigável e volta à biblioteca.",
      ideal="Opcional: procurar o único *.opf do ZIP como recuperação.")
def _():
    b = Book(version=3, chapters=2)
    b.drop("META-INF/container.xml")
    return b.zip()


@case("r02_container_opf_inexistente.epub", REJEITAR, "container.xml aponta para OEBPS/nao_existe.opf.",
      "Rejeita com mensagem amigável.")
def _():
    b = Book(version=3, chapters=2)
    b.put("META-INF/container.xml", container_xml("OEBPS/nao_existe.opf"))
    return b.zip()


@case("r03_container_xml_quebrado.epub", REJEITAR, "container.xml truncado no meio de uma tag.",
      "Rejeita com mensagem amigável.")
def _():
    b = Book(version=3, chapters=2)
    data = container_xml(b.opf_path)
    b.put("META-INF/container.xml", data[: data.index(b"full-path") + 14])
    return b.zip()


@case("r04_opf_xml_quebrado.epub", REJEITAR, "OPF com XML quebrado: truncado em 60% e com \"<<\" solto.",
      "Rejeita com mensagem amigável (ou abre parcialmente se o parser recuperar o spine — nunca trava).")
def _():
    b = Book(version=3, chapters=3)
    data = b.get(b.opf_path)
    cut = data[: int(len(data) * 0.6)]
    b.put(b.opf_path, cut.replace(b"<manifest>", b"<manifest><<item", 1))
    return b.zip()


@case("r05_opf_sem_spine.epub", REJEITAR, "OPF sem o elemento <spine>.",
      "Rejeita com mensagem amigável.",
      ideal="Opcional: usar os itens XHTML do manifest na ordem como spine de recuperação.")
def _():
    b = Book(version=3, chapters=2)
    b.set_opf(spine_xml="")
    return b.zip()


@case("r06_spine_vazio.epub", REJEITAR, "OPF com <spine> sem nenhum <itemref>.",
      "Rejeita com mensagem amigável (livro sem conteúdo).")
def _():
    b = Book(version=3, chapters=2)
    b.set_opf(spine_xml="<spine></spine>")
    return b.zip()


@case("r07_zip_truncado.epub", REJEITAR, "EPUB válido cortado em 60% do tamanho (sem diretório central nem EOCD).",
      "Rejeita com mensagem amigável.",
      ideal="Opcional: recuperar pelos cabeçalhos locais; nunca ler além do fim do arquivo.")
def _():
    data = Book(version=3, chapters=4).zip()
    return data[: int(len(data) * 0.6)]


@case("r08_zip_vazio.epub", REJEITAR, "ZIP vazio: apenas o registro EOCD (22 bytes), zero entradas.",
      "Rejeita com mensagem amigável.")
def _():
    return struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, 0, 0, 0, 0, 0)


@case("r09_nao_e_zip.epub", REJEITAR, "Arquivo de texto renomeado para .epub.",
      "Rejeita com mensagem amigável.")
def _():
    return "Isto não é um arquivo ZIP; é só texto com extensão .epub.\n".encode() * 10


@case("r10_arquivo_zero_bytes.epub", REJEITAR, "Arquivo .epub com 0 byte.",
      "Rejeita com mensagem amigável (RF-11/aceite de arquivo de 0 byte).")
def _():
    return b""


@case("r11_drm_adobe_adept.epub", REJEITAR,
      "META-INF/encryption.xml (AES-128-CBC, KeyInfo Adobe ADEPT) + rights.xml; capítulos com bytes cifrados (aleatórios).",
      "Rejeita com a mensagem de DRM (RF-20).", message=MSG_DRM)
def _():
    b = Book(version=3, chapters=3)
    refs = []
    for i in range(1, 4):
        b.put(b.ch(i), rnd_bytes(1100 + i, 2048))
        refs.append(
            '  <enc:EncryptedData>\n'
            '    <enc:EncryptionMethod Algorithm="http://www.w3.org/2001/04/xmlenc#aes128-cbc"/>\n'
            '    <KeyInfo xmlns="http://www.w3.org/2000/09/xmldsig#">'
            '<resource xmlns="http://ns.adobe.com/adept">urn:uuid:00000000-0000-0000-0000-000000000000</resource>'
            '</KeyInfo>\n'
            f'    <enc:CipherData><enc:CipherReference URI="{b.ch(i)}"/></enc:CipherData>\n'
            '  </enc:EncryptedData>\n')
    enc = ('<?xml version="1.0" encoding="UTF-8"?>\n'
           '<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" '
           'xmlns:enc="http://www.w3.org/2001/04/xmlenc#">\n' + "".join(refs) + "</encryption>\n").encode()
    rights = ('<?xml version="1.0" encoding="UTF-8"?>\n<adept:rights xmlns:adept="http://ns.adobe.com/adept">'
              "<adept:licenseToken><adept:user>urn:uuid:teste</adept:user></adept:licenseToken>"
              "</adept:rights>\n").encode()
    b.files.insert(2, ("META-INF/encryption.xml", enc))
    b.files.insert(3, ("META-INF/rights.xml", rights))
    return b.zip()


@case("r12_zip_criptografado.epub", REJEITAR,
      "Entradas com o bit 0 (criptografia PKWARE tradicional) ligado, inclusive container.xml; dados aleatórios.",
      "Rejeita com mensagem amigável (criptografia ZIP não suportada).")
def _():
    b = Book(version=3, chapters=2)
    ents = []
    for k, (n, d) in enumerate(b.files):
        if n == "mimetype":
            ents.append(Entry(n, d, method=0))
        else:
            ents.append(Entry(n, d, method=8, flags=0x0001, payload=rnd_bytes(1200 + k, 12 + len(d) // 3)))
    return build_zip(ents)


@case("r13_diretorio_central_corrompido.epub", REJEITAR,
      "Diretório central substituído por bytes aleatórios (EOCD intacto aponta para lixo).",
      "Rejeita com mensagem amigável.",
      ideal="Opcional: recuperar pelos cabeçalhos locais (todos os locais estão íntegros).")
def _():
    return Book(version=3, chapters=2).zip(cd_garbage=True)


# --------------------------------------------------------------- degradados --
@case("d01_spine_item_inexistente.epub", DEGRADADO,
      "Spine com <itemref idref=\"fantasma\"/> que não existe no manifest (entre o cap. 1 e o 2).",
      "Abre; ignora o itemref inválido; os 3 capítulos reais aparecem.")
def _():
    b = Book(version=3, chapters=3)
    b.spine.insert(1, "fantasma")
    b.set_opf()
    return b.zip()


@case("d02_manifest_arquivo_ausente.epub", DEGRADADO,
      "Item do manifest/spine (capitulo99.xhtml) cujo arquivo não existe no ZIP.",
      "Abre; o capítulo ausente vira página curta \"capítulo indisponível\" ou é pulado.")
def _():
    b = Book(version=3, chapters=3)
    b.items.append(Item("cap99", "capitulo99.xhtml", "application/xhtml+xml"))
    b.spine.insert(2, "cap99")
    b.set_opf()
    return b.zip()


@case("d03_xhtml_mal_formado.epub", DEGRADADO,
      "XHTML não bem-formado: tags cruzadas, fechamento errado, atributo sem aspas, & solto, </p> órfão.",
      "Abre o capítulo em modo tolerante, exibindo o texto legível; nunca trava.")
def _():
    b = Book(version=3, chapters=3)
    body = """<h1>Capítulo mal formado</h2>
<p>Parágrafo com <b>negrito e <i>itálico cruzados</b></i>.</p>
<p>Atributo sem aspas <span class=destaque>aqui</span> & e-comercial solto.</p>
</p></div></section>
<p>Texto depois de fechamentos órfãos.
<br>
<img src="x.png">
<p>Último parágrafo legível.</p>"""
    b.put(b.ch(2), xhtml("Mal formado", body).encode())
    return b.zip()


@case("d04_xhtml_tags_nao_fechadas.epub", DEGRADADO,
      "XHTML com <p>/<div>/<span> nunca fechados e arquivo terminando no meio de uma tag (<p class=\"trunc).",
      "Abre; exibe o texto até onde houver; fim do arquivo encerra o capítulo.")
def _():
    b = Book(version=3, chapters=3)
    data = ('<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE html>\n<html xmlns="http://www.w3.org/1999/xhtml">\n'
            "<head><title>Não fechado</title></head>\n<body>\n<h1>Tags não fechadas\n"
            f"<p>{PARAGRAPHS[0]}\n<p>{PARAGRAPHS[1]}\n<div><span><em>{PARAGRAPHS[2]}\n"
            '<p class="trunc')
    b.put(b.ch(2), data.encode())
    return b.zip()


@case("d05_entidades_desconhecidas.epub", DEGRADADO,
      "Entidades indefinidas (&foo;, &amp sem ;), numéricas inválidas (&#xD800; &#1114112; &#0;) e nome de 300 letras.",
      "Abre; entidade desconhecida aparece literal ou some; numérica inválida vira U+FFFD; sem estouro de buffer.")
def _():
    b = Book(version=3, chapters=3)
    longname = "x" * 300
    body = (f"<h1>Entidades estranhas</h1>\n<p>Indefinida: [&foo;] [&nbspp;] sem ponto e vírgula: [&amp ] [&lt]</p>\n"
            "<p>Numéricas inválidas: [&#xD800;] [&#1114112;] [&#0;] [&#xFFFFFFFFFF;] [&#;] [&#x;]</p>\n"
            f"<p>Nome gigante: [&{longname};]</p>\n<p>Válidas no fim: &#233; &amp; &lt;ok&gt;</p>")
    b.put(b.ch(2), xhtml("Entidades", body).encode())
    return b.zip()


@case("d06_codificacao_declarada_errada.epub", DEGRADADO,
      "Capítulo declara encoding=\"utf-8\", mas os bytes estão em CP1252 (acentos e aspas tipográficas).",
      "Abre; bytes inválidos em UTF-8 viram substituto visível (U+FFFD); nunca trava.",
      ideal="Opcional: heurística detecta CP1252 e transcodifica.")
def _():
    b = Book(version=3, chapters=3)
    body = "<h1>Codificação errada</h1>\n<p>“Ação”, coração, pão — mãe… avó, você, à, é, Ç.</p>"
    b.put(b.ch(2), xhtml("Errada", body).encode("cp1252"))
    return b.zip()


@case("d07_capitulo_zero_bytes.epub", DEGRADADO, "Capítulo 2 com 0 byte.",
      "Abre; capítulo vazio é pulado ou vira página em branco; caps. 1 e 3 normais.")
def _():
    b = Book(version=3, chapters=3)
    b.put(b.ch(2), b"")
    return b.zip()


@case("d08_paragrafo_gigante_3mb.epub", DEGRADADO,
      "Capítulo com um único <p> de ~3 MB descomprimidos (poucos KB no ZIP); sem quebras de parágrafo.",
      "Abre; pagina em streaming sem carregar o capítulo na RAM (RNF-02); pode ser lento; nunca falta memória.",
      ideal="ABRIR normalmente (RNF-06: capítulos de vários MB devem funcionar, só mais devagar).")
def _():
    b = Book(version=3, chapters=3)
    unit = " ".join(PARAGRAPHS) + " "
    reps = (3 * 1024 * 1024) // len(unit.encode()) + 1
    body = "<h1>Parágrafo gigante</h1>\n<p>" + esc(unit) * reps + "</p>"
    b.put(b.ch(2), xhtml("Gigante", body).encode())
    return b.zip()


@case("d09_aninhamento_profundo_20000.epub", DEGRADADO,
      "20.000 <div> aninhados + 5.000 <span> aninhados dentro de um <p>.",
      "Abre; limite de profundidade do parser achata o excesso (sem recursão ilimitada / estouro de pilha).")
def _():
    b = Book(version=3, chapters=3)
    body = ("<h1>Aninhamento profundo</h1>\n" + "<div>" * 20000 + "<p>Texto no fundo do poço.</p>" + "</div>" * 20000
            + "\n<p>" + "<span>" * 5000 + "Fundo dos spans." + "</span>" * 5000 + "</p>\n<p>Texto depois.</p>")
    b.put(b.ch(2), xhtml("Profundo", body).encode())
    return b.zip()


@case("d10_atributo_gigante_64k.epub", DEGRADADO,
      "img com src=\"data:...\" de 64 KB e atributo style de 16 KB (como os data: dos feeds do Gutenberg [F55]).",
      "Abre; atributo além do limite é truncado/ignorado sem alocar o valor inteiro; img vira \"[imagem]\".",
      ideal="ABRIR normalmente (o texto do capítulo é íntegro).")
def _():
    b = Book(version=3, chapters=3)
    data_uri = "data:image/png;base64," + ("iVBORw0KGgoAAAANSUhEUgAA" * 2731)[:65536]
    style = ("color:black;" * 1400)[:16384]
    body = (f'<h1>Atributo gigante</h1>\n<p>Antes.</p>\n<p><img alt="gigante" src="{data_uri}"/></p>\n'
            f'<p style="{style}">Parágrafo com style enorme.</p>\n<p>Depois.</p>')
    b.put(b.ch(2), xhtml("Atributo", body).encode())
    return b.zip()


@case("d11_crc_errado.epub", DEGRADADO, "CRC-32 declarado do capítulo 2 está errado (dados íntegros).",
      "Abre; o capítulo 2 é exibido com aviso ou substituído por \"capítulo corrompido\"; os demais normais.")
def _():
    b = Book(version=3, chapters=3)
    good = zlib.crc32(b.get(b.ch(2)))
    return build_zip(b.entries(**{b.ch(2): {"crc": good ^ 0xDEADBEEF}}))


@case("d12_zip_bomb_30mb.epub", DEGRADADO,
      "Capítulo 2 com 30 MB descomprimidos em ~30 KB (razão ~1000:1) — proteção contra zip bomb.",
      "Abre; o capítulo 2 é recusado pelo limite de tamanho/razão e vira \"capítulo grande demais\"; demais normais.")
def _():
    b = Book(version=3, chapters=3)
    payload = b"<html><body><p>" + b"ha " * (10 * 1024 * 1024) + b"</p></body></html>"
    b.put(b.ch(2), payload)
    return b.zip()


@case("d13_metodo_compressao_desconhecido.epub", DEGRADADO,
      "Capítulo 2 com método de compressão 14 (LZMA) e dados aleatórios.",
      "Abre; o capítulo 2 vira \"capítulo indisponível\" (método não suportado); demais normais.")
def _():
    b = Book(version=3, chapters=3)
    return build_zip(b.entries(**{b.ch(2): {"method": 14, "payload": rnd_bytes(1314, 700)}}))


@case("d14_path_traversal.epub", DEGRADADO,
      "Entradas \"../../evil.xhtml\", \"/absoluto.xhtml\", \"..\\..\\windows.xhtml\", \"OEBPS/../../fora.xhtml\"; "
      "manifest/spine referenciam ../../evil.xhtml e ../../fora.xhtml.",
      "Abre os 3 capítulos normais; itens que escapam da raiz do container são ignorados; nada é gravado "
      "fora da pasta do livro/cache.", marker_absent="ESTE TEXTO NAO DEVERIA APARECER")
def _():
    b = Book(version=3, chapters=3)
    evil = xhtml("Evil", "<p>ESTE TEXTO NAO DEVERIA APARECER</p>").encode()
    b.items += [Item("evil", "../../evil.xhtml", "application/xhtml+xml"),
                Item("fora", "../../fora.xhtml", "application/xhtml+xml")]
    b.spine.insert(1, "evil")
    b.spine.insert(3, "fora")
    b.set_opf()
    for n in ["../../evil.xhtml", "/absoluto.xhtml", "..\\..\\windows.xhtml", "OEBPS/../../fora.xhtml"]:
        b.files.append((n, evil))
    return b.zip()


@case("d15_tamanho_declarado_mentiroso.epub", DEGRADADO,
      "Capítulo 2 declara 100 bytes descomprimidos, mas o DEFLATE produz ~50 KB (CRC é o dos dados reais).",
      "Abre; o leitor nunca escreve além do tamanho declarado/buffer; capítulo 2 truncado ou \"corrompido\".")
def _():
    b = Book(version=3, chapters=3)
    big = xhtml("Mentiroso", "<h1>Tamanho mentiroso</h1>\n" + "\n".join(
        f"<p>{esc(PARAGRAPHS[k % 8])}</p>" for k in range(130))).encode()
    b.put(b.ch(2), big)
    return build_zip(b.entries(**{b.ch(2): {"usize": 100}}))


@case("v23_nome_entrada_gigante.epub", ABRIR,
      "Entrada extra (não referenciada) com nome de 60.000 bytes.",
      "Abre; o nome gigante é ignorado/truncado sem estourar buffer de nome.")
def _():
    b = Book(version=3, chapters=2)
    b.files.append(("OEBPS/" + "x" * 60000 + ".xhtml", b"<p>lixo</p>"))
    return b.zip()


@case("v24_ancoras_em_titulos.epub", ABRIR,
      "Estilo Project Gutenberg: capa só com <img> no 1º item do spine; vários capítulos por arquivo; arquivo que "
      "começa no meio de um capítulo; âncoras do NCX em <h4 id>, <h2><a id></a>, <a id> antes do <h2> e "
      "<span id> dentro do <h2>, com o número do capítulo num <h5> logo antes do título.",
      "Abre; a página da capa mostra a capa (nunca \"[imagem]\" sozinho); cada entrada do sumário abre a página "
      "que COMEÇA no título do capítulo (com o <h5> do número, se houver).")
def _():
    b = Book(version=2, cover="jpeg", chapters=2)
    p = [esc(x) for x in PARAGRAPHS]
    one = "\n".join([
        '<h5><a id="I">I</a></h5>', '<h4 id="pg1">Do título.</h4>', f"<p>{p[0]}</p>", f"<p>{p[1]}</p>",
        f"<p>{p[2]}</p>", '<hr class="chap"/>',
        '<h5><a id="II">II</a></h5>', '<h4 id="pg2">Do livro.</h4>', f"<p>{p[3]}</p>", f"<p>{p[4]}</p>",
        f"<p>{p[5]}</p>",
    ])
    two = "\n".join([
        f"<p>—Continuação do capítulo II, no começo do arquivo. {p[6]}</p>", f"<p>{p[7]}</p>",
        '<hr class="chap"/>', '<h5><a id="III">III</a></h5>', '<h4 id="pg3">A denúncia.</h4>', f"<p>{p[0]}</p>",
        f"<p>{p[1]}</p>",
        '<h2><a id="c4"></a>Capítulo IV</h2>', f"<p>{p[2]}</p>", f"<p>{p[3]}</p>",
        '<a id="c5"></a>', '<h2>Capítulo V</h2>', f"<p>{p[4]}</p>",
        '<h2><span id="c6">Capítulo VI</span></h2>', f"<p>{p[5]}</p>",
        '<p>No meio <span id="m7">deste</span> parágrafo.</p>',
    ])
    b.put(b.ch(1), xhtml("Do título.", one, 2).encode())
    b.put(b.ch(2), xhtml("Continuação", two, 2).encode())
    toc = [TocNode("Do título.", "capitulo01.xhtml#pg1"), TocNode("Do livro.", "capitulo01.xhtml#pg2"),
           TocNode("A denúncia.", "capitulo02.xhtml#pg3"), TocNode("Capítulo IV", "capitulo02.xhtml#c4"),
           TocNode("Capítulo V", "capitulo02.xhtml#c5"), TocNode("Capítulo VI", "capitulo02.xhtml#c6"),
           TocNode("Meio", "capitulo02.xhtml#m7"), TocNode("Fantasma", "capitulo02.xhtml#nao-existe")]
    b.put(f"{b.prefix}toc.ncx", ncx(toc, "O Farol da Ilha"))
    return b.zip()


@case("v25_ilustracoes_no_texto.epub", ABRIR,
      "Ilustrações no texto (issue #45), capítulo em subpasta com src relativo (../imagens/): JPEG largo com "
      "<figcaption>, JPEG pequeno no meio do parágrafo, JPEG mais alto que a página, PNG com <figcaption>, GIF, "
      "SVG, imagem ausente do ZIP, JPEG que declara 20000x20000 e JPEG truncado; a mesma imagem duas vezes.",
      "Abre; com Ilustrações: sim, JPEG e PNG aparecem na largura do texto (a pequena no máximo 2x; a alta "
      "reduzida até caber) com a legenda embaixo; GIF, SVG, ausente e gigante ficam \"[imagem: …]\"; a truncada "
      "vira um quadro com a legenda; nada trava. Com Ilustrações: não, igual à versão 1.0.0.")
def _():
    gif = (b"GIF89a\x01\x00\x01\x00\x80\x00\x00\xff\xff\xff\x00\x00\x00,\x00\x00\x00\x00\x01\x00\x01\x00"
           b"\x00\x02\x02D\x01\x00;")
    svg = b'<svg xmlns="http://www.w3.org/2000/svg" width="40" height="40"><circle cx="20" cy="20" r="18"/></svg>'
    imgs = [("farol.jpg", "image/jpeg", make_jpeg(160, 96)), ("gaivota.jpg", "image/jpeg", make_jpeg(32, 24)),
            ("torre.jpg", "image/jpeg", make_jpeg(64, 400)), ("mapa.png", "image/png", make_png(120, 80)),
            ("anim.gif", "image/gif", gif), ("figura.svg", "image/svg+xml", svg),
            ("enorme.jpg", "image/jpeg", make_jpeg(16, 16, declared_w=20000, declared_h=20000)),
            ("quebrada.jpg", "image/jpeg", make_jpeg(64, 64)[:200])]
    extra = [(Item(f"img{k}", f"imagens/{n}", m), d) for k, (n, m, d) in enumerate(imgs)]
    b = Book(version=3, chapters=2, chapter_names=["texto/ilustrado.xhtml", "texto/fim.xhtml"], extra_items=extra)
    p = [esc(x) for x in PARAGRAPHS]
    body = "\n".join([
        "<h1>Capítulo 1</h1>", f"<p>{p[0]}</p>",
        '<figure><img src="../imagens/farol.jpg" alt="O farol"/>'
        "<figcaption>O farol da ilha do Mel, desenhado à mão.</figcaption></figure>",
        f'<p>Uma gaivota <img src="../imagens/gaivota.jpg" alt="gaivota"/> pousou no parapeito. {p[1]}</p>',
        f"<p>{p[2]}</p>", '<div><img src="../imagens/torre.jpg" alt="A torre, mais alta que a página"/></div>',
        f"<p>{p[3]}</p>",
        '<figure><img src="../imagens/mapa.png" alt="mapa"/><figcaption>Mapa da ilha (PNG).</figcaption></figure>',
        '<p><img src="../imagens/anim.gif" alt="GIF animado"/></p>',
        '<p><img src="../imagens/figura.svg" alt="Figura SVG"/></p>',
        '<p><img src="../imagens/nao-existe.jpg" alt="Imagem que falta no ZIP"/></p>',
        '<p><img src="../imagens/enorme.jpg" alt="JPEG de 20000 px"/></p>',
        '<p><img src="../imagens/quebrada.jpg" alt="JPEG truncado"/></p>',
        f"<p>{p[4]}</p>", '<p><img src="../imagens/gaivota.jpg" alt="a mesma gaivota"/></p>', f"<p>{p[5]}</p>",
    ])
    b.put(f"{b.prefix}texto/ilustrado.xhtml", xhtml("Capítulo 1", body).encode())
    return b.zip()


@case("d16_nav_quebrado.epub", DEGRADADO,
      "EPUB 3 cujo nav.xhtml tem XML quebrado e links para arquivos inexistentes (sem NCX).",
      "Abre; sumário cai para a lista de itens do spine (RF-17).")
def _():
    b = Book(version=3, chapters=3)
    b.put(f"{b.prefix}nav.xhtml", (
        '<?xml version="1.0" encoding="utf-8"?>\n<html xmlns="http://www.w3.org/1999/xhtml" '
        'xmlns:epub="http://www.idpf.org/2007/ops"><body><nav epub:type="toc"><ol>'
        '<li><a href="nao_existe.xhtml">Fantasma</a></li><li><a href="capitulo01.xhtml#">Um<ol><li>'
    ).encode())
    return b.zip()


@case("d17_ncx_quebrado.epub", DEGRADADO, "EPUB 2 com toc.ncx truncado (XML quebrado).",
      "Abre; sumário cai para a lista de itens do spine (RF-17).")
def _():
    b = Book(version=2, chapters=3)
    data = b.get(f"{b.prefix}toc.ncx")
    b.put(f"{b.prefix}toc.ncx", data[: len(data) // 2])
    return b.zip()


@case("d18_capa_corrompida.epub", DEGRADADO,
      "Capa PNG com IDAT corrompido (CRC do chunk errado) e capa.xhtml normal.",
      "Abre; capa vira marcador/placeholder; texto normal.")
def _():
    b = Book(version=3, chapters=2, cover="png")
    name = f"{b.prefix}imagens/capa.png"
    png = bytearray(b.get(name))
    idat = png.index(b"IDAT")
    for k in range(idat + 8, min(idat + 60, len(png) - 20)):
        png[k] ^= 0x5A
    b.put(name, bytes(png))
    return b.zip()


@case("d19_imagem_dimensao_absurda.epub", DEGRADADO,
      "Capa PNG cujo IHDR declara 30000x30000 px e JPEG cujo SOF0 declara 65000x65000 px (dados minúsculos).",
      "Abre; o decodificador recusa pela dimensão ANTES de alocar; imagem vira \"[imagem]\"/placeholder.")
def _():
    jpeg_item = Item("img-jpeg", "imagens/enorme.jpg", "image/jpeg")
    b = Book(version=3, chapters=2, cover="png",
             extra_items=[(jpeg_item, make_jpeg(16, 16, declared_w=65000, declared_h=65000))])
    b.put(f"{b.prefix}imagens/capa.png", make_png_huge_header())
    body = '<h1>Imagem enorme</h1>\n<p><img src="imagens/enorme.jpg" alt="enorme"/></p>\n<p>Texto após a imagem.</p>'
    b.put(b.ch(1), xhtml("Imagem enorme", body).encode())
    return b.zip()


# ===========================================================================
# Saída
# ===========================================================================
LEGEND = {
    ABRIR: "abrir normalmente",
    DEGRADADO: "abrir com conteúdo degradado (partes puladas/substituídas, aviso curto)",
    REJEITAR: "recusar com mensagem amigável e voltar à biblioteca",
}


def sanity_check(path: pathlib.Path, c: Case) -> None:
    """Confere com zipfile (só leitura) os casos que devem ser ZIPs válidos."""
    must_be_valid_zip = c.file.startswith(("v", "m"))
    if not must_be_valid_zip:
        return
    with zipfile.ZipFile(path) as z:
        bad = z.testzip()
        assert bad is None, f"{c.file}: entrada corrompida {bad}"
        names = z.namelist()
        assert any(n.endswith(".opf") for n in names), f"{c.file}: sem OPF"


def write_manifest(rows: list[dict]) -> None:
    md = [
        "# Corpus de EPUBs de teste",
        "",
        "Gerado por `tools/fixtures/gen_epub_corpus.py` — **não edite à mão**; altere o script e rode",
        "`python -I tools/fixtures/gen_epub_corpus.py`. A mesma tabela existe em `manifest.json` para os",
        "testes automatizados no PC.",
        "",
        "Regra geral (RNF-06, RF-20, meta M-11): **nenhum caso pode reiniciar o aparelho** (sem *panic*,",
        "*watchdog* ou falta de memória). A coluna *Esperado* é o comportamento **mínimo aceitável**;",
        "*Ideal* (quando houver) é o comportamento desejável se couber no orçamento de memória.",
        "",
        "Categorias:",
        "",
        f"- **{ABRIR}** — {LEGEND[ABRIR]}.",
        f"- **{DEGRADADO}** — {LEGEND[DEGRADADO]}.",
        f"- **{REJEITAR}** — {LEGEND[REJEITAR]}. Mensagem padrão: \"{MSG_ERRO}\";",
        f"  DRM: \"{MSG_DRM}\".",
        "",
        "Esta é uma proposta de comportamento esperado para os testes; a decisão final cabe à",
        "arquitetura/ADRs. Se um ADR mudar uma categoria, atualize o script.",
        "",
        f"Total: **{len(rows)} casos** "
        f"({sum(r['categoria'] == ABRIR for r in rows)} {ABRIR}, "
        f"{sum(r['categoria'] == DEGRADADO for r in rows)} {DEGRADADO}, "
        f"{sum(r['categoria'] == REJEITAR for r in rows)} {REJEITAR}).",
        "",
        "| # | Arquivo | Bytes | Categoria | O que testa | Esperado no aparelho | Ideal |",
        "|---|---|---:|---|---|---|---|",
    ]

    def cell(s: str) -> str:
        # Escapa o que o Markdown interpretaria (tags, entidades, ênfase, barra de tabela).
        for a in ("\\", "|", "&", "<", ">", "*", "_"):
            s = s.replace(a, "\\" + a)
        return s.replace("\n", " ")

    for k, r in enumerate(rows, 1):
        exp = r["esperado"]
        if r["mensagem"]:
            exp += f" Mensagem: \"{r['mensagem']}\"."
        if r["texto_proibido"]:
            exp += f" O texto \"{r['texto_proibido']}\" nunca aparece."
        md.append(f"| {k} | `{r['arquivo']}` | {r['bytes']} | {r['categoria']} | {cell(r['testa'])} | "
                  f"{cell(exp)} | {cell(r['ideal'])} |")
    md += [
        "",
        "## Cobertura do corpus mínimo do RNF-06",
        "",
        "| Item do RNF-06 | Caso(s) |",
        "|---|---|",
        "| ZIP truncado | r07 |",
        "| CRC errado | d11 |",
        "| Sem `container.xml` | r01 |",
        "| OPF sem spine | r05, r06 |",
        "| XHTML mal formado | d03, d04, d05 |",
        "| Capítulo vazio | d07 |",
        "| Capítulo de vários MB | d08, d12 |",
        "| Codificação declarada errada | d06, v17 |",
        "| DRM | r11 (e v21 como falso positivo a evitar) |",
        "| Atributo gigante | d10 |",
        "| Aninhamento profundo | d09 |",
        "| Zip bomb / razão de compressão | d12, d15 |",
        "",
        "Hashes SHA-256 de cada arquivo estão em `manifest.json` (campo `sha256`).",
        "",
    ]
    (OUT / "MANIFEST.md").write_text("\n".join(md), encoding="utf-8", newline="\n")
    (OUT / "manifest.json").write_text(json.dumps({"gerador": "tools/fixtures/gen_epub_corpus.py",
                                                    "casos": rows}, ensure_ascii=False, indent=2) + "\n",
                                       encoding="utf-8", newline="\n")


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    names = [c.file for c in CASES]
    assert len(names) == len(set(names)), "nomes de caso duplicados"
    for old in OUT.glob("*.epub"):
        if old.name not in names:
            old.unlink()
    rows = []
    total = 0
    for c in CASES:
        data = c.build()
        path = OUT / c.file
        if not path.exists() or path.read_bytes() != data:
            path.write_bytes(data)
        sanity_check(path, c)
        total += len(data)
        rows.append({
            "arquivo": c.file, "categoria": c.category, "testa": c.tests, "esperado": c.expected,
            "ideal": c.ideal, "mensagem": c.message, "texto_proibido": c.marker_absent,
            "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
        })
    write_manifest(rows)
    print(f"{len(CASES)} casos gerados em {OUT.relative_to(ROOT).as_posix()} ({total} bytes no total)")
    for cat in (ABRIR, DEGRADADO, REJEITAR):
        print(f"  {cat}: {sum(c.category == cat for c in CASES)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
