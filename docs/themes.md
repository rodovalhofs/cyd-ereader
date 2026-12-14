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
| `aero-ceu` | Aero Céu | Frutiger Aero: glass sky title bar with clouds and a cyan waterline; the background is underwater, with bubbles, light rays and seaweed; lime gel buttons | Light |
| `aero-fruta` | Aero Fruta | Fruit Aero: a giant orange slice in the corner, bokeh and sparkles; lime gel title bar with water drops; orange gel buttons | Light |
| `aqua` | Aqua | Helvetica Aqua Aero: pinstriped title bar with three gel circles, blue gel buttons and a beach in the background | Light |
| `metro` | Metro | Frutiger Metro: flat square pieces (cyan title bar, magenta buttons, cards with an accent strip) over vector swooshes and rings | Light |
| `aero-noite` | Aero Noite | Frutiger Night: night-blue glass with stars; a sky with an aurora, the moon and a city with lit windows | Dark |
| `natal` | Natal | Red, green and gold, snow on the title bar and the background | Sepia |

The themes follow well-known aesthetics (colors, title bars, buttons, gloss, corners) under descriptive
names. They contain no logos, trademarks or official assets, and the firmware does not include the
Frutiger or Helvetica typefaces.

Removed themes lead to the closest replacement, in the settings file and in `base=`: `grafite` and `macos`
→ `aqua`; `plano` and `win10` → `metro`; `vidro` and `win7` → `aero-ceu`; `vidro-escuro`, `vista` and
`noturno` → `aero-noite`. Customization folders with those names are no longer read: copy the files to the
new theme's folder.

## Customizing a theme

Put the files in `/.cyd/themes/<id>/` on the microSD card, where `<id>` is the folder name from the table
above. Everything is optional: a missing file means "use the built-in look".

```
/.cyd/themes/aero-ceu/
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
# Aero Céu with a beach
base=aero-ceu
nome=Meu Aero
estilo.fundo=praia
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
| `estilo.titulo` | `plano`, `gradiente`, `vidro`, `listras`, `filete`, `festivo`, `aero` | Title bar style (`listras`: pinstripes and three gel circles on the left, also accepted as `circulos` and `mac`; `filete`: flat with an accent line below, also `win10`; `aero`: glass with a strong reflection and an accent-colored line) |
| `estilo.botao` | `plano`, `relevo`, `brilho`, `pilula`, `gel` | Button style (`gel`: glossy pill) |
| `estilo.enfeite` | `nenhum`, `neve`, `estrelas`, `nuvens`, `gotas` | Decoration on the free parts of the title bar (never over text) |
| `estilo.fundo` | `nenhum`, `agua`, `fruta`, `praia`, `vetor`, `cidade`, `neve` | Code-drawn background behind lists and menus (the `fundo` image, if present, comes first) |
| `estilo.cantos` | 0 to 12 | Corner radius, in pixels (0 also adds the accent strip to cards, as in Metro) |
| `estilo.painel` | `liso`, `vidro` | Cards and windows: `liso` (default) is the flat panel; `vidro` is Frutiger Aero glass (see below) |
| `leitura.cores` | `claro`, `sepia`, `escuro` | Reading colors suggested by the theme |

Colors are `#RRGGBB` or `RRGGBB` in hexadecimal. The screen uses 16-bit color (RGB565), so close shades
may look the same.

With `estilo.painel=vidro`, every card and window gets a light border and a 1 px inner highlight. List rows
(library, Settings, bookmarks and contents) also get a lighter top half that ends in a
sharp edge in the middle, the Aero reflection. The reflection is `cor.painel` (or `cor.lista_alternada`)
lightened only as far as the text allows: main, secondary, collection and accent text keep at least 4.5:1
contrast on it (or the contrast they already had on the panel, if lower). The lower half, large cards and
the inside of windows stay in the panel color, like the content area of an Aero window. On a pure white
panel the reflection does not show, so pick a tinted `cor.painel`. The theme background does not show
through the glass, and the network app shows only the border and highlight.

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
- The list and the preview in **Settings > Appearance** already use the `nome`, colors and styles from
  `theme.txt`; images appear after you tap **Apply**.

## Where it is stored

The chosen theme is saved in `/.cyd/settings.txt` as `tema=<id>`. An unknown id falls back to Clássico.
