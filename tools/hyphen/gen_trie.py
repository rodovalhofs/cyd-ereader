r"""Compila padrões de hifenização TeX (hyph-utf8) num trie serializado para lib/hyphen (ADR-0007).

Uso (da raiz do projeto):
    python -I tools/hyphen/gen_trie.py tools/hyphen/patterns/hyph-pt.tex lib/hyphen/src/hyphen/PtTrie.inc

O arquivo .tex é tratado como dado NÃO confiável: tamanho limitado, só o bloco \patterns{...} é lido,
cada padrão é validado (letras minúsculas, '.', dígitos 0-9, comprimento) e qualquer coisa fora disso aborta
a geração. O bloco \hyphenation{...} (exceções; no hyph-pt só "hard-ware" e "soft-ware") é ignorado: o
formato não tem exceções, e palavras inglesas não são hifenizadas no aparelho (ADR-0007 §3).

Formato (little-endian), documentado também em lib/hyphen/src/hyphen/Liang.h:
    kTrie:  nó = [cabeçalho] [índice de vetor]? [filho]*
            cabeçalho: bits 0-5 = número de filhos (0..63); bit 6 = o nó tem vetor de valores
            filho interno: [símbolo]        [deslocamento do nó filho, u16]
            filho folha:   [símbolo | 0x80] [índice de vetor]     (folha = sem filhos, com valores)
            filhos ordenados por símbolo; raiz no deslocamento 0
    kValues: vetores [n] [par]*n, par = (posição << 4) | valor (posição 0..15, valor 1..9)
    kValueOffsets[índice] = início do vetor em kValues
Símbolos são índices 1..N no alfabeto (kAlphabet, ordenado), '.' incluso.
"""
import sys

MAX_INPUT = 256 * 1024
MAX_PATTERN = 15
MAX_PATTERNS = 20000
PATTERNS = "\\patterns{"


class Bad(Exception):
    pass


def parse_patterns(text: str):
    start = text.find(PATTERNS)
    if start < 0:
        raise Bad("bloco de padrões não encontrado")
    end = text.find("}", start)
    if end < 0:
        raise Bad("bloco de padrões sem fechamento")
    body = text[start + len(PATTERNS):end]
    pats = []
    for raw in body.split():
        if raw.startswith("%"):
            raise Bad(f"comentário dentro dos padrões: {raw!r}")
        if raw.strip("0123456789") == "-":
            # "1-" (quebra antes de um hífen explícito): o aparelho trata hífens fora do Liang (ADR-0007 §3).
            print(f"aviso: padrão {raw!r} ignorado (hífen explícito é tratado no código)", file=sys.stderr)
            continue
        letters, values = [], [0]
        for ch in raw:
            if ch.isdigit():
                if values[-1] != 0 or not ("0" <= ch <= "9"):
                    raise Bad(f"dígito inválido em {raw!r}")
                values[-1] = int(ch)
            elif ch == "." or (ch.isalpha() and ch == ch.lower() and ord(ch) < 0x250):
                letters.append(ch)
                values.append(0)
            else:
                raise Bad(f"caractere inválido {ch!r} em {raw!r}")
        if not letters or len(letters) > MAX_PATTERN:
            raise Bad(f"padrão vazio ou longo demais: {raw!r}")
        if "." in letters[1:-1]:
            raise Bad(f"'.' no meio do padrão: {raw!r}")
        pats.append(("".join(letters), values))
        if len(pats) > MAX_PATTERNS:
            raise Bad("padrões demais")
    return pats


