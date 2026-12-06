"""Gera test/test_hyphen/oracle_words.txt: palavras do conto de teste com as quebras esperadas.

Uso: python -I test/test_hyphen/make_oracle.py
O oráculo é um Liang ingênuo em Python lido direto do .tex (dicionário de padrões, sem trie), independente
do gerador e do código C++. Formato: uma palavra por linha, com '|' nos pontos de quebra (mínimos 2 e 3).
"""
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TEX = os.path.join(ROOT, "tools", "hyphen", "patterns", "hyph-pt.tex")
TEXT = os.path.join(ROOT, "test", "fixtures", "txt", "pt_conto_utf8.txt")
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "oracle_words.txt")


def load_patterns():
    text = open(TEX, encoding="utf-8").read()
    marker = "\\patterns{"
    body = text[text.index(marker) + len(marker):]
    body = body[:body.index("}")]
    pats = {}
    for raw in body.split():
        letters = re.sub(r"\d", "", raw)
        if letters == "-":
            continue
        vals = [0] * (len(letters) + 1)
        k = 0
        for ch in raw:
            if ch.isdigit():
                vals[k] = int(ch)
            else:
                k += 1
        pats[letters] = vals
    return pats


def hyph(pats, word, lm=2, rm=3):
    w = "." + word.lower() + "."
    pts = [0] * (len(w) + 1)
    for i in range(len(w)):
        for j in range(i + 1, len(w) + 1):
            v = pats.get(w[i:j])
            if v:
                for k, x in enumerate(v):
                    pts[i + k] = max(pts[i + k], x)
    out = ""
    for k, ch in enumerate(word):
        if k >= lm and len(word) - k >= rm and pts[k + 1] % 2:
            out += "|"
        out += ch
    return out


def main():
    pats = load_patterns()
    words = sorted(set(re.findall(r"[A-Za-zÀ-ÖØ-öø-ÿ]{5,}", open(TEXT, encoding="utf-8").read())))
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        for wd in words:
            f.write(hyph(pats, wd) + "\n")
    print(f"{len(words)} palavras -> {OUT}")


if __name__ == "__main__":
    main()
