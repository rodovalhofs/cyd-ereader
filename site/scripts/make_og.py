#!/usr/bin/env python3
"""Gera site/og.png (1280×640) para o Open Graph/Twitter a partir das capturas de docs/images, no visual
do site (tokens do Material Design 3, semente âmbar). Rodar de novo quando as capturas mudarem:

  python site/scripts/make_og.py
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SITE = Path(__file__).resolve().parent.parent
ROOT = SITE.parent
FONTS = ROOT / "tools" / "fontgen" / "ttf"
W, H = 1280, 640

# Tokens do tema claro (assets/css/tokens.css).
SURFACE = "#fff8f5"
SURFACE_CONTAINER = "#faebe0"
PRIMARY = "#855318"
PRIMARY_CONTAINER = "#ffdcbe"
ON_PRIMARY_CONTAINER = "#693c00"
ON_SURFACE = "#211a14"
ON_SURFACE_VARIANT = "#51443a"


def font(rel: str, size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(FONTS / rel), size)


def crop_screen(img: Image.Image, box) -> Image.Image:
    return img.crop(box)


def rounded(img: Image.Image, radius: int) -> Image.Image:
    mask = Image.new("L", img.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, img.size[0] - 1, img.size[1] - 1), radius, fill=255)
    out = img.convert("RGBA")
    out.putalpha(Image.composite(out.getchannel("A"), Image.new("L", img.size, 0), mask))
    return out


def main() -> None:
    og = Image.new("RGB", (W, H), SURFACE)
    d = ImageDraw.Draw(og)

    # Painel das capturas à direita (surface-container, canto extra-large de 28 px).
    panel = (640, 40, W - 40, H - 40)
    d.rounded_rectangle(panel, 28, fill=SURFACE_CONTAINER)

    screens = Image.open(ROOT / "docs/images/screens.png").convert("RGBA")  # 1080×408, 4 telas
    themes = Image.open(ROOT / "docs/images/themes.png").convert("RGBA")    # 1080×792, 7 temas
    # Telas sem as legendas: leitura clara, sépia, escura (topo das capturas, ~250×335 cada).
    tiles = [
        crop_screen(screens, (18, 16, 270, 350)),
        crop_screen(screens, (282, 16, 534, 350)),
        crop_screen(screens, (546, 16, 798, 350)),
        crop_screen(themes, (150, 402, 402, 734)),   # Vista
        crop_screen(themes, (18, 18, 270, 350)),     # Clássico
        crop_screen(themes, (678, 402, 930, 734)),   # Noturno
    ]
    tw, th = 176, 234
    gap = 16
    x0 = panel[0] + (panel[2] - panel[0] - (3 * tw + 2 * gap)) // 2
    y0 = panel[1] + (panel[3] - panel[1] - (2 * th + gap)) // 2
    for i, tile in enumerate(tiles):
        t = tile.copy()
        t.thumbnail((tw, th), Image.LANCZOS)
        cx = x0 + (i % 3) * (tw + gap) + (tw - t.size[0]) // 2
        cy = y0 + (i // 3) * (th + gap) + (th - t.size[1]) // 2
        og.paste(t, (cx, cy), t)

    # Logotipo (primary-container + glifo do livro desenhado) e textos à esquerda.
    d.rounded_rectangle((64, 72, 136, 144), 18, fill=PRIMARY_CONTAINER)
    # livro aberto estilizado: duas páginas com linhas de texto
    d.rounded_rectangle((76, 88, 98, 128), 4, fill=ON_PRIMARY_CONTAINER)
    d.rounded_rectangle((102, 88, 124, 128), 4, fill=ON_PRIMARY_CONTAINER)
    for ly in (98, 106, 114):
        d.line((80, ly, 94, ly), fill=PRIMARY_CONTAINER, width=2)
        d.line((106, ly, 120, ly), fill=PRIMARY_CONTAINER, width=2)
    d.text((156, 82), "cyd-ereader", font=font("literata/Literata-Regular.ttf", 44), fill=ON_SURFACE)

    title = font("literata/Literata-Regular.ttf", 52)
    lines = ["A Kindle-like", "e-book reader for", "the Cheap Yellow", "Display"]
    y = 200
    for i, line in enumerate(lines):
        d.text((64, y), line, font=title, fill=PRIMARY if i >= 2 else ON_SURFACE)
        y += 64
    body = font("noto/NotoSans-Regular.ttf", 23)
    d.text((64, y + 18), "Open-source firmware for the ESP32-2432S028.", font=body, fill=ON_SURFACE_VARIANT)
    d.text((64, y + 50), "Install from your browser, send books over USB.", font=body, fill=ON_SURFACE_VARIANT)

    out = SITE / "og.png"
    og.save(out, optimize=True)
    print(f"ok: {out} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