def build(pats):
    alphabet = sorted({ch for p, _ in pats for ch in p})
    if len(alphabet) > 63:
        raise Bad("alfabeto grande demais")
    sym = {ch: i + 1 for i, ch in enumerate(alphabet)}
    root = {"kids": {}, "vals": None}
    for letters, values in pats:
        node = root
        for ch in letters:
            node = node["kids"].setdefault(sym[ch], {"kids": {}, "vals": None})
        if node["vals"] is not None:
            raise Bad(f"padrão repetido: {letters}")
        node["vals"] = [(pos, v) for pos, v in enumerate(values) if v]
    # Vetores de valores deduplicados: cada nó guarda só o índice (1 byte) na tabela.
    vecs, vec_index = [], {}

    def vidx(vals):
        key = tuple(vals)
        if key not in vec_index:
            if any(pos > 15 for pos, _ in vals):
                raise Bad("posição > 15")
            vec_index[key] = len(vecs)
            vecs.append(key)
            if len(vecs) > 255:
                raise Bad("vetores de valores demais")
        return vec_index[key]

    # Serializa em pré-ordem; os deslocamentos dos filhos são corrigidos depois. Filho folha (sem filhos,
    # com valores) é embutido na entrada do pai: [símbolo | 0x80] [índice do vetor].
    out = bytearray()
    fixups = []

    def emit(node):
        at = len(out)
        kids = sorted(node["kids"].items())
        vals = node["vals"]
        out.append(len(kids) | (0x40 if vals else 0))
        if vals:
            out.append(vidx(vals))
        slots = []
        for s, kid in kids:
            if not kid["kids"]:
                out.append(s | 0x80)
                out.append(vidx(kid["vals"]))
            else:
                out.append(s)
                slots.append((len(out), kid))
                out.extend(b"\0\0")
        for slot, kid in slots:
            fixups.append((slot, emit(kid)))
        return at

    emit(root)
    for slot, target in fixups:
        if target > 0xFFFF:
            raise Bad("trie maior que 64 KB")
        out[slot] = target & 0xFF
        out[slot + 1] = target >> 8
    values = bytearray()
    offsets = []
    for v in vecs:
        offsets.append(len(values))
        values.append(len(v))
        values.extend((pos << 4) | val for pos, val in v)
    return alphabet, bytes(out), bytes(values), offsets


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    src, dst = argv[1], argv[2]
    with open(src, "rb") as f:
        data = f.read(MAX_INPUT + 1)
    if len(data) > MAX_INPUT:
        raise Bad("arquivo de padrões grande demais")
    text = data.decode("utf-8")
    header = [ln[2:] if ln.startswith("% ") else ln[1:] for ln in text.splitlines() if ln.startswith("%")]
    pats = parse_patterns(text)
    alphabet, trie, values, offsets = build(pats)
    total = len(trie) + len(values) + 2 * len(offsets)
    lines = ["// GERADO por tools/hyphen/gen_trie.py a partir de " + src.replace("\\", "/") + " — não edite.",
             f"// {len(pats)} padrões, alfabeto de {len(alphabet)} símbolos; trie {len(trie)} B + valores "
             f"{len(values)} B + índice {2 * len(offsets)} B = {total} B.",
             "// Cabeçalho do arquivo de padrões (licença BSD-3, preservada como exige a licença):", "//"]
    lines += ["// " + h.rstrip() for h in header]
    lines.append("")
    lines.append("static const char32_t kAlphabet[] = {")
    lines.append("    " + ", ".join(f"0x{ord(c):04X}" for c in alphabet) + ",")
    lines.append("};")
    lines.append("static const uint8_t kTrie[] = {")
    for i in range(0, len(trie), 16):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in trie[i:i + 16]) + ",")
    lines.append("};")
    lines.append("static const uint8_t kValues[] = {")
    for i in range(0, len(values), 16):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in values[i:i + 16]) + ",")
    lines.append("};")
    lines.append("static const uint16_t kValueOffsets[] = {")
    for i in range(0, len(offsets), 16):
        lines.append("    " + ", ".join(str(o) for o in offsets[i:i + 16]) + ",")
    lines.append("};")
    with open(dst, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(pats)} padrões, alfabeto {len(alphabet)}, {total} bytes -> {dst}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except (Bad, UnicodeDecodeError) as e:
        print(f"erro: {e}", file=sys.stderr)
        sys.exit(1)
