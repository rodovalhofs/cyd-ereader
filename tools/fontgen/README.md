# fontgen: TTF para VLW

Converte TTF em VLW (formato "smooth font" do Processing/TFT_eSPI, lido pela LovyanGFX com
`loadFont`) com o conjunto de glifos do RNF-11 (ASCII + Latin-1 + Latin Extended-A + `– — ‘ ’ “ ” …`;
326 pedidos, ADR-0004).

## Uso

```
python -m pip install --user freetype-py
python tools/fontgen/fontgen.py            # lê tools/fontgen/fontgen.json
```

(Sem `-I`: o modo isolado do Python ignora o `site-packages` do usuário, onde o `freetype-py` fica.)

`fontgen.json` lista as faixas de glifos e os trabalhos (TTF, tamanho em px, saída). Saídas atuais:

| Saída | Fonte | px | Uso |
|---|---|---|---|
| `data/fonts/literata-17.vlw` | Literata Regular | 17 | leitura (copiar para `/.cyd/fonts/` no SD) |
| `data/fonts/literata-20.vlw` | Literata Regular | 20 | leitura, tamanho maior |
| `test/fixtures/unit/font/teste-16.vlw` | Literata Regular | 16 | fixture de `test_font` |
| `src/ui/generated/UiFontNotoSans.h` | Noto Sans Regular | 16 | UI na flash: `cyd::ui::kUiFontNotoSans` / `kUiFontNotoSansSize` |

Por que 17 e 20 px: a página tem 240 px de largura; com margens de ~8 px sobram ~224 px, o que dá cerca de
28 colunas em 17 px e 24 em 20 px (estimativa para a Literata, avanço médio ~8 e ~9 px). Abaixo de 16 px
o antialiasing num painel de 2,8" fica fraco. Valide no aparelho (M-02).

Glifo ausente na TTF fica fora do VLW (aviso no stderr). Hoje: U+017F (ſ) não existe na Literata, então os
VLW de leitura têm 325 glifos; o `font::VlwMetrics` usa o substituto (`?`) para ele.

## Formato VLW (conferido em LovyanGFX 1.2.7, `src/lgfx/v1/lgfx_fonts.cpp`, `VLWfont::loadFont`/`drawChar`)

Tudo em int32 big-endian.

- Cabeçalho, 24 B: `glyphCount, version(11), yAdvance, 0, ascent, descent`.
- Tabela, 28 B por glifo, **em ordem crescente de unicode** (o loader usa `lower_bound`):
  `unicode, height, width, xAdvance, dY (topo), dX (esquerda), 0`.
- Bitmaps: `width*height` bytes de alfa de 8 bits por glifo, na ordem da tabela, a partir de `24 + 28*count`.
- Limites do loader: `xAdvance` e `width` cabem em uint8, `dX` em int8, unicode em uint16 (o gerador valida).
- O loader soma `maxAscent/maxDescent` só com glifos > 0xFF ou 0x21..0x9F (exceto 0x7F); o
  `font::VlwMetrics` repete a regra para `lineHeight()` coincidir com a altura de linha desenhada.
- **Espaço (U+0020):** `drawChar` ignora a tabela e usa `yAdvance*2/7`. O gerador grava esse mesmo valor
  como avanço do espaço, para o layout medir exatamente o que será desenhado.
- Sem kerning (o VLW não tem).

## Licenças

Literata (Copyright 2017 The Literata Project Authors) e Noto Sans (Copyright 2022 The Noto Project
Authors) estão sob a SIL OFL 1.1; nenhuma declara Reserved Font Name (conferido nos `OFL.txt`). O subset VLW
é uma *Modified Version*; mantenha `data/fonts/OFL.txt` (concatenação dos dois avisos) junto das fontes.
As TTF baixadas ficam em `ttf/literata/` e `ttf/noto/` (cada uma com seu `OFL.txt`), baixadas dos
repositórios oficiais:

- `github.com/googlefonts/literata` (`fonts/ttf/Literata-Regular.ttf`)
- `github.com/notofonts/notofonts.github.io` (`fonts/NotoSans/unhinted/ttf/NotoSans-Regular.ttf`) e
  `github.com/notofonts/latin-greek-cyrillic` (`OFL.txt`)

Trate as TTF como dados não confiáveis: o script só as lê com o FreeType, nunca as executa.
Para regenerar `data/fonts/OFL.txt`: concatene `ttf/literata/OFL.txt` e `ttf/noto/OFL.txt`.
