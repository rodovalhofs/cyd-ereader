#!/usr/bin/env python3
"""cyd-convert — prepara EPUB, TXT e HTML para o leitor CYD (ADR-0008).

Uso: python tools/converter/cyd_convert.py C:\\Livros --out D:\\
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from cydconvert.cli import main  # noqa: E402

if __name__ == "__main__":
    sys.exit(main())
