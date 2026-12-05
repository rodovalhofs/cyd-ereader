"""Versão do firmware para o build (PlatformIO extra_script, docs/versionamento.md).

Fonte única da versão: `[cyd] version` no platformio.ini (o build_flags gera CYD_FW_VERSION com ela).
Este script:
  1. valida a versão contra a expressão regular oficial do SemVer 2.0.0 (semver.org) e falha o build
     se ela for inválida;
  2. gera `cyd_build_info.h` no diretório de build com CYD_FW_BUILD = versão + metadados de build
     SemVer: "+g<hash curto do git>" e ".dirty" se a árvore tiver mudanças não commitadas
     (ex.: "0.2.0+g1a2b3c4.dirty"). Sem git, CYD_FW_BUILD = versão.
O cabeçalho só é regravado quando muda: só os .cpp que o incluem recompilam.

Uso fora do PlatformIO (conferir uma versão): python tools/version.py 0.2.0 1.0.0-rc.1
"""
import os
import re
import subprocess
import sys

# Expressão regular oficial sugerida em https://semver.org/ (SemVer 2.0.0, "Is there a suggested regular
# expression (RegEx) to check a SemVer string?"), variante com grupos numerados.
SEMVER_RE = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-((?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*)(?:\.(?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*))*))?"
    r"(?:\+([0-9a-zA-Z-]+(?:\.[0-9a-zA-Z-]+)*))?$"
)


def is_semver(text: str) -> bool:
    return SEMVER_RE.match(text) is not None


def git(project_dir: str, *args: str) -> str | None:
    try:
        out = subprocess.run(["git", *args], cwd=project_dir, capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() if out.returncode == 0 else None


def build_string(version: str, project_dir: str) -> str:
    short = git(project_dir, "rev-parse", "--short=7", "HEAD")
    if not short:
        return version
    status = git(project_dir, "status", "--porcelain")
    meta = "g" + short + (".dirty" if status else "")
    return f"{version}+{meta}"


def write_if_changed(path: str, text: str) -> None:
    try:
        with open(path, encoding="utf-8") as f:
            if f.read() == text:
                return
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def run_in_platformio(env) -> None:
    config = env.GetProjectConfig()
    version = config.get("cyd", "version").strip()
    if not is_semver(version):
        sys.stderr.write(f"version.py: [cyd] version = '{version}' não é SemVer 2.0.0 válido\n")
        env.Exit(1)
    project_dir = env.subst("$PROJECT_DIR")
    build = build_string(version, project_dir)
    if not is_semver(build):  # metadados gerados também precisam ser SemVer válidos
        sys.stderr.write(f"version.py: build '{build}' não é SemVer 2.0.0 válido\n")
        env.Exit(1)
    out_dir = os.path.join(env.subst("$BUILD_DIR"), "generated")
    header = (
        "// Gerado por tools/version.py a cada build. Não editar.\n"
        "#pragma once\n"
        f'#define CYD_FW_BUILD "{build}"\n'
    )
    write_if_changed(os.path.join(out_dir, "cyd_build_info.h"), header)
    env.Append(CPPPATH=[out_dir])
    print(f"cyd-ereader: versão {version}, build {build}")


try:
    Import("env")  # noqa: F821 — injetado pelo SCons/PlatformIO
except NameError:
    if __name__ == "__main__":
        bad = [v for v in sys.argv[1:] if not is_semver(v)]
        for v in sys.argv[1:]:
            print(f"{v}: {'ok' if is_semver(v) else 'INVÁLIDA'}")
        sys.exit(1 if bad else 0)
else:
    run_in_platformio(env)  # noqa: F821
