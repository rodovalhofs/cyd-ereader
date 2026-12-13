# Gera as fixtures sintéticas grandes de crafted/ (determinístico, só biblioteca padrão):
#   python -I test/fixtures/opds2/gen_crafted.py
import json, os

here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "crafted")


def save(name, text):
    with open(os.path.join(here, name), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def link(href, type_="application/epub+zip", rel="download"):
    return {"rel": rel, "href": href, "type": type_}


# Strings bem maiores que os tetos de Feed.h, com caracteres de 2, 3 e 4 bytes para o corte cair no meio deles.
huge = {
    "metadata": {"title": "ã" * 500, "x" + "é" * 150: "chave enorme"},
    "links": [
        {"rel": "next", "href": "/p?" + "n" * 400, "type": "application/opds+json"},
        {"rel": "search", "href": "/s?" + "s" * 500 + "{?query}", "type": "application/opds+json", "templated": True},
    ],
    "publications": [
        {"metadata": {"title": "Título " + "é中📚" * 200, "author": "Autor " + "ü" * 300,
                      "description": "<p>" + "Resumo com <b>HTML</b> &amp; acentos ção. " * 80 + "</p>",
                      "identifier": "urn:" + "i" * 4000},
         "links": [link("/" + "h" * 300 + ".epub")]},
        {"metadata": {"title": "Href enorme"}, "links": [link("/" + "h" * 2000 + ".epub")]},
        {"metadata": {"title": "Depois dos gigantes"}, "links": [link("/ok.txt", "text/plain")]},
    ],
}
save("huge_strings.json", json.dumps(huge, ensure_ascii=False) + "\n")


def nest(levels):
    v = "fundo"
    for i in range(levels):
        v = [v] if i % 2 else {"n": v}
    return v


ok_pub = {"metadata": {"title": "Antes"}, "links": [link("/antes.epub")]}
after_pub = {"metadata": {"title": "Depois"}, "links": [link("/depois.epub")]}
# raiz, publications, publicação e metadata ocupam 4 níveis: +28 = 32, o limite do JsonScanner.
deep = {"metadata": {"title": "Fundo no limite"},
        "publications": [ok_pub, {"metadata": {"title": "Fundo", "extra": nest(28)}, "links": [link("/fundo.epub")]}, after_pub]}
save("deep_nesting.json", json.dumps(deep, ensure_ascii=False) + "\n")
too_deep = {"metadata": {"title": "Fundo demais"},
            "publications": [ok_pub, {"metadata": {"title": "Fundo", "extra": nest(29)}, "links": [link("/fundo.epub")]}, after_pub]}
save("too_deep.json", json.dumps(too_deep, ensure_ascii=False) + "\n")
