# cyd-convert

Conversor de PC da Fase 4 (ADR-0008): prepara EPUB, TXT e HTML para o leitor CYD e grava tudo em
`<destino>/books/<coleção>/`. O guia completo, com opções, limites e exemplos, está em
[`docs/conversor.md`](../../docs/conversor.md).

```
python -m pip install --user -r tools/converter/requirements.txt   # Pillow (opcional) e pytest
python tools/converter/cyd_convert.py C:\Livros --out D:\
python tools/converter/cyd_convert.py C:\Livros --out D:\ --dry-run
python -m pytest tools/converter/tests -q
```

Requer Python 3.10 ou mais novo. Só a biblioteca padrão é obrigatória. Sem a Pillow, a capa é removida
em vez de reduzida, e o relatório avisa.

## Estrutura

| Arquivo | Papel |
|---|---|
| `cyd_convert.py` | ponto de entrada (`python tools/converter/cyd_convert.py …`) |
| `cydconvert/cli.py` | opções da linha de comando |
| `cydconvert/batch.py` | descoberta, coleções, gravação verificada e idempotente, relatório |
| `cydconvert/epub.py` | EPUB → EPUB otimizado (DRM, OPF, spine, sumário, capa, divisão de capítulos) |
| `cydconvert/markup.py` | leitura tolerante de XML/XHTML, subconjunto do RF-14, escrita bem-formada |
| `cydconvert/textenc.py` | detecção de codificação (ADR-0005 §7) e TXT em UTF-8 |
| `cydconvert/naming.py` | nomes seguros para FAT32 e limite de caminho do firmware |
| `cydconvert/cover.py` | capa em JPEG baseline (Pillow) |
| `tests/` | `pytest` sobre as fixtures de `test/fixtures/` (lidas no lugar, sem cópia) |
