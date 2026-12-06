#!/usr/bin/env python3
"""Gera site/og.png (1280×640) para o Open Graph/Twitter no visual do site ("Tela de verdade"): uma captura
do aparelho em escala 2× (vizinho mais próximo), no bezel preto, sobre a chapa amarela da placa, e o título
em Noto Sans à esquerda. Rodar de novo quando a captura mudar:

  python site/scripts/make_og.py
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SITE = Path(__file__).resolve().parent.parent
ROOT = SITE.parent
FONTS = ROOT / "tools" / "fontgen" / "ttf"
W, H = 1280, 640

# Tokens do tema claro (assets/css/tokens.css) e cores do aparelho (assets/css/site.css).
SURFACE = "#fef8f6"
ON_SURFACE = "#1e1b19"
ON_SURFACE_VARIANT = "#494645"
PRIMARY = "#874e00"
BOARD = "#f0c419"
BEZEL = "#101010"
SHOT = ROOT / "docs/images/device/page-d-gloria.png"


def font(rel: str, size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(FONTS / rel), size)


def main() -> None:
    og = Image.new("RGB", (W, H), SURFACE)
    d = ImageDraw.Draw(og)

    # Chapa amarela à direita, saindo pela borda de baixo; a tela a 2× (480×640) também continua para baixo.
    shot = Image.open(SHOT).convert("RGB").resize((480, 640), Image.NEAREST)
    bezel = 12
    sx, sy = W - 64 - 24 - bezel - 480, 64 + 24 + bezel
    d.rounded_rectangle((sx - bezel - 24, sy - bezel - 24, sx + 480 + bezel + 24, H + 40), 16, fill=BOARD)
    d.rounded_rectangle((sx - bezel, sy - bezel, sx + 480 + bezel, H + 40), 4, fill=BEZEL)
    og.paste(shot.crop((0, 0, 480, H - sy)), (sx, sy))

    ui = "noto/NotoSans-Regular.ttf"
    d.text((64, 72), "cyd-ereader", font=font(ui, 34), fill=ON_SURFACE)
    title = font(ui, 58)
    y = 172
    for line in ("Firmware that turns", "the Cheap Yellow", "Display into an", "e-book reader"):
        d.text((62, y), line, font=title, fill=ON_SURFACE, stroke_width=1, stroke_fill=ON_SURFACE)
        y += 70
    body = font(ui, 24)
    d.text((64, y + 28), "EPUB and TXT on the ESP32-2432S028.", font=body, fill=ON_SURFACE_VARIANT)
    d.text((64, y + 62), "Install from your browser, send books over USB.", font=body, fill=ON_SURFACE_VARIANT)
    d.text((64, y + 110), "rodovalhofs.github.io/cyd-ereader", font=font(ui, 22), fill=PRIMARY)

    out = SITE / "og.png"
    og.save(out, optimize=True)
    print(f"ok: {out} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
