#!/usr/bin/env python3
"""Gera o corpus de TXT de teste em test/fixtures/txt/.

Somente biblioteca padrão (Python 3.12). Determinístico e idempotente:
rodar duas vezes produz arquivos byte a byte idênticos.

Uso:  python -I tools/fixtures/gen_txt_corpus.py

Todo o texto em português deste arquivo foi escrito pelo próprio projeto
(não é transcrição de obra de terceiros) e é distribuído sob a mesma licença
do repositório (GPL-3.0). Ver test/fixtures/README.md.
"""

from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "test" / "fixtures" / "txt"

# ---------------------------------------------------------------------------
# Texto-mestre (original do projeto). Restrito a caracteres codificáveis em
# CP1252, para que a versão CP1252 seja uma transcodificação exata.
# ---------------------------------------------------------------------------
MASTER = """\
A estação de Piraquara

I

Quando o trem parou na estação de Piraquara, já passava das seis, e o céu tinha aquela cor de chá fraco que só se vê no fim do inverno. Joaquim desceu com a mala de couro numa das mãos e o chapéu na outra, porque o vento insistia em levá-lo. Ninguém o esperava. O chefe da estação, um homem baixo e de bigode grisalho, olhou-o por cima dos óculos e voltou ao seu caderno — como quem já viu chegar gente demais para se espantar com mais um.

“O senhor vai para a fazenda dos Albuquerque?”, perguntou afinal, sem levantar a cabeça.

“Vou, sim. É longe daqui?”

“Légua e meia. Se não chover, chega antes do jantar; se chover… aí é com Deus.”

II

O caminho seguia o rio, entre bananeiras e pés de café abandonados. Joaquim reparou que as cercas estavam caídas e que o mato crescera nos lugares onde, vinte anos antes, havia hortas e galinheiros. A memória é uma senhora caprichosa: guarda o cheiro do pão de queijo da avó e esquece o nome do vizinho; conserva intacta a voz de um professor e apaga o rosto de quem nos amou. Ele lembrava-se do açude, da ponte de madeira, da capela pintada de azul — e de nada mais.

Na ponte, parou. A água corria barrenta, apressada, carregando folhas e gravetos. Pensou na mãe, que lhe escrevera a última carta em março: “Volte quando puder, meu filho; a casa está grande demais para uma pessoa só.” Ele não voltara. Havia sempre um motivo — o emprego, a pensão, os exames, a vergonha de chegar com as mãos vazias.

III

A casa apareceu na curva, branca, com janelas verdes descascadas. Havia luz na cozinha. Joaquim subiu os três degraus da varanda, bateu à porta e esperou, o coração aos saltos, como um menino que volta da escola com nota baixa.

Abriu-lhe uma moça de uns vinte anos, de avental e tranças, que o mediu dos pés à cabeça com uma desconfiança simpática.

“Pois não?”

“Sou o Joaquim. Filho da dona Conceição.”

A moça arregalou os olhos, levou a mão à boca e, sem dizer palavra, correu para dentro. Ouviu-se um barulho de panelas, uma cadeira arrastada, passos lentos no assoalho. E então, no fundo do corredor, à luz amarelada do lampião, surgiu uma senhora de cabelos brancos, apoiada numa bengala, que o reconheceu antes mesmo de ele dizer qualquer coisa.

IV

Jantaram em silêncio: feijão, arroz, couve refogada e um pedaço de linguiça que a moça — chamava-se Inês, era neta da antiga cozinheira — fritou às pressas. A mãe comia pouco e olhava muito. De vez em quando estendia a mão por cima da toalha xadrez e tocava-lhe o braço, como se quisesse ter certeza de que ele não era uma aparição.

“Você está magro”, disse por fim.

“A senhora também.”

Riram os dois, e o riso desatou alguma coisa que estava presa havia anos. Falaram até tarde: do pai, que morrera de pneumonia no ano da enchente; do tio Sebastião, que vendera as terras do outro lado do rio; do padre novo, que não sabia rezar a missa em latim; do preço do café, da falta de chuva, do excesso de chuva. Lá fora, os grilos e os sapos faziam o seu concerto de sempre, indiferentes às histórias dos homens.

Quando enfim foi deitar-se, no quarto que fora seu, Joaquim encontrou sobre a cômoda o retrato da primeira comunhão, a moldura de prata já escurecida, e um maço de cartas atadas com fita — as cartas que ele escrevera e que a mãe guardara, todas, na ordem em que chegaram. Ficou muito tempo sentado na beira da cama, com o maço no colo, ouvindo a chuva que finalmente começara a cair.

Fim.
"""

