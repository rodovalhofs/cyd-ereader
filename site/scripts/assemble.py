#!/usr/bin/env python3
"""Monta o site publicável: site/ + imagens de docs/images (com subpastas) + firmware da Release (opcional).

Usado pelo workflow do Pages (.github/workflows/pages.yml) e no desenvolvimento local. Só biblioteca
padrão do Python; nenhum build step do HTML/CSS/JS (os arquivos vão como estão).

  python site/scripts/assemble.py _site --firmware fw/     # publicação (fw/ = assets da Release)
  python site/scripts/assemble.py site                     # local: só copia as imagens para site/img
  python site/scripts/assemble.py site --firmware fw/      # local, com o instalador funcionando

Em --firmware, espera a imagem completa cyd-ereader-X.Y.Z.bin (gravada em 0x0) e, se houver, o
SHA256SUMS.txt (conferido) e o release.json ({"tagName", "publishedAt", "url"} do `gh release view`).
Gera firmware/manifest.json (ESP Web Tools) e firmware/release.json (versão, data e link das notas).
"""
import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path

SITE = Path(__file__).resolve().parent.parent
REPO_ROOT = SITE.parent
IMAGES = REPO_ROOT / "docs" / "images"
# O conversor de quadrinhos tem uma fonte só, a da página de envio da placa (issue #58).
COMICS_JS = REPO_ROOT / "lib" / "recv" / "web" / "quadrinhos.js"
# Fica fora do site publicado: testes, ferramentas e arquivos de desenvolvimento.
EXCLUDE = {"test", "scripts", "node_modules", "package.json", "package-lock.json", "README.md", "img", "firmware"}
FULL_IMAGE = re.compile(r"^cyd-ereader-(\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?)\.bin$")


def copy_site(out: Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    for item in SITE.iterdir():
        if item.name in EXCLUDE or item.name.startswith("."):
            continue
        dest = out / item.name
        if item.is_dir():
            shutil.copytree(item, dest, dirs_exist_ok=True)
        else:
            shutil.copy2(item, dest)


def copy_images(out: Path) -> None:
    """docs/images/**.png -> img/, mantendo as subpastas (docs/images/device/x.png -> img/device/x.png)."""
    dest = out / "img"
    dest.mkdir(parents=True, exist_ok=True)
    for png in sorted(IMAGES.rglob("*.png")):
        rel = png.relative_to(IMAGES)
        (dest / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(png, dest / rel)
        print(f"imagem: img/{rel.as_posix()}")


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 16), b""):
            h.update(block)
    return h.hexdigest()


def copy_firmware(src: Path, out: Path) -> str:
    # Só a imagem completa: os apps avulsos (-app até a 0.6.0; -leitor e -rede desde a 0.7.0) ficam de fora.
    images = [p for p in src.glob("cyd-ereader-*.bin")
              if FULL_IMAGE.match(p.name) and not p.name.endswith(("-app.bin", "-leitor.bin", "-rede.bin"))]
    if len(images) != 1:
        sys.exit(f"erro: esperava UMA imagem completa cyd-ereader-X.Y.Z.bin em {src}, achei {[p.name for p in images]}")
    image = images[0]
    version = FULL_IMAGE.match(image.name).group(1)
    if image.stat().st_size < 64 * 1024:
        sys.exit(f"erro: {image.name} pequeno demais ({image.stat().st_size} bytes)")
    with image.open("rb") as f:
        head = f.read(0x1001)
    # imagem completa: 0x1000 começa com o bootloader (byte mágico 0xE9 das imagens do ESP32)
    if len(head) <= 0x1000 or head[0x1000] != 0xE9:
        sys.exit(f"erro: {image.name} não parece uma imagem completa para 0x0 (sem bootloader em 0x1000)")

    sums = src / "SHA256SUMS.txt"
    if sums.exists():
        expected = {}
        for line in sums.read_text(encoding="utf-8").splitlines():
            parts = line.split()
            if len(parts) == 2:
                expected[parts[1].lstrip("*")] = parts[0].lower()
        if image.name in expected and expected[image.name] != sha256(image):
            sys.exit(f"erro: SHA-256 de {image.name} não bate com o SHA256SUMS.txt")
        print(f"sha256 conferido: {image.name}")

    fw = out / "firmware"
    fw.mkdir(parents=True, exist_ok=True)
    for old in fw.glob("cyd-ereader-*.bin"):
        old.unlink()
    shutil.copy2(image, fw / image.name)
    if sums.exists():
        shutil.copy2(sums, fw / "SHA256SUMS.txt")

    manifest = {
        "$schema": "https://esphome.github.io/esp-web-tools/manifest.schema.json",
        "name": "cyd-ereader",
        "version": version,
        # O firmware não fala Improv: não esperar 10 s por ele depois de gravar.
        "new_install_improv_wait_time": 0,
        "builds": [{"chipFamily": "ESP32", "parts": [{"path": image.name, "offset": 0}]}],
    }
    (fw / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    release = {"version": version}
    meta = src / "release.json"
    if meta.exists():
        data = json.loads(meta.read_text(encoding="utf-8"))
        if data.get("publishedAt"):
            release["date"] = data["publishedAt"]
        if data.get("url"):
            release["url"] = data["url"]
        if data.get("tagName"):
            release["tag"] = data["tagName"]
    (fw / "release.json").write_text(json.dumps(release, indent=2) + "\n", encoding="utf-8")
    print(f"firmware: firmware/{image.name} (v{version}), manifest.json e release.json")
    return version


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=Path, help="pasta de saída (use a própria site/ para desenvolver)")
    ap.add_argument("--firmware", type=Path, help="pasta com os assets da Release")
    a = ap.parse_args()
    out = a.out.resolve()
    if out != SITE:
        if out.exists():
            shutil.rmtree(out)
        copy_site(out)
    copy_images(out)
    shutil.copy2(COMICS_JS, out / "assets" / "js" / "lib" / "quadrinhos.js")
    if a.firmware:
        copy_firmware(a.firmware, out)
    else:
        print("sem --firmware: a página Instalar mostra o aviso de firmware ausente")
    print(f"ok: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
