"""Capa: reduzida e recodificada como JPEG baseline (ADR-0008 §2, ADR-0006 §7).

O aparelho decodifica a capa com o decodificador JPEG da LovyanGFX (escala 1/2 a 1/8) e não lê PNG nem
JPEG progressivo. O ADR não fixa o tamanho; o padrão daqui é caber em 120×160 px, a miniatura da
biblioteca, sem ampliar.
"""
from __future__ import annotations

import io
import warnings

try:  # Pillow é opcional: sem ela, a capa é removida (com aviso)
    from PIL import Image
except ImportError:  # pragma: no cover - depende do ambiente
    Image = None

DEFAULT_COVER_SIZE = (120, 160)
MAX_SOURCE_SIDE = 12000
MAX_SOURCE_PIXELS = 60_000_000


def make_cover(data: bytes, size: tuple[int, int] = DEFAULT_COVER_SIZE) -> tuple[bytes | None, str | None]:
    """Devolve (jpeg, aviso). `jpeg` é None quando a capa não pôde ser aproveitada."""
    if Image is None:
        return None, "Pillow não instalada: capa removida (instale com `pip install pillow`)"
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            im = Image.open(io.BytesIO(data))
            w, h = im.size
            if w <= 0 or h <= 0 or w > MAX_SOURCE_SIDE or h > MAX_SOURCE_SIDE or w * h > MAX_SOURCE_PIXELS:
                return None, f"capa com dimensão absurda ({w}x{h}): removida"
            if im.format == "JPEG":
                im.draft("RGB", size)
            im.load()
            if im.mode in ("RGBA", "LA", "PA") or (im.mode == "P" and "transparency" in im.info):
                im = im.convert("RGBA")
                bg = Image.new("RGB", im.size, (255, 255, 255))
                bg.paste(im, mask=im.getchannel("A"))
                im = bg
            elif im.mode != "RGB":
                im = im.convert("RGB")
            im.thumbnail(size, Image.LANCZOS)
            out = io.BytesIO()
            im.save(out, "JPEG", quality=85, progressive=False, optimize=False)
            return out.getvalue(), None
    except Exception as exc:  # noqa: BLE001 - qualquer falha de imagem vira aviso, nunca erro do livro
        return None, f"capa ilegível ({type(exc).__name__}): removida"
