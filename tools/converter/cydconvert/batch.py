"""Processamento em lote: descoberta, nomes, gravação verificada e idempotente, relatório (RF-28 a RF-32).

Estado das execuções: `<books>/.cyd-convert.json`. Começa com ponto, então o firmware o ignora
(ADR-0012 §1), e fica fora de `/.cyd`, que é do firmware.
"""
from __future__ import annotations

import hashlib
import json
import os
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath

from . import __version__
from .epub import BookError, BookSkipped, EpubOptions, html_to_epub, optimize_epub
from .naming import book_path, unique_path
from .textenc import convert_txt

STATE_FILE = ".cyd-convert.json"
TMP_SUFFIX = ".cydtmp"
UNKNOWN_AUTHOR = "Autor desconhecido"
KINDS = {".epub": "epub", ".txt": "txt", ".html": "html", ".htm": "html", ".xhtml": "html"}
OUT_EXT = {"epub": ".epub", "txt": ".txt", "html": ".epub"}

CONVERTED, UPDATED, UNCHANGED, SKIPPED, ERROR = "convertido", "atualizado", "inalterado", "ignorado", "erro"


@dataclass
class BatchOptions:
    out: Path
    force: bool = False
    dry_run: bool = False
    by_author: bool = False
    ascii_names: bool = False
    strip_gutenberg: bool = False
    epub: EpubOptions = field(default_factory=EpubOptions)

    def fingerprint(self) -> str:
        data = {
            "v": __version__, "cover": list(self.epub.cover_size), "keep_cover": self.epub.keep_cover,
            "chapter": self.epub.max_chapter_bytes, "gutenberg": self.strip_gutenberg,
            "author": self.by_author, "ascii": self.ascii_names,
        }
        return hashlib.sha1(json.dumps(data, sort_keys=True).encode()).hexdigest()[:16]


@dataclass
class Item:
    source: Path
    display: str
    collections: list[str]
    kind: str | None


@dataclass
class Outcome:
    status: str
    source: str
    dest: str | None = None
    reason: str = ""
    warnings: list[str] = field(default_factory=list)


def books_dir(out: Path) -> Path:
    """`--out D:\\` grava em `D:\\books`; `--out D:\\books` também (sem `books\\books`)."""
    return out if out.name.casefold() == "books" else out / "books"


def _inside(path: Path, parent: Path) -> bool:
    try:
        path.relative_to(parent)
        return True
    except ValueError:
        return False


def discover(inputs: list[Path], exclude: Path) -> list[Item]:
    items: list[Item] = []
    seen: set[Path] = set()
    exclude = exclude.resolve()
    for root in inputs:
        root = root.resolve()
        if root.is_file():
            if root not in seen:
                seen.add(root)
                items.append(Item(root, root.name, [], KINDS.get(root.suffix.lower())))
            continue
        found = []
        for path in root.rglob("*"):
            rel = path.relative_to(root)
            if any(part.startswith(".") for part in rel.parts) or not path.is_file():
                continue
            if _inside(path.resolve(), exclude):
                continue
            found.append((rel.as_posix().casefold(), rel, path))
        for _, rel, path in sorted(found):
            if path.resolve() in seen:
                continue
            seen.add(path.resolve())
            items.append(Item(path, rel.as_posix(), list(rel.parent.parts), KINDS.get(path.suffix.lower())))
    return items


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _file_sha(path: Path) -> str | None:
    try:
        return _sha(path.read_bytes())
    except OSError:
        return None


class _State:
    def __init__(self, books: Path):
        self.path = books / STATE_FILE
        try:
            self.entries: dict[str, dict] = json.loads(self.path.read_text(encoding="utf-8"))["livros"]
        except (OSError, ValueError, KeyError, TypeError):
            self.entries = {}

    def lookup_source(self, source: Path, source_sha: str, fp: str) -> tuple[str, dict] | None:
        for dest, entry in self.entries.items():
            if entry.get("origem") == str(source) and entry.get("sha_origem") == source_sha \
                    and entry.get("opcoes") == fp:
                return dest, entry
        return None

    def save(self, books: Path) -> None:
        self.entries = {d: e for d, e in self.entries.items() if (books / d).is_file()}
        data = json.dumps({"ferramenta": f"cyd-convert {__version__}", "livros": self.entries},
                          ensure_ascii=False, indent=1, sort_keys=True)
        try:
            if self.path.read_text(encoding="utf-8") == data:
                return  # nada mudou: não toca no cartão
        except OSError:
            pass
        tmp = self.path.with_name(self.path.name + TMP_SUFFIX)
        tmp.write_text(data, encoding="utf-8")
        os.replace(tmp, self.path)


