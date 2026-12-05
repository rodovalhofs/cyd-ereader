#!/usr/bin/env python3
"""Captura a tela do cyd-ereader pela serial e salva em PNG.

Uso:
  python tools/ota/shot.py --port COM5 --out tela.png
  python tools/ota/shot.py --port COM5 --out tela.png --tap 120 300   # toca antes e espera a tela mudar

O firmware redesenha a tela em faixas e transmite cada linha (comando "shot", src/app/AppConsole.cpp):
  SHOT BEGIN w=240 h=320 fmt=rgb565be-rle tela=<nome>
  SHOT <y> <base64 da linha comprimida (RLE de pixels RGB565 big-endian)>
  SHOT END crc32=<hex> linhas=<n> ms=<tempo>
O CRC-32 cobre os pixels crus; se não bater, o script avisa e sai com erro (a imagem é salva assim mesmo).
A porta abre com DTR/RTS baixos (o RTS reinicia a placa): ver serial_ota.py.
"""
import argparse
import base64
import os
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from serial_ota import open_port, read_line  # noqa: E402

from PIL import Image  # Pillow


def rle_decode(data: bytes, width: int) -> bytes:
    """Inverso de diag::rleEncodeRow: cabeçalho < 128 = h+1 literais; >= 128 = pixel repetido h-126 vezes."""
    out = bytearray()
    i = 0
    while i < len(data):
        h = data[i]
        i += 1
        if h < 128:
            n = (h + 1) * 2
            out += data[i:i + n]
            i += n
        else:
            out += data[i:i + 2] * (h - 126)
            i += 2
    if len(out) != width * 2:
        raise ValueError(f"linha com {len(out) // 2} pixels (esperado {width})")
    return bytes(out)


def rgb565_to_rgb888(row: bytes) -> bytes:
    out = bytearray()
    for k in range(0, len(row), 2):
        v = (row[k] << 8) | row[k + 1]
        r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
        out += bytes(((r * 527 + 23) >> 6, (g * 259 + 33) >> 6, (b * 527 + 23) >> 6))
    return bytes(out)


def capture(s, timeout: float = 90.0):
    s.reset_input_buffer()
    s.write(b"\nshot\n")
    end = time.time() + timeout
    width = height = 0
    screen = "?"
    rows: dict[int, bytes] = {}
    crc_dev = None
    while time.time() < end:
        line = read_line(s, max(0.1, end - time.time()))
        if line is None:
            continue
        if line.startswith("SHOT BEGIN"):
            kv = dict(p.split("=", 1) for p in line.split()[2:] if "=" in p)
            width, height, screen = int(kv["w"]), int(kv["h"]), kv.get("tela", "?")
            rows.clear()
        elif line.startswith("SHOT END"):
            kv = dict(p.split("=", 1) for p in line.split()[2:] if "=" in p)
            crc_dev = int(kv["crc32"], 16)
            print(f"  tela={screen} linhas={len(rows)} tempo na placa={kv.get('ms', '?')} ms")
            break
        elif line.startswith("SHOT erro"):
            raise SystemExit(line)
        elif line.startswith("SHOT ") and width:
            _, y, b64 = line.split(" ", 2)
            rows[int(y)] = rle_decode(base64.b64decode(b64), width)
        elif line:
            print(f"  | {line}")
    if crc_dev is None:
        raise SystemExit("sem SHOT END (placa dormindo, ocupada ou firmware sem o comando shot)")
    raw = b"".join(rows.get(y, b"\x00" * width * 2) for y in range(height))
    ok = len(rows) == height and (zlib.crc32(raw) & 0xFFFFFFFF) == crc_dev
    return width, height, raw, ok


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="COM5")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", default="tela.png")
    ap.add_argument("--tap", nargs=2, type=int, metavar=("X", "Y"), help="toca neste ponto antes da captura")
    ap.add_argument("--wait", type=float, default=1.5, help="espera depois do --tap (s)")
    ap.add_argument("--scale", type=int, default=1, help="amplia a imagem (2 = 480x640)")
    a = ap.parse_args()
    s = open_port(a.port, a.baud)
    try:
        if a.tap:
            s.reset_input_buffer()
            s.write(f"\ntap {a.tap[0]} {a.tap[1]}\n".encode())
            end = time.time() + a.wait
            while time.time() < end:
                line = read_line(s, max(0.1, end - time.time()))
                if line:
                    print(f"  | {line}")
        w, h, raw, ok = capture(s)
    finally:
        s.close()
    rgb = b"".join(rgb565_to_rgb888(raw[y * w * 2:(y + 1) * w * 2]) for y in range(h))
    img = Image.frombytes("RGB", (w, h), rgb)
    if a.scale > 1:
        img = img.resize((w * a.scale, h * a.scale), Image.NEAREST)
    img.save(a.out)
    print(f"{a.out}: {w}x{h}{'' if ok else '  AVISO: CRC-32 não bate (linhas perdidas ou corrompidas)'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
