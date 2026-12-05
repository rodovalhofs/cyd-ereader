"""Gera os vetores de teste do inflate (DEFLATE cru) em test/test_inflate/vectors/.

Uso: python -I test/test_inflate/make_vectors.py
Cada vetor: <nome>.deflate; vectors.txt lista "nome tamanho_descomprimido crc32_hex".
Os dados descomprimidos não são versionados: o teste confere tamanho + CRC-32.
"""
import os
import random
import sys
import zlib

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "vectors")


def raw_deflate(data: bytes, level: int, strategy: int = zlib.Z_DEFAULT_STRATEGY) -> bytes:
    c = zlib.compressobj(level, zlib.DEFLATED, -15, 9, strategy)
    return c.compress(data) + c.flush()


def main() -> int:
    os.makedirs(OUT, exist_ok=True)
    rnd = random.Random(20261205)
    words = ("o a de que e do da em um para é com não uma os no se na por mais as dos como mas foi ao ele "
             "das tem à seu sua ou ser quando muito há nos já está eu também só pelo pela até isso ela "
             "coração ação João mãe pão café avô").split()
    text = " ".join(rnd.choice(words) for _ in range(60000)).encode("utf-8")
    rand32k = bytes(rnd.getrandbits(8) for _ in range(32768))
    vectors = {
        "empty": (b"", 6, zlib.Z_DEFAULT_STRATEGY),
        "hello_fixed": (b"hello, hello, hello world", 6, zlib.Z_FIXED),
        "text_dynamic": (text, 9, zlib.Z_DEFAULT_STRATEGY),
        "text_stored": (text[:100000], 0, zlib.Z_DEFAULT_STRATEGY),
        "text_fixed": (text[:50000], 6, zlib.Z_FIXED),
        "zeros_1m": (b"a" * 1048576, 9, zlib.Z_DEFAULT_STRATEGY),
        "dist_32768": (rand32k + rand32k + rand32k[:1000], 9, zlib.Z_DEFAULT_STRATEGY),
        "huffman_only": (text[:20000], 6, zlib.Z_HUFFMAN_ONLY),
    }
    lines = []
    for name, (data, level, strategy) in vectors.items():
        comp = raw_deflate(data, level, strategy)
        with open(os.path.join(OUT, name + ".deflate"), "wb") as f:
            f.write(comp)
        lines.append(f"{name} {len(data)} {zlib.crc32(data):08x}")
    with open(os.path.join(OUT, "vectors.txt"), "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