# Caracteres tipográficos que não existem em ISO-8859-1 -> equivalentes ASCII.
TYPO_TO_ASCII = {
    "“": '"', "”": '"', "‘": "'", "’": "'",
    "—": "--", "–": "-", "…": "...",
}

TYPO_SET = [
    ("U+2013", "–", "travessão meia-risca (en dash)"),
    ("U+2014", "—", "travessão (em dash)"),
    ("U+2018", "‘", "aspa simples de abertura"),
    ("U+2019", "’", "aspa simples de fechamento / apóstrofo"),
    ("U+201C", "“", "aspa dupla de abertura"),
    ("U+201D", "”", "aspa dupla de fechamento"),
    ("U+2026", "…", "reticências"),
    ("U+00AB", "«", "aspa angular de abertura («)"),
    ("U+00BB", "»", "aspa angular de fechamento (»)"),
    ("U+00AD", "­", "hífen suave (invisível salvo na quebra)"),
]


def write(name: str, data: bytes) -> None:
    path = OUT / name
    path.write_bytes(data)


def charset_file() -> str:
    lines = [
        "Teste de cobertura de caracteres (RNF-11)",
        "Formato: código inicial da linha seguido de 16 caracteres separados por espaço.",
        "U+00A0 (espaço inquebrável) e U+00AD (hífen suave) aparecem como estão, sem substituição.",
        "",
        "== Latin-1 Supplement (U+00A0 a U+00FF) ==",
    ]
    for base in range(0x00A0, 0x0100, 16):
        chars = " ".join(chr(c) for c in range(base, base + 16))
        lines.append(f"U+{base:04X}: {chars}")
    lines += ["", "== Latin Extended-A (U+0100 a U+017F) =="]
    for base in range(0x0100, 0x0180, 16):
        chars = " ".join(chr(c) for c in range(base, base + 16))
        lines.append(f"U+{base:04X}: {chars}")
    lines += ["", "== Pontuação tipográfica =="]
    for code, ch, desc in TYPO_SET:
        lines.append(f"{code}: [{ch}] {desc}")
    lines += [
        "",
        "== Frases de uso real ==",
        "“Aspas duplas”, ‘aspas simples’, d’água, «aspas angulares».",
        "Intervalo 1990–2000 — travessão de diálogo — e reticências…",
        "Hífen suave: pa­ra­le­le­pí­pe­do, in­cons­ti­tu­cio­cis­si­ma­men­te.",
        "Espaço inquebrável: 10 km, R$ 1.234,56, Sr. Silva.",
        "Português: ação, coração, pão, mãe, avô, avó, você, à, é, ü (lingüiça, grafia antiga), Ç, Ã, Õ.",
        "Outras línguas latinas: Łódź, Kraków, Dvořák, Škoda, Øresund, Ærø, Ğ, ı, İ, ő, ű, ŉ, ſ, ĳ, Œuvre.",
        "Símbolos Latin-1: © ® ° ± ² ³ µ ¶ · ¹ º ª ¼ ½ ¾ ¿ ¡ × ÷ § ¢ £ ¤ ¥ ¦ ¨ ¯ ´ ¸ ¬",
        "",
        "Fim do teste de caracteres.",
        "",
    ]
    return "\n".join(lines)


