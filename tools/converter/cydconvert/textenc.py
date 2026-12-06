"""Detecção de codificação e normalização de TXT (ADR-0005 §7, ADR-0008 §3, RF-30).

A regra é a mesma do firmware (`lib/text/src/text/Encoding.cpp`), mas aplicada ao arquivo inteiro:
o PC faz a normalização definitiva, então não há motivo para olhar só os primeiros 16 KB.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field

UTF8_BOM = b"\xef\xbb\xbf"
_FFFD_BYTES = b"\xef\xbf\xbd"

# CP1252 → Unicode igual ao firmware (lib/text/src/text/Cp1252.cpp): os 5 bytes indefinidos viram U+FFFD.
_CP1252_HIGH = (
    0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
    0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178,
)
_CP1252_TABLE = {0x80 + i: cp for i, cp in enumerate(_CP1252_HIGH)}


def decode_cp1252(data: bytes) -> str:
    """CP1252 byte a byte; cobre o ISO-8859-1 (0xA0–0xFF coincidem)."""
    return data.decode("latin-1").translate(_CP1252_TABLE)


def detect_encoding(data: bytes) -> str:
    """Devolve 'utf-8', 'cp1252' ou 'iso-8859-1' (ADR-0005 §7: proporção válidas×4 ≥ inválidas)."""
    if data.startswith(UTF8_BOM):
        return "utf-8"
    decoded = data.decode("utf-8", "replace")
    invalid = decoded.count("�") - data.count(_FFFD_BYTES)
    if invalid == 0:
        return "utf-8"
    multibyte = sum(1 for ch in decoded if ord(ch) >= 0x80) - invalid
    if multibyte * 4 >= invalid:
        return "utf-8"
    # Só muda o rótulo do relatório: sem bytes 0x80–0x9F o arquivo é indistinguível de ISO-8859-1.
    return "cp1252" if any(0x80 <= b <= 0x9F for b in data) else "iso-8859-1"


def decode_text(data: bytes, encoding: str | None = None) -> tuple[str, str]:
    """Decodifica bytes de texto; devolve (texto, codificação usada)."""
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16", "replace"), "utf-16"
    enc = encoding or detect_encoding(data)
    if enc == "utf-8":
        body = data[len(UTF8_BOM):] if data.startswith(UTF8_BOM) else data
        return body.decode("utf-8", "replace"), enc
    return decode_cp1252(data), enc


def normalize_newlines(text: str) -> str:
    return text.replace("\r\n", "\n").replace("\r", "\n")


_GUT_START = re.compile(r"^\*{3}\s*START OF (THE|THIS) PROJECT GUTENBERG EBOOK.*$", re.M | re.I)
_GUT_END = re.compile(r"^\*{3}\s*END OF (THE|THIS) PROJECT GUTENBERG EBOOK.*$", re.M | re.I)
_GUT_AUTHOR = re.compile(r"^Author:\s*(.+?)\s*$", re.M)
_GUT_TITLE = re.compile(r"^Title:\s*(.+?)\s*$", re.M)


def strip_gutenberg_text(text: str) -> str:
    """Tira cabeçalho e rodapé do Project Gutenberg, se houver os marcadores; senão, não muda nada."""
    start = _GUT_START.search(text)
    if start:
        text = text[start.end():]
    end = _GUT_END.search(text)
    if end:
        text = text[: end.start()]
    if start or end:
        text = text.strip("\n") + "\n"
    return text


@dataclass
class TxtResult:
    data: bytes
    encoding: str
    empty: bool
    author: str | None = None
    title: str | None = None
    warnings: list[str] = field(default_factory=list)


def convert_txt(data: bytes, strip_gutenberg: bool = False) -> TxtResult:
    """TXT em qualquer codificação suportada → UTF-8 sem BOM, quebras `\n`."""
    text, enc = decode_text(data)
    text = normalize_newlines(text).replace("﻿", "").replace("\x00", "")
    head = text[:20000]
    author = _GUT_AUTHOR.search(head)
    title = _GUT_TITLE.search(head)
    warnings = []
    if enc == "utf-8" and text.count("�") > data.count(_FFFD_BYTES):
        warnings.append("bytes UTF-8 inválidos trocados por U+FFFD")
    if strip_gutenberg:
        text = strip_gutenberg_text(text)
    return TxtResult(
        data=text.encode("utf-8"),
        encoding=enc,
        empty=not text.strip(),
        author=author.group(1) if author else None,
        title=title.group(1) if title else None,
        warnings=warnings,
    )
