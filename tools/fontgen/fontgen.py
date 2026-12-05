#!/usr/bin/env python3
"""TTF -> VLW (Processing/TFT_eSPI/LovyanGFX smooth font) restrito ao conjunto de glifos do RNF-11.

Formato conferido contra LovyanGFX 1.2.7, src/lgfx/v1/lgfx_fonts.cpp (VLWfont::loadFont,
updateFontMetric, drawChar). Tudo big-endian int32:
  cabecalho (24 B): glyphCount, version(11), yAdvance(tamanho), 0, ascent, descent
  tabela (28 B/glifo, ordenada por unicode): unicode, height, width, xAdvance, dY(topo), dX(esquerda), 0
  bitmaps: para cada glifo, width*height bytes de alfa 8 bits
Uso: python fontgen.py [--config fontgen.json]   (sem -I: o freetype-py fica no site-packages do usuario)
"""
import argparse
import json
import os
import struct
import sys

import freetype


def glyph_set(cfg):
    cps = set()
    for lo, hi in cfg["glyph_ranges"]:
        cps.update(range(int(lo, 16), int(hi, 16) + 1))
    cps.update(int(x, 16) for x in cfg["glyph_extra"])
    return sorted(cps)


def render(face, cp):
    idx = face.get_char_index(cp)
    if idx == 0:
        return None
    face.load_glyph(idx, freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_LIGHT)
    g = face.glyph
    bm = g.bitmap
    w, h = bm.width, bm.rows
    pitch = bm.pitch
    data = bytes(bm.buffer[r * pitch + c] for r in range(h) for c in range(w)) if w and h else b""
    adv = (g.advance.x + 32) >> 6
    return dict(cp=cp, w=w, h=h, adv=adv, top=g.bitmap_top, left=g.bitmap_left, data=data)


def build_vlw(ttf, size, cps):
    face = freetype.Face(ttf)
    face.set_pixel_sizes(0, size)
    glyphs = []
    for cp in cps:
        g = render(face, cp)
        if g is None:  # ausente na TTF: fica fora do VLW (o loader e o VlwMetrics usam o substituto)
            print(f"  aviso: U+{cp:04X} ausente em {os.path.basename(ttf)}, omitido", file=sys.stderr)
        else:
            glyphs.append(g)
    by = {g["cp"]: g for g in glyphs}
    ascent = by[ord("d")]["top"]
    descent = by[ord("p")]["h"] - by[ord("p")]["top"]
    # Mesmo calculo do VLWfont::loadFont (so glifos > 0xFF ou 0x21..0x9F, exceto 0x7F).
    max_asc, max_desc = ascent, descent
    for g in glyphs:
        u = g["cp"]
        if u > 0xFF or (0x20 < u < 0xA0 and u != 0x7F):
            max_asc = max(max_asc, g["top"])
            max_desc = max(max_desc, g["h"] - g["top"])
    y_advance = max_asc + max_desc
    # drawChar desenha U+0020 com spaceWidth = yAdvance*2/7 (ignora a tabela); gravamos o mesmo valor
    # na tabela para o layout (font::VlwMetrics) medir exatamente o que sera desenhado.
    by[0x20]["adv"] = y_advance * 2 // 7
    for g in glyphs:
        if not (0 <= g["adv"] <= 255 and -128 <= g["left"] <= 127):
            raise SystemExit(f"glifo U+{g['cp']:04X} fora da faixa uint8/int8 do loader")
    out = bytearray(struct.pack(">6i", len(glyphs), 11, size, 0, ascent, descent))
    for g in glyphs:
        out += struct.pack(">7i", g["cp"], g["h"], g["w"], g["adv"], g["top"], g["left"], 0)
    for g in glyphs:
        out += g["data"]
    return bytes(out)


def c_array(name, blob, notice_path, ttf, size, font_name):
    notice = open(notice_path, encoding="utf-8").read().strip().splitlines()
    head = "\n".join(" * " + l if l else " *" for l in notice[:6])
    lines = []
    for i in range(0, len(blob), 16):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in blob[i:i + 16]) + ",")
    return f"""// GERADO por tools/fontgen/fontgen.py - nao edite. Fonte: {os.path.basename(ttf)}, {size} px, glifos do RNF-11.
/*
 * Este arquivo contem uma versao modificada (subset convertido para VLW) da fonte {font_name}.
 * A fonte continua sob a SIL Open Font License 1.1; o texto completo esta em data/fonts/OFL.txt
 * (copia de {notice_path}). Nenhum Reserved Font Name e declarado.
{head}
 */
#pragma once
#include <cstddef>
#include <cstdint>
#ifndef PROGMEM
#define PROGMEM
#endif

namespace cyd::ui {{
alignas(4) inline constexpr uint8_t {name}[] PROGMEM = {{
{chr(10).join(lines)}
}};
inline constexpr size_t {name}Size = sizeof({name});
}}  // namespace cyd::ui
"""


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default=os.path.join(here, "fontgen.json"))
    args = ap.parse_args()
    cfg = json.load(open(args.config, encoding="utf-8"))
    cps = glyph_set(cfg)
    assert len(cps) == 326, len(cps)
    for job in cfg["jobs"]:
        ttf = os.path.join(here, job["ttf"])
        out = os.path.normpath(os.path.join(here, job["out"]))
        blob = build_vlw(ttf, job["size"], cps)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        if "c_array" in job:
            text = c_array(job["c_array"], blob, job["notice"], job["ttf"], job["size"],
                           job.get("font_name", "Noto Sans"))
            open(out, "w", encoding="utf-8", newline="\n").write(text)
        else:
            open(out, "wb").write(blob)
        print(f"{out}: {os.path.getsize(out)} B ({struct.unpack(">i", blob[:4])[0]} glifos, VLW {len(blob)} B)")


if __name__ == "__main__":
    sys.exit(main())
