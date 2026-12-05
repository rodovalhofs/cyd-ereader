# ADR-0011: GCC do MSYS2 no PATH + saída UTF-8; repassa argumentos (ex.: -f test_text).
$env:PATH = "C:\msys64\mingw64\bin;" + $env:PATH
$env:PYTHONIOENCODING = "utf-8"
Set-Location (Split-Path -Parent $PSScriptRoot)
python -m platformio test -e native @args
exit $LASTEXITCODE
