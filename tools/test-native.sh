#!/usr/bin/env bash
# ADR-0011: GCC do MSYS2 no PATH + saída UTF-8; repassa argumentos (ex.: -f test_text).
export PATH="/c/msys64/mingw64/bin:$PATH"
export PYTHONIOENCODING=utf-8
cd "$(dirname "$0")/.." || exit 1
exec python -m platformio test -e native "$@"
