# PC converter (`cyd-convert`)

A command-line tool that prepares a folder of books on your computer and writes the result to the
microSD card, ready for the device. It does not invent a new format: it outputs **clean EPUB files and
UTF-8 TXT files** that the reader opens faster and more reliably than the originals.

Code: [`tools/converter/`](../tools/converter/). Tests: `tools/converter/tests/`.

You don't *need* the converter — the device opens ordinary EPUB and TXT files. It helps when you load
many books at once, when some files are broken, or when TXT files are not in UTF-8.

## What it does

| Input | Output | What changes |
|---|---|---|
| `.epub` | optimized `.epub` (keeps the source's EPUB 2 or 3) | see "EPUB" below |
| `.txt` | UTF-8 `.txt`, no BOM, `\n` line endings | encoding detected and converted |
| `.html`, `.htm`, `.xhtml` | `.epub` (EPUB 3) | same treatment as EPUB chapters |
| anything else (`.pdf`, `.mobi`…) | nothing | listed in the report as "ignored: unsupported format" |

### EPUB

The book is read tolerantly and **rewritten from scratch**:

- `mimetype` as the first entry, uncompressed, containing `application/epub+zip`;
- `META-INF/container.xml` → `OEBPS/content.opf` → chapters in `OEBPS/text/c0001.xhtml`…;
- chapters as **well-formed UTF-8 XHTML**, keeping only what the device renders: `p`, `h1`–`h6`, `b`,
  `strong`, `i`, `em`, `br`, `hr`, `ul`, `ol`, `li`, `blockquote`, `div` and `a` (internal links and
  anchors);
- scripts, style sheets, `style` attributes, embedded fonts and font-obfuscation `encryption.xml` are
  **removed**. Emphasis set by simple CSS (`.class { font-style: italic }`, `font-weight: bold`) becomes
  `<i>`/`<b>`;
- tables become linear text (one line per `tr`); unknown tags are dropped but their text is kept;
- **images inside the text are removed** (the device doesn't display them in 1.0). They are replaced by
  the same marker the device would show: `[imagem]` or `[imagem: alt text]`. A page that contained only
  an image (a cover page, an engraving) is removed from the spine — so a converted book opens at the
  start of the text, like a Kindle, while the cover still shows in the library;
- **cover**: found via `properties="cover-image"`, `<meta name="cover">`, `<guide type="cover">` or the
  file name. It is scaled down to fit **120×160 px** (never enlarged) and re-encoded as **baseline JPEG**
  (not progressive), RGB, quality 85. A corrupt cover or one with absurd dimensions is removed, with a
  warning;
- **table of contents**: NCX for EPUB 2 and a `nav` document for EPUB 3, rebuilt from the original.
  Entries pointing to missing chapters are dropped. If there is no usable TOC, one is generated from the
  chapter headings;
- **large chapters** (over 256 KB of XHTML) are split between blocks or, if necessary, inside a giant
  paragraph. Links and the TOC are fixed to point to the right part;
- **metadata**: title, authors, language and identifier from the OPF. No title → the file name is used.
  No identifier → a stable one is derived from the content;
- **deterministic output**: the same book with the same options always produces the same bytes.

Common errors that would make the device reject a book are **repaired**, with a warning in the report:

| Problem in the source | What the converter does |
|---|---|
| `mimetype` missing, out of order, compressed or wrong | writes a correct `mimetype` |
| `container.xml` missing, broken or pointing to a missing OPF | uses the only `.opf` in the ZIP (several → error) |
| OPF without a spine, or with an empty one | uses the XHTML files from the manifest, in order |
| invalid itemref or manifest item, missing file, empty chapter | skips the item |
| chapter with a bad CRC, unknown compression method or false declared size | skips the chapter |
| chapter over 16 MB uncompressed (zip bomb) | skips the chapter |
| malformed XHTML, unclosed tags, unknown entities | normalizes; an invalid numeric entity becomes U+FFFD |
| deep nesting (thousands of levels) | flattens anything deeper than 24 levels |
| huge attributes (64 KB `data:` URIs, giant `style`) | drops them |
| wrong declared encoding (says UTF-8 but is CP1252), or ISO-8859-1/CP1252 declared | converts to UTF-8 |
| paths escaping the container (`../../x`, `/abs`) | ignores them |
| internal names with accents or `%XX` | resolves them and renames to plain ASCII names |

What **cannot** be repaired is an error, with the reason: 0-byte file, truncated ZIP or ZIP with a
corrupt central directory, empty ZIP, file that is not a ZIP, password-protected ZIP, book with no
readable chapter.

### TXT

- Encoding detected with the same rule as the firmware, applied to the **whole file**: UTF-8 BOM →
  UTF-8; no invalid byte → UTF-8; otherwise UTF-8 if valid sequences are at least 1/4 of the invalid
  ones, and CP1252 in all other cases (which also covers ISO-8859-1). The 5 undefined CP1252 bytes become
  U+FFFD, as on the device. UTF-16 with a BOM is also accepted.
- Output is UTF-8 **without BOM**, with `\r\n` and `\r` replaced by `\n`.
- Empty or whitespace-only files are ignored (with a reason).
- Project Gutenberg headers and footers are **kept** unless you pass `--strip-gutenberg` (see "Limits").

### Where it writes

```
<destination>\books\<source subfolders>\<name>.epub|.txt
```

- **Subfolders of the input become collections** on the device. The folder given on the command line is
  the root: `C:\Books\Machado\Dom Casmurro.epub` goes to `D:\books\Machado\Dom Casmurro.epub`.
- A file given directly goes to the root of `books\`.
- If the destination is already named `books` (e.g. `--out D:\books`), it writes there instead of
  creating `books\books`.
- `--by-author` replaces the subfolders with one collection per author (the first `dc:creator`; for TXT,
  Gutenberg's `Author:` line; no author → "Autor desconhecido").
- It **never** writes to `\.cyd\` (the firmware's own folder) and never generates the device's caches,
  indexes or thumbnails — the device builds those itself.

### File names

- Safe for FAT32: `< > : " / \ | ? *` and control characters are removed or replaced (`:` becomes
  ` -`), reserved Windows names (`CON`, `LPT1`…) get a `_`, and leading/trailing dots and spaces are
  removed. A leading dot is removed too, because the device hides names starting with `.`.
- **Accents are kept** (FAT long file names; the device lists and opens them). If you prefer plain
  names, use `--ascii-names`.
- The full path on the device (`/books/...`) fits in **159 UTF-8 bytes**, the firmware's path buffer.
  Long collection names are shortened first, then the file name. Up to 4 collection levels; deeper levels
  are joined into the 4th with ` - `.
- Collisions (including case-only ones, which FAT doesn't distinguish) get ` (2)`, ` (3)`…

### Verified, idempotent writes

- Each file is written to a hidden temporary file (`.<name>.cydtmp`), read back and checked with
  SHA-256, and only then replaces the final file. After the swap, it is checked again.
- State is kept in `books\.cyd-convert.json` (hidden from the device): source, source hash, options and
  output hash.
- Running again **neither duplicates nor rewrites**: same source, same options and an intact output give
  "unchanged". Even without the state file, an output identical to the existing one is recognized.
- Source changed → the file the converter generated before is **updated**.
- A file in the destination that was **not** generated by the converter (or that was edited afterwards)
  is **never overwritten** without `--force`: the book is reported as an error, with the reason.
- The converter **never deletes** anything: books removed from the source stay on the card.

## Installation

Python 3.10 or newer (Windows 11 is the main platform; Linux and macOS work too).

```
python -m pip install --user -r tools/converter/requirements.txt
```

Only the standard library is required. **Pillow** is optional: without it, the cover is **removed**
instead of resized, and the report says so. `pytest` is only needed to run the tests.

## Examples (Windows)

```
:: a whole folder to the card in D:
python tools\converter\cyd_convert.py C:\Books --out D:\

:: see what would be done, without writing anything
python tools\converter\cyd_convert.py C:\Books --out D:\ --dry-run

:: several files and folders, grouped by author, without accents in names
python tools\converter\cyd_convert.py "C:\Downloads\Dom Casmurro.epub" C:\Books\Stories --out D:\ --by-author --ascii-names

:: prepare in a local folder to copy later
python tools\converter\cyd_convert.py C:\Books --out C:\Temp\card

:: Gutenberg TXT files without header and footer
python tools\converter\cyd_convert.py C:\Books\gutenberg --out D:\ --strip-gutenberg

:: convert everything again (for example, after updating the converter)
python tools\converter\cyd_convert.py C:\Books --out D:\ --force
```

The report is printed in Portuguese, like the device's interface:

```
Situação    Origem                         Destino / motivo
----------- ------------------------------ ------------------------------
convertido  Contos/conto.txt               books/Contos/conto.txt
                                             aviso: convertido de CP1252 para UTF-8
convertido  Machado/Dom Casmurro.epub      books/Machado/Dom Casmurro.epub
ignorado    Loja/comprado.epub             Livro protegido por DRM — não suportado
erro        Velhos/quebrado.epub           não é um ZIP válido: EPUB corrompido ou truncado (...)
ignorado    manual.pdf                     formato não suportado (.pdf)

Resumo: convertidos: 2 | atualizados: 0 | inalterados: 0 | ignorados: 2 | erros: 1
```

(`convertido` = converted, `atualizado` = updated, `inalterado` = unchanged, `ignorado` = ignored,
`erro` = error, `aviso` = warning.)

## Options

| Option | Effect |
|---|---|
| `INPUT …` | files and/or folders (recursive; files and folders starting with `.` are skipped) |
| `-o`, `--out DEST` | card root (`D:\`) or any folder; writes to `DEST\books` (required) |
| `--by-author` | one collection per author instead of the source subfolders |
| `--ascii-names` | file and folder names without accents (`Coração` → `Coracao`) |
| `--strip-gutenberg` | removes Project Gutenberg header and footer from TXT files (default: keep) |
| `--force` | converts and rewrites everything, even over files the converter didn't generate |
| `-n`, `--dry-run` | converts in memory and prints the report, without writing anything |
| `--cover-size WxH` | maximum cover box in pixels (default `120x160`) |
| `--no-cover` | removes the cover too (the device draws a generated cover) |
| `--max-chapter-kb KB` | size above which a chapter is split (default 256; 16 to 4096) |
| `--version` | converter version |

**Exit code:** `0` with no errors (ignored books don't count as errors), `1` if any book failed, `2` for
usage errors (missing input, invalid option). A failing book never stops the batch.

## Limits

| Parameter | Value | Why |
|---|---|---|
| Cover | fits 120×160 px, baseline RGB JPEG | the size of the library thumbnail; the device decodes only baseline JPEG |
| Chapter split | 256 KB of XHTML | keeps the first opening of a chapter on the device fast; the device's hard limit is 8 MB |
| Compression ratio per entry | above 99:1 the entry is stored uncompressed | the device rejects ratios above 100:1 (zip-bomb guard) |
| Source entry | up to 16 MB uncompressed; larger ones are skipped as zip bombs | protects the PC |
| Element depth | 24 levels in the generated XHTML | the device's parser limit |
| TOC levels | up to 6 | — |
| Path on the device | up to 159 UTF-8 bytes | firmware path buffer (160 bytes with the terminator) |
| Collections | up to 4 levels | library layout |

Other limits:

- **Soft hyphens** (U+00AD) are not generated — the device hyphenates by itself. Soft hyphens already in
  the text are kept.
- **CSS:** only simple emphasis by class or `style` is preserved. Alignment, indents and sizes are
  dropped (the device applies its own typography).
- **Images in the text:** all removed. When the device starts showing images (after 1.0), the converter
  will change.
- **Notes and external links:** internal links are rebuilt; `http`, `https` and `mailto` are kept;
  others are removed (the link text stays).
- **`--strip-gutenberg`:** under our reading of the Project Gutenberg license (an interpretation, not
  legal advice), whoever removes the header and footer must also remove every mention of Project
  Gutenberg. The converter only removes the block between the `*** START/END OF THE PROJECT GUTENBERG
  EBOOK ***` markers; mentions inside the text remain. For personal use on the device this doesn't
  matter; to redistribute, check <https://www.gutenberg.org/policy/license.html>.

## What the converter never does

- **It never removes or circumvents DRM.** An EPUB whose `META-INF/encryption.xml` encrypts content
  (Adobe ADEPT, Readium LCP etc.), with an encrypted key, or with `sinf.xml` (Apple) is **ignored** with
  the message "Livro protegido por DRM — não suportado" (book protected by DRM — not supported). An
  unreadable `encryption.xml` is also treated as DRM, to be safe. IDPF and Adobe font obfuscation is not
  DRM: the book is converted and the font is dropped.
- It doesn't open password-protected ZIPs.
- It doesn't delete files from the card or overwrite other files without `--force`.
- It doesn't write to `\.cyd\` or generate the device's caches, indexes or thumbnails.
- It doesn't access the network.

## Tests

```
python -m pip install --user pytest pillow
python -m pytest tools/converter/tests -q
```

The suite reads the fixtures in place (`test/fixtures/txt` and the 59 cases in `test/fixtures/epub`);
batch tests build temporary folders. It covers:

- all 59 cases of the EPUB corpus: each becomes a valid EPUB or is refused with a reason, never with an
  exception; repairable broken books are recovered; DRM is ignored and unreadable files are errors;
- independent structural validation of the generated EPUB (`tests/epubcheck.py`): `mimetype` first and
  STORED, container → OPF → existing items and spine, well-formed XHTML (strict XML parser), TOC
  pointing to the spine, at most one image (the cover, baseline JPEG), entries ≤ 8 MB and ratio ≤ 100:1;
- deterministic random byte mutation and random markup, with no raw exception;
- encoding detection (UTF-8, BOM, CRLF, CR, CP1252, ISO-8859-1, invalid UTF-8 against an oracle file,
  accidental UTF-8 pair in CP1252) and `--strip-gutenberg`;
- FAT32 names, the 159-byte limit, collisions, `--ascii-names`;
- batch: collections, `--by-author`, report, exit code, idempotency (no rewrite, no timestamp change),
  `--force`, `--dry-run`, foreign file preserved, changed source, output inside the input.