def invalid_utf8() -> bytes:
    parts: list[bytes] = [
        "Arquivo com sequências UTF-8 inválidas (RF-05). Cada linha descreve o defeito.\n".encode(),
        b"1) continuacao solta: [\x80] [\xbf]\n",
        b"2) inicio de 2 bytes sem continuacao: cora[\xc3]o\n",
        b"3) overlong de '/' (C0 AF): [\xc0\xaf]\n",
        b"4) overlong de NUL (C0 80): [\xc0\x80]\n",
        b"5) surrogate codificado (ED A0 80): [\xed\xa0\x80]\n",
        b"6) bytes proibidos F5, FE, FF: [\xf5] [\xfe] [\xff]\n",
        b"7) 4 bytes truncado (F0 9F 98): [\xf0\x9f\x98]\n",
        b"8) acima de U+10FFFF (F4 90 80 80): [\xf4\x90\x80\x80]\n",
        b"9) 3 bytes truncado no meio de palavra: a\xe2\x80\xc3\xa7\xc3\xa3o\n",
        "10) texto válido depois dos erros: ação, coração, “aspas”, Łódź.\n".encode(),
        b"11) sequencia truncada no fim do arquivo (sem quebra de linha): fim\xe2\x80",
    ]
    return b"".join(parts)


def long_words() -> str:
    seg = "abcdefghijklmnopqrstuvwxyzáéíóúãõç"
    giant = (seg * 150)[:5000]  # 5000 caracteres sem espaço
    lines = [
        "Palavras muito longas e linhas sem espaço (RF-06: só corta a palavra se ela for maior que a linha).",
        "",
        "Pneumoultramicroscopicossilicovulcanoconiótico é a maior palavra do dicionário.",
        "",
        "Inconstitucionalissimamente, anticonstitucionalissimamente, otorrinolaringologista.",
        "",
        "URL: https://www.exemplo.com.br/caminho/muito/longo/sem/espacos/para/quebrar/arquivo-com-nome-enorme-e-acentuação.html?parametro=valor&outro=coisa",
        "",
        "Palavras unidas por espaço inquebrável:" + " ".join(["não"] * 40),
        "",
        "Palavra gigante de 5000 caracteres:",
        giant,
        "",
        "Sequência de travessões sem espaço:" + "—" * 200,
        "",
        "Fim.",
        "",
    ]
    return "\n".join(lines)


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    master = MASTER
    assert len(master.encode("utf-8")) <= 20 * 1024

    utf8 = master.encode("utf-8")
    write("pt_conto_utf8.txt", utf8)
    write("pt_conto_utf8_bom.txt", b"\xef\xbb\xbf" + utf8)
    write("pt_conto_utf8_crlf.txt", master.replace("\n", "\r\n").encode("utf-8"))
    write("pt_conto_utf8_cr.txt", master.replace("\n", "\r").encode("utf-8"))
    write("pt_conto_cp1252.txt", master.encode("cp1252"))  # strict: falha se algo não couber

    ascii_typo = master
    for k, v in TYPO_TO_ASCII.items():
        ascii_typo = ascii_typo.replace(k, v)
    write("pt_conto_iso8859-1.txt", ascii_typo.encode("iso-8859-1"))

    write("vazio.txt", b"")
    write("so_espacos.txt", b"   \n\n\t\t\n \r\n\r\n      \t \n\n\n\n   ")

    bad = invalid_utf8()
    write("utf8_invalido.txt", bad)
    # Saída esperada pela prática recomendada do Unicode ("maximal subpart"),
    # que é a que o Python implementa em errors="replace".
    write("utf8_invalido.esperado.txt", bad.decode("utf-8", errors="replace").encode("utf-8"))

    write("palavras_longas.txt", long_words().encode("utf-8"))
    write("charset_latin1_latinA_tipografia.txt", charset_file().encode("utf-8"))

    for p in sorted(OUT.iterdir()):
        print(f"{p.stat().st_size:8d}  {p.relative_to(ROOT).as_posix()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
