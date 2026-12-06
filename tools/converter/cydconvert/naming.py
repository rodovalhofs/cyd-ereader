"""Nomes de arquivo e pasta seguros para FAT32 e para o limite de caminho do firmware.

O firmware guarda caminhos em buffers de 160 bytes (`kPathMax`, ADR-0012 e `src/ui/*Screen.h`), com o NUL:
o caminho completo no aparelho (`/books/...`) tem no máximo 159 bytes em UTF-8.
"""
from __future__ import annotations

import re
import unicodedata
from pathlib import PurePosixPath

DEVICE_PREFIX = "/books/"
DEVICE_PATH_MAX = 159          # bytes UTF-8, sem o NUL
MAX_COLLECTION_DEPTH = 4       # ADR-0012 §1
MIN_STEM_BYTES = 24            # o nome do livro tem prioridade sobre as coleções
MIN_COLLECTION_BYTES = 8
DEFAULT_NAME = "livro"

_RESERVED = {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)), *(f"LPT{i}" for i in range(1, 10))}
_TRANSLATE = str.maketrans({
    ":": " - ", "/": "-", "\\": "-", "|": "-", '"': "'",
    "<": None, ">": None, "?": None, "*": None,
})
_ASCII_FOLD = str.maketrans({
    "—": "-", "–": "-", "‒": "-", "―": "-", "“": "'", "”": "'", "„": "'", "«": "'", "»": "'",
    "‘": "'", "’": "'", "‚": "'", "…": "...", "ß": "ss", "æ": "ae", "Æ": "AE", "œ": "oe", "Œ": "OE",
    "ø": "o", "Ø": "O", "ł": "l", "Ł": "L", "đ": "d", "Đ": "D", "þ": "th", "Þ": "Th",
})


def _to_ascii(text: str) -> str:
    text = unicodedata.normalize("NFKD", text.translate(_ASCII_FOLD))
    return "".join(ch for ch in text if not unicodedata.combining(ch)).encode("ascii", "ignore").decode()


def _cut_utf8(text: str, max_bytes: int) -> str:
    """Corta em até `max_bytes` bytes UTF-8 sem partir um code point."""
    raw = text.encode("utf-8")
    if len(raw) <= max_bytes:
        return text
    return raw[:max_bytes].decode("utf-8", "ignore")


def _tidy(text: str) -> str:
    text = re.sub(r"\s+", " ", text).strip(" ")
    text = text.lstrip(".").rstrip(". ").strip(" ")
    return text


def safe_component(name: str, ascii_names: bool = False, max_bytes: int = 200) -> str:
    """Um componente de caminho (pasta ou nome sem extensão) válido no FAT32 e visível no aparelho.

    Pastas e arquivos que começam com '.' são ignorados pelo firmware (ADR-0012), por isso o ponto
    inicial sai.
    """
    text = unicodedata.normalize("NFC", name)
    text = "".join(" " if (ord(ch) < 0x20 or ord(ch) == 0x7F) else ch for ch in text)
    text = text.translate(_TRANSLATE)
    if ascii_names:
        text = _to_ascii(text)
    text = re.sub(r"-( - )+|( - )+-", "-", text)
    text = _tidy(text)
    text = _tidy(_cut_utf8(text, max_bytes))
    if not text or not any(ch.isalnum() for ch in text):
        text = DEFAULT_NAME
    if text.split(".")[0].upper() in _RESERVED:
        text += "_"
    return text


def _fold_depth(parts: list[str]) -> list[str]:
    if len(parts) <= MAX_COLLECTION_DEPTH:
        return parts
    head = parts[: MAX_COLLECTION_DEPTH - 1]
    return head + [" - ".join(parts[MAX_COLLECTION_DEPTH - 1:])]


def _device_len(collections: list[str], stem: str, ext: str) -> int:
    rel = "/".join([*collections, stem + ext])
    return len((DEVICE_PREFIX + rel).encode("utf-8"))


def book_path(collections: list[str], stem: str, ext: str, ascii_names: bool = False) -> PurePosixPath:
    """Caminho relativo a `/books` para um livro, cabendo em `DEVICE_PATH_MAX`."""
    cols = _fold_depth([safe_component(c, ascii_names, 64) for c in collections if c.strip()])
    cols = [safe_component(c, ascii_names, 64) for c in cols]
    stem = safe_component(stem, ascii_names)
    ext = ext.lower()

    # 1) encurta as coleções (a mais longa primeiro) até sobrar espaço mínimo para o nome
    while cols and _device_len(cols, "x" * MIN_STEM_BYTES, ext) > DEVICE_PATH_MAX:
        i = max(range(len(cols)), key=lambda k: len(cols[k].encode("utf-8")))
        size = len(cols[i].encode("utf-8"))
        if size <= MIN_COLLECTION_BYTES:
            cols.pop()  # caso extremo: tira o nível mais fundo
            continue
        cols[i] = safe_component(_cut_utf8(cols[i], max(MIN_COLLECTION_BYTES, size - 8)), ascii_names, 64)

    # 2) corta o nome do livro no que sobrou
    budget = DEVICE_PATH_MAX - _device_len(cols, "", ext)
    if len(stem.encode("utf-8")) > budget:
        stem = _tidy(_cut_utf8(stem, budget)) or DEFAULT_NAME
    return PurePosixPath(*cols, stem + ext)


def unique_path(rel: PurePosixPath, taken: set[str]) -> PurePosixPath:
    """Evita colisão (o FAT não diferencia caixa) acrescentando ' (2)', ' (3)'…; registra em `taken`."""
    candidate = rel
    n = 1
    while candidate.as_posix().casefold() in taken:
        n += 1
        suffix = f" ({n})"
        stem, ext = rel.stem, rel.suffix
        budget = DEVICE_PATH_MAX - len((DEVICE_PREFIX + rel.parent.as_posix() + "/" + suffix + ext).encode("utf-8"))
        stem = _tidy(_cut_utf8(stem, budget)) or DEFAULT_NAME
        candidate = rel.with_name(stem + suffix + ext)
    taken.add(candidate.as_posix().casefold())
    return candidate
