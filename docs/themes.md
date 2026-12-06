# Themes

**English** | [Português](themes.pt-BR.md)

Since 0.3.0 the interface (library, menus, settings) can use one of seven built-in themes. Each theme is
drawn entirely by code, so it works without anything on the microSD card. You can also customize a theme
with a text file and a few optional images on the card.

The reading page never uses theme images. It only uses the reading colors (light, sepia or dark), which
the theme suggests and you can change at any time. When a book opens, the theme images held in memory are
released, so reading performance and free memory are the same with every theme.

## Built-in themes

Choose one in **Settings > Appearance**. Tap a theme to preview the whole page in it, then tap **Apply**.

| Folder (id) | Name on screen | Style | Suggested reading colors |
|---|---|---|---|
| `classico` | Clássico | The 0.1/0.2 look: graphite title bar, flat gray buttons | Light |
| `grafite` | Grafite | Light gray window, title bar with three circles, pill buttons | Light |
| `plano` | Plano | Flat, square corners, blue title bar | Light |
| `vidro` | Vidro | Light blue glass title bar, glossy buttons | Light |
| `vidro-escuro` | Vidro Escuro | Dark glass look: black glass title bar with a strong reflection and a cyan glow, graphite cards, rounded glossy buttons with a cyan rim | Light |
| `natal` | Natal | Red, green and gold, snow on the title bar | Sepia |
| `noturno` | Noturno | Dark, amber accent, stars on the title bar | Dark |

Some themes are inspired by the look of familiar desktop systems (colors, title bars, buttons, gradients,
corners). They contain no logos, trademarks or official assets.

Up to 0.7.x four themes had other ids: `macos`, `win10`, `win7` and `vista`. These ids still work in the
settings file and in `base=`, and a customization folder with the old name (for example `/.cyd/themes/win7/`)
is still loaded when the folder with the new id does not exist.

## Customizing a theme

Put the files in `/.cyd/themes/<id>/` on the microSD card, where `<id>` is the folder name from the table
above. Everything is optional: a missing file means "use the built-in look".

```
/.cyd/themes/vidro/
  theme.txt        colors and style (optional)
  fundo.jpg        background, 240 × 320 (optional)
  cabecalho.bmp    title bar, 240 × 40 (optional)
  livro.bmp        book icon, 24 × 24 (optional)
  colecao.bmp      collection icon, 24 × 24 (optional)
```

The files are read when the device boots and when you apply a theme. After changing them, apply the theme
again or restart the device.

### theme.txt

A UTF-8 text file with one `key=value` per line, at most 2,048 bytes. Lines starting with `#` are
comments. Unknown keys and invalid values are ignored, so a typo never breaks the theme.

```
# A darker Vidro
base=vidro
nome=Meu Vidro
cor.fundo=#DDE6F0
cor.titulo_topo=#9DB9D9
cor.titulo_base=#4F7CB0
estilo.cantos=8
leitura.cores=sepia
```

| Key | Value | Meaning |
|---|---|---|
| `base` | a built-in id | Start from another built-in theme. Only works as the first key. The folder keeps its id. |
| `nome` | text, up to 23 bytes | Name shown on screen |
| `cor.fundo` | color | Screen background |
| `cor.texto` | color | Main text |
| `cor.secundaria` | color | Secondary text (hints, page numbers) |
| `cor.destaque` | color | Accent (slider, toggles) |
| `cor.linha` | color | Separator lines, slider track |
| `cor.titulo_topo` | color | Title bar, top of the gradient |
| `cor.titulo_base` | color | Title bar, bottom of the gradient |
| `cor.titulo_texto` | color | Title bar text |
| `cor.botao` | color | Button, top of the gradient |
| `cor.botao_base` | color | Button, bottom of the gradient |
| `cor.botao_texto` | color | Button text |
| `cor.botao_borda` | color | Button border (also the gold line of the festive title bar) |
| `cor.botao_inativo` | color | Disabled button |
| `cor.botao_inativo_texto` | color | Disabled button text |
| `cor.painel` | color | Panels, cards and windows |
| `cor.painel_borda` | color | Panel border |
| `cor.lista_alternada` | color | Every other row in the library |
| `cor.selecao` | color | Selected item |
| `cor.colecao` | color | Collection names and the folder icon |
| `estilo.titulo` | `plano`, `gradiente`, `vidro`, `circulos`, `filete`, `festivo`, `aero` | Title bar style (`circulos`: three colored circles on the left; `filete`: flat with an accent line below; up to 0.7.x these were `mac` and `win10`, which still work) |
| `estilo.botao` | `plano`, `relevo`, `brilho`, `pilula` | Button style |
| `estilo.enfeite` | `nenhum`, `neve`, `estrelas` | Decoration on the background and on the free parts of the title bar (never over text) |
| `estilo.cantos` | 0 to 12 | Corner radius, in pixels |
| `leitura.cores` | `claro`, `sepia`, `escuro` | Reading colors suggested by the theme |

Colors are `#RRGGBB` or `RRGGBB` in hexadecimal. The screen uses 16-bit color (RGB565), so close shades
may look the same.

The suggested reading colors apply when **Settings > Reading > Colors** is set to **Theme** (the default).
Choosing Light, Sepia or Dark there, or in the reading menu, overrides the suggestion.

### Images

| File | Size (max.) | File size (max.) | Where it appears |
|---|---|---|---|
| `fundo` | 240 × 320 | 240 KB | Behind the library list and the settings menu |
| `cabecalho` | 240 × 40 | 32 KB | Title bar at the top of the screen (the top 36 rows are visible) |
| `livro` | 24 × 24 | 4 KB | Book icon in the library |
| `colecao` | 24 × 24 | 4 KB | Collection icon in the library |

- **Formats:** `.jpg` (baseline JPEG) or `.bmp` (1, 4, 8, 16, 24 or 32 bits per pixel; uncompressed, RLE
  or bitfields). Progressive JPEG is not supported. If both exist, the `.jpg` is used.
- An image larger than the limits, in an unsupported format or damaged is **ignored** and the code-drawn
  version is used. The serial log says why (`tema: ... ignorada`).
- The background image is drawn at screen coordinates: the part under the title bar and the bottom
  buttons is hidden. Library rows are drawn on top of it as cards.
- The background is decoded again every time the library page changes. A small JPEG (quality around 80)
  keeps that quick; a 240 KB BMP takes longer to read from the card.
- The two icons are loaded into memory (about 1 KB each) while the library is on screen and released when
  a book opens or the theme changes.
- The preview in **Settings > Appearance** shows only the code-drawn style; images appear after you tap
  **Apply**.

## Where it is stored

The chosen theme is saved in `/.cyd/settings.txt` as `tema=<id>`. An unknown id falls back to Clássico.
