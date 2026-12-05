#!/usr/bin/env python3
"""Gera as fixtures de fluxo (texto original, determinístico). Uso: python -I gen_flow_fixtures.py"""
import os
import textwrap

here = os.path.dirname(os.path.abspath(__file__))
base = ("A chuva caiu sem pressa sobre o telhado da casa velha e Joaquim ficou ouvindo o barulho da água "
        "no quintal, pensando na longa viagem que o esperava pela estrada de terra até a cidade vizinha. "
        "Maria preparou o café, guardou o pão na sacola e prometeu que, se o tempo firmasse, iria ao "
        "encontro dele antes do anoitecer, com a coragem de quem sabe esperar.")
paras = [base, base.replace("chuva", "neblina"), base.replace("Joaquim", "Antônio").replace("Maria", "Conceição"),
         base.replace("café", "chá"), base.replace("estrada", "ferrovia")]

# Estilo Gutenberg: linhas de até 70 colunas, parágrafos separados por linha em branco, cabeçalho curto.
guten = ["TÍTULO DE EXEMPLO", "", "Autor Fictício", "", "", "CAPÍTULO I", ""]
for p in paras:
    guten += textwrap.wrap(p, 70) + [""]
open(os.path.join(here, "gutenberg-estilo.txt"), "w", encoding="utf-8", newline="\n").write("\n".join(guten) + "\n")

# Uma linha por parágrafo, sem linhas em branco.
open(os.path.join(here, "um-paragrafo-por-linha.txt"), "w", encoding="utf-8", newline="\n").write(
    "\n".join(paras + [paras[0]]) + "\n")

# 20 mil bytes sem nenhum \n, palavras separadas por 1 espaço, com multibyte.
words = ["casa", "ação", "coração", "pé", "ônibus", "lá", "sol", "mão", "vovó", "são"]
out, i = [], 0
while sum(len(w.encode("utf-8")) + 1 for w in out) < 20000:
    out.append(words[(i * 7 + i // 3) % len(words)])
    i += 1
open(os.path.join(here, "sem-quebras-20k.txt"), "w", encoding="utf-8", newline="\n").write(" ".join(out))