def _write_verified(dest: Path, data: bytes) -> None:
    """Grava num temporário oculto, confere o conteúdo relido e só então troca (RF-31)."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_name(f".{dest.name}{TMP_SUFFIX}")
    try:
        with open(tmp, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        if _file_sha(tmp) != _sha(data):
            raise OSError("a cópia relida difere do original")
        os.replace(tmp, dest)
        if _file_sha(dest) != _sha(data):
            raise OSError("o arquivo gravado difere do original")
    finally:
        if tmp.exists():
            tmp.unlink()


def _convert(item: Item, raw: bytes, options: BatchOptions) -> tuple[bytes, str | None, list[str]]:
    """Devolve (bytes de saída, autor, avisos). Levanta BookSkipped/BookError."""
    if item.kind == "txt":
        result = convert_txt(raw, options.strip_gutenberg)
        if result.empty:
            raise BookSkipped("arquivo vazio ou só com espaços")
        warnings = list(result.warnings)
        if result.encoding != "utf-8":
            warnings.insert(0, f"convertido de {result.encoding.upper()} para UTF-8")
        return result.data, result.author, warnings
    if item.kind == "epub":
        result = optimize_epub(raw, item.source.name, options.epub)
    else:
        result = html_to_epub(raw, item.source.name, options.epub)
    return result.data, (result.authors[0] if result.authors else None), list(result.warnings)


def run_batch(inputs: list[Path], options: BatchOptions) -> list[Outcome]:
    books = books_dir(options.out)
    state = _State(books)
    fp = options.fingerprint()
    taken: set[str] = set()
    outcomes: list[Outcome] = []

    for item in discover(inputs, books):
        if item.kind is None:
            outcomes.append(Outcome(SKIPPED, item.display,
                                    reason=f"formato não suportado ({item.source.suffix.lower() or 'sem extensão'})"))
            continue
        try:
            raw = item.source.read_bytes()
        except OSError as exc:
            outcomes.append(Outcome(ERROR, item.display, reason=f"não foi possível ler: {exc.strerror or exc}"))
            continue
        source_sha = _sha(raw)

        # caminho rápido: mesma origem, mesmas opções, saída intacta
        known = None if options.force else state.lookup_source(item.source, source_sha, fp)
        if known and known[0].casefold() not in taken and _file_sha(books / known[0]) == known[1].get("sha_saida"):
            taken.add(known[0].casefold())
            outcomes.append(Outcome(UNCHANGED, item.display, "books/" + known[0]))
            continue

        try:
            data, author, warnings = _convert(item, raw, options)
        except BookSkipped as exc:
            outcomes.append(Outcome(SKIPPED, item.display, reason=str(exc)))
            continue
        except BookError as exc:
            outcomes.append(Outcome(ERROR, item.display, reason=str(exc)))
            continue
        except Exception as exc:  # noqa: BLE001 - RNF-18: um livro com falha não interrompe o lote
            outcomes.append(Outcome(ERROR, item.display, reason=f"falha inesperada: {type(exc).__name__}: {exc}"))
            continue

        collections = [author or UNKNOWN_AUTHOR] if options.by_author else item.collections
        rel = unique_path(book_path(collections, item.source.stem, OUT_EXT[item.kind], options.ascii_names), taken)
        key = rel.as_posix()
        dest = books / PurePosixPath(key)
        out_sha = _sha(data)
        existing = _file_sha(dest) if dest.is_file() else None
        recorded = state.entries.get(key, {}).get("sha_saida")

        if existing is None:
            status = CONVERTED
        elif options.force:
            status = CONVERTED
        elif existing == out_sha:
            status = UNCHANGED
        elif existing == recorded:
            status = UPDATED
        else:
            outcomes.append(Outcome(ERROR, item.display, "books/" + key,
                                    "já existe um arquivo diferente no destino (use --force para substituir)",
                                    warnings))
            continue

        if status != UNCHANGED and not options.dry_run:
            try:
                _write_verified(dest, data)
            except OSError as exc:
                outcomes.append(Outcome(ERROR, item.display, "books/" + key, f"falha ao gravar: {exc}", warnings))
                continue
        state.entries[key] = {"origem": str(item.source), "sha_origem": source_sha, "opcoes": fp,
                              "sha_saida": out_sha}
        outcomes.append(Outcome(status, item.display, "books/" + key, warnings=warnings))

    if not options.dry_run and books.exists():
        state.save(books)
    return outcomes


# --------------------------------------------------------------------------------------------------
# Relatório
# --------------------------------------------------------------------------------------------------

SUMMARY = [(CONVERTED, "convertidos"), (UPDATED, "atualizados"), (UNCHANGED, "inalterados"),
           (SKIPPED, "ignorados"), (ERROR, "erros")]
MAX_WARNINGS = 5


def _fit(text: str, width: int) -> str:
    return text if len(text) <= width else "…" + text[-(width - 1):]


def format_report(outcomes: list[Outcome], dry_run: bool = False) -> str:
    lines = []
    if dry_run:
        lines.append("Simulação (--dry-run): nada foi gravado.\n")
    width = min(48, max([len("Origem")] + [len(o.source) for o in outcomes]))
    lines.append(f"{'Situação':<11} {'Origem':<{width}} Destino / motivo")
    lines.append(f"{'-' * 11} {'-' * width} {'-' * 30}")
    for o in outcomes:
        detail = o.dest or ""
        if o.reason:
            detail = f"{detail} — {o.reason}" if detail else o.reason
        lines.append(f"{o.status:<11} {_fit(o.source, width):<{width}} {detail}")
        for w in o.warnings[:MAX_WARNINGS]:
            lines.append(f"{'':<11} {'':<{width}}   aviso: {w}")
        if len(o.warnings) > MAX_WARNINGS:
            lines.append(f"{'':<11} {'':<{width}}   (+{len(o.warnings) - MAX_WARNINGS} avisos)")
    counts = {status: sum(1 for o in outcomes if o.status == status) for status, _ in SUMMARY}
    lines.append("")
    lines.append("Resumo: " + " | ".join(f"{label}: {counts[status]}" for status, label in SUMMARY))
    return "\n".join(lines)
