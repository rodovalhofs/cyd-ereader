"""Linha de comando do cyd-convert."""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

from . import __version__
from .batch import ERROR, BatchOptions, format_report, run_batch
from .cover import DEFAULT_COVER_SIZE
from .epub import DEFAULT_MAX_CHAPTER, EpubOptions


def _size(text: str) -> tuple[int, int]:
    m = re.fullmatch(r"\s*(\d{2,4})\s*[xX]\s*(\d{2,4})\s*", text)
    if not m:
        raise argparse.ArgumentTypeError("use LARGURAxALTURA, por exemplo 120x160")
    return int(m.group(1)), int(m.group(2))


def _chapter_kb(text: str) -> int:
    value = int(text)
    if not 16 <= value <= 4096:
        raise argparse.ArgumentTypeError("entre 16 e 4096 KB")
    return value


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="cyd-convert",
        description="Prepara EPUB, TXT e HTML para o leitor CYD: EPUB otimizado e TXT em UTF-8, "
                    "gravados em <destino>/books/<coleção>/.",
    )
    p.add_argument("entradas", nargs="+", type=Path, metavar="ENTRADA",
                   help="arquivos ou pastas (as subpastas viram coleções)")
    p.add_argument("-o", "--out", required=True, type=Path, metavar="DESTINO",
                   help="raiz do cartão (ex.: D:\\) ou qualquer pasta; grava em DESTINO\\books")
    p.add_argument("--by-author", action="store_true", help="organiza por autor em vez das subpastas")
    p.add_argument("--ascii-names", action="store_true", help="nomes de arquivo e pasta sem acentos")
    p.add_argument("--strip-gutenberg", action="store_true",
                   help="tira cabeçalho e rodapé do Project Gutenberg dos TXT")
    p.add_argument("--force", action="store_true", help="reconverte e substitui tudo, inclusive arquivos alheios")
    p.add_argument("-n", "--dry-run", action="store_true", help="mostra o que faria, sem gravar nada")
    p.add_argument("--cover-size", type=_size, default=DEFAULT_COVER_SIZE, metavar="LxA",
                   help="caixa máxima da capa em px (padrão: 120x160)")
    p.add_argument("--no-cover", action="store_true", help="remove também a capa")
    p.add_argument("--max-chapter-kb", type=_chapter_kb, default=DEFAULT_MAX_CHAPTER // 1024, metavar="KB",
                   help="divide capítulos XHTML maiores que isso (padrão: 256)")
    p.add_argument("--version", action="version", version=f"cyd-convert {__version__}")
    return p


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(errors="replace")
        except (AttributeError, ValueError):
            pass
    args = build_parser().parse_args(argv)
    missing = [str(p) for p in args.entradas if not p.exists()]
    if missing:
        print("cyd-convert: entrada não encontrada: " + ", ".join(missing), file=sys.stderr)
        return 2
    if args.out.exists() and not args.out.is_dir():
        print(f"cyd-convert: o destino não é uma pasta: {args.out}", file=sys.stderr)
        return 2
    options = BatchOptions(
        out=args.out, force=args.force, dry_run=args.dry_run, by_author=args.by_author,
        ascii_names=args.ascii_names, strip_gutenberg=args.strip_gutenberg,
        epub=EpubOptions(cover_size=args.cover_size, max_chapter_bytes=args.max_chapter_kb * 1024,
                         keep_cover=not args.no_cover),
    )
    outcomes = run_batch(args.entradas, options)
    print(format_report(outcomes, args.dry_run))
    return 1 if any(o.status == ERROR for o in outcomes) else 0
