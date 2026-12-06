"""Gera test/fixtures/qr/segno_vectors.txt: matrizes de referência para conferir lib/qr.

Uso (o segno NÃO é dependência do projeto; instale num diretório à parte só para isto):
    python -m pip install --target C:/tmp/segno_ref/lib segno==1.6.1
    python -I test/test_qr/make_vectors.py C:/tmp/segno_ref/lib

Cada vetor: uma linha "QR <ecc> <versão> <máscara> <conteúdo em hex>" seguida de <tamanho> linhas de 0/1
(sem zona de silêncio). Versão e máscara fixas: a comparação é módulo a módulo, máscara por máscara.
"""
import os
import sys

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "fixtures", "qr", "segno_vectors.txt")


def main() -> int:
    if len(sys.argv) > 1:
        sys.path.insert(0, sys.argv[1])
    import segno  # noqa: E402
    from segno import encoder  # noqa: E402

    # O segno 1.6.1 acrescenta 8 bits zero quando os dados + terminador já fecham um byte (o "8 - length % 8"
    # vira 8): um byte 0x00 a mais antes dos 0xEC/0x11. Os leitores ignoram, mas a ISO/IEC 18004 §7.4.10 só
    # completa até o byte; lib/qr segue a norma. Aqui o segno é corrigido para a comparação ser exata.
    def write_padding_bits(buff, version, length):
        if length % 8:
            buff.extend([0] * (8 - (length % 8)))

    encoder.write_padding_bits = write_padding_bits

    cases = []
    url = b"http://192.168.100.200/"
    for mask in range(8):
        cases.append(("m", None, mask, url))
    for ecc in "lmqh":
        cases.append((ecc, None, 3, b"http://192.168.0.23/"))
    cases.append(("m", 1, 0, b"HELLO"))
    cases.append(("l", None, 5, bytes(range(0x20, 0x20 + 100))))  # 100 bytes: versão 5-L
    cases.append(("l", None, 6, (b"cyd-ereader " * 12)[:134]))    # 134 bytes: 6-L cheia (2 blocos)
    cases.append(("q", None, 1, b"http://cyd-ereader.local/"))    # Q: blocos de tamanhos diferentes
    cases.append(("h", None, 7, "Coração".encode("utf-8") * 6))  # H, UTF-8
    lines = []
    for ecc, ver, mask, data in cases:
        q = segno.make_qr(data, error=ecc, version=ver, mask=mask, mode="byte", boost_error=False)
        rows = ["".join("1" if m else "0" for m in row) for row in q.matrix_iter(border=0)]
        lines.append(f"QR {ecc.upper()} {q.version} {q.mask} {data.hex()}")
        lines.extend(rows)
    with open(OUT, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(cases)} vetores em {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
