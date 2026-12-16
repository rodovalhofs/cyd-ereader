"""Embute a página de envio (lib/recv/web/index.html) no firmware, comprimida com gzip.

O conversor de quadrinhos (lib/recv/web/quadrinhos.js) entra no lugar da linha `import {...} from "./quadrinhos.js";`
do módulo da página: o aparelho serve um arquivo só (e a página continua abrindo do disco para testar).

Uso: python -I tools/web/embed_recv_page.py
Gera lib/recv/src/recv/generated/RecvPage.h (versionado). O gzip é reprodutível (mtime 0, nível 9); o teste
nativo test_recv descomprime o array e confere com o HTML, então esquecer de rodar isto quebra o teste.
"""
import gzip
import hashlib
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "lib", "recv", "web", "index.html")
JS = os.path.join(ROOT, "lib", "recv", "web", "quadrinhos.js")
IMPORT = re.compile(rb'^import \{[^}]*\} from "\./quadrinhos\.js";\n', re.M)
OUT = os.path.join(ROOT, "lib", "recv", "src", "recv", "generated", "RecvPage.h")


def main() -> int:
    js = open(JS, "rb").read()
    raw, n = IMPORT.subn(lambda m: js, open(SRC, "rb").read())
    if n != 1 or b"</script" in js:
        sys.exit("index.html precisa de UMA linha de import do quadrinhos.js (e o JS nao pode ter </script)")
    buf = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", compresslevel=9, fileobj=buf, mtime=0) as gz:
        gz.write(raw)
    data = buf.getvalue()
    lines = [
        "// GERADO por tools/web/embed_recv_page.py - nao edite. Fonte: lib/recv/web/index.html + quadrinhos.js",
        f"// HTML: {len(raw)} B, sha256 {hashlib.sha256(raw).hexdigest()[:16]}; gzip: {len(data)} B.",
        "#pragma once",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace cyd::recv {",
        f"constexpr size_t kRecvPageHtmlSize = {len(raw)};",
        f"constexpr size_t kRecvPageGzSize = {len(data)};",
        "static const uint8_t kRecvPageGz[kRecvPageGzSize] = {",
    ]
    for i in range(0, len(data), 20):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 20]) + ",")
    lines += ["};", "}  // namespace cyd::recv", ""]
    with open(OUT, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"{OUT}: html {len(raw)} B -> gzip {len(data)} B")
    return 0


if __name__ == "__main__":
    sys.exit(main())
