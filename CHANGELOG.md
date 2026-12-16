# Changelog

All notable changes to the cyd-ereader firmware are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project adheres to
[Semantic Versioning](https://semver.org/). Dates are dd/mm/yyyy.

## [Unreleased]

## [1.2.0] — 16/12/2026

Manga, manhwa and comics, converted on the phone and read panel by panel in landscape; glass panels for themes.

### Added

- New theme key `estilo.painel` (#52): `liso` (default, the panels as before) or `vidro`, Frutiger Aero glass
  for cards and windows: a light border and inner highlight, and on list rows a lighter top half ending in a
  sharp edge. The reflection stays mild enough for text to keep 4.5:1 contrast. No built-in theme uses it yet;
  see docs/themes.md.
- Manga, manhwa and comics (#54), in landscape and panel by panel so the text in the balloons is readable on
  the 320×240 screen. The phone converts them: on the "Livros por Wi-Fi" page, pick a CBZ/ZIP or the page
  images. The page detects the panels, enlarges them to about twice the whole-page size, sharpens the
  line art and sends a ready-to-show `.cydq` file. Reading follows the original direction: manga right to
  left, comics and manhua left to right, manhwa as a scrolling strip. Automatic, or chosen before sending.
  - Side thirds turn; the middle opens the menu. Touch and hold shows the whole page with the current panel
    framed.
  - Comics appear in the library with their cover, and remember the exact panel.
  - A manga panel turns in about 27 ms (16 grays, the next screen already loaded).
  - The same page has a catalog: search and send from your own Komga server (1.20 or newer, with
    `KOMGA_CORS_ALLOWEDORIGINS` set to the device address), and a link to Pepper&Carrot (CC BY 4.0).
  - Uploads over Wi-Fi now accept files of up to 256 MB, since a converted manga volume can pass 60 MB.
- Whole page as a map (touch and hold). Tap a panel to jump to it. The side edges (with arrows) leaf through
  pages in the reading direction. Tapping elsewhere returns, or goes to the page you leafed to.
- A comic started from the beginning shows the tap zones once on its first screen: forward, back, menu, and
  "Segure: página inteira".
- Sending comics from the phone:
  - the name comes from what the image files have in common, instead of the folder name;
  - a preview of the first three screens appears before upload;
  - conversion shows the time left;
  - an × cancels conversion or upload.
- The site has a Comics page (#58): the same converter, in the browser, saves the `.cydq` to copy to the card
  or to drop on the device's Wi-Fi page. No comics come with the firmware or the site.

### Changed

- Comic conversion (#56) cuts around the text. The phone finds the lettering, in black on white balloons or
  white on dark captions, and sizes each screen so the letters come out about 10 px tall. Measured on a
  real 209-page volume, against the first version of the converter:
  - balloons never shown whole: 167 → 32;
  - letters cut at a screen edge: 648 → 218;
  - near-empty screens: 25 → 0;
  - median letter size: 10.3 → 11.8 px.
- How a page splits: a panel with no text shows whole. Text outside every panel, such as a caption on the white
  gutter, gets its own screen. Pages with black margins split into panels too. Manhwa windows end between
  balloons and still overlap for continuity. Files made by the first version still open.
- The end of a comic opens the same "Fim do livro" screen as books: Restart, Next (the next volume in the
  folder), Library, Back. The comic is also marked as read.
- "Continuar lendo" shows the book's cover (EPUB or comic) instead of the generic icon.

## [1.1.0] — 13/12/2026

Illustrations in EPUBs, OPDS 2 catalogs and one "Livros por Wi-Fi" button. Also fixes the switch between the
reader and the Rede, which 1.0.0 broke.

### Added

- Illustrations in EPUBs: JPEG and PNG images are drawn in the text at the width of the text (small ones are
  enlarged at most 2×), with the caption or alt text in a small font below. An image that doesn't fit the rest
  of the page moves whole to the next one. Touch and hold an image to see it full screen; any tap returns.
  Settings > Reading > "Ilustrações" turns them off. GIF, SVG and images too large to decode show
  "[imagem: alt text]"; a broken file shows an empty frame with its caption. Books without images turn pages
  as fast as before. Books downloaded from the Project Gutenberg catalogs still come in the smaller edition
  without images.
- OPDS 2 (JSON) catalogs, alongside OPDS 1: same screens, search and downloads. The JSON is read as it arrives
  with a fixed amount of memory. Only books with a direct EPUB or TXT download are listed; a page where none
  has one says so.
- New default catalog: Ebooks-BNR (French, with search). An untouched 1.0.0 `catalogs.txt` is upgraded
  automatically; an edited one is left alone. docs/opds.md lists more tested catalogs you can add by hand
  (Biblioteca Anarquista in Portuguese and Spanish, Unglue.it).
- HTTPS also checks the server certificate's validity dates once the clock has been set over the internet
  (`hora` shows `ntp=1`); before that, nothing changes.

### Fixed

- Switching between the reader and the Rede lost where you were going (issue #45, a regression in 1.0.0):
  "Catálogos" and "Receber" both opened the Wi-Fi hub, and "Ler agora", the return to the collection and the
  return to the book page were dropped. The hand-off now goes through NVS with a versioned, checksummed
  record, so it no longer depends on where the linker places variables in RTC memory.
- A quick tap on "Cancelar" while a catalog page or a book is connecting (DNS, TCP or TLS) is no longer lost.
- If the saved Wi-Fi network is missing from a scan, the Rede scans up to two more times before showing the
  network list.
- Gel themes: "Escuro" in Settings > Reading no longer gets cut; the diagnostic button reads "Testar precisão".
- Lists no longer show slivers of the drawn theme background between rows (a background image from the card
  is still shown whole).

### Changed

- Library menu: "Catálogos" and "Receber livros por Wi-Fi" are now one button, "Livros por Wi-Fi", which opens
  the Rede on its Wi-Fi panel; the menu buttons are larger. "Desligar" is no longer in the reading menu (it
  stays in the library menu).
- The reader runs the CPU at 80 MHz while the screen is off and back at 240 MHz before it turns on.
- Rede footers use one font size per button row; Settings > Brightness redraws only the slider.
- The CI build checks that both firmwares place shared RTC memory at the same addresses, and the Rede no
  longer builds against a framework without the 16 KB TCP window and the 4 KB TLS output buffer.

## [1.0.0] — 13/12/2026

First stable release. The changes since 1.0.0-rc.1 are below; the sections further down describe the
rest of the firmware.

### Added

- Two more default OPDS catalogs: books in Spanish (textos.info) and in French (Ebooks libres et gratuits),
  both with search. An untouched default `/.cyd/catalogs.txt` from 1.0.0-rc.1 or earlier is upgraded
  automatically; an edited one is left alone.
- The Rede logs the lowest free heap over the whole connection (`heap_min_tls` in `net get`, `heap_min`
  in the download log), not only during the TLS handshake.

### Changed

- Faster downloads in the Rede (issue #40): the TCP receive window grows from 5.7 KB to 16 KB, so a
  distant server no longer caps the download at ~5.7 KB per round trip (Spanish catalog EPUB: 22 s → 12 s;
  Gutenberg: ~210 → ~300 KB/s). The build moves to the pioarduino platform 55.03.312-1 (same Arduino-ESP32
  3.3.12), which rebuilds the framework with these settings; the TLS output buffer drops to 4 KB to pay for
  the larger window.
- Shorter default catalog names, so they fit the list ("Gutenberg português", "Gutenberg completo").
- In the Rede, the arrow buttons in 4-button footers are narrower, so "Voltar" and "Buscar" are no
  longer cut to "Volt…" and "Bus…".
- Wi-Fi receive (issue #41): the address and QR code carry a 4-digit code that changes every time the screen
  opens; the upload API answers 403 without it. Idle browser pre-connections no longer stall the server for
  15 s, and refused uploads show the real reason in the browser and on the screen.
- `energia.dormir_s` defaults to 600 (sleep after 10 idle minutes, as ADR-0010 says); existing
  `settings.txt` files keep their value.
- Text in the accent color, secondary text and selections reach a 4.5:1 contrast in every built-in theme;
  custom themes get a readable accent text color derived from theirs. Side-by-side buttons share one font
  size. "Configurações" is now "Ajustes" everywhere.
- Bookmark snippets start with "…" when the page begins in the middle of a word.

### Fixed

- The Rede no longer gets stuck on its error screen when Wi-Fi or memory fails at start; it shows why and
  goes back to the reader. Cancel also works while connecting.
- A malformed `/.cyd/sons/inicio.wav` no longer hangs the boot in a watchdog loop. The turn-on sound stops
  before the card is unmounted or when sound is turned off, and the sleep sound is no longer cut short.
- Keyboard function keys (Shift, ?123, áé, delete) were invisible in the Metro and Natal themes.
- A saved network whose password changed now asks for the new one instead of retrying the old one.
- Catalogs: pages with long summaries no longer drop entries; ISO-8859-1 feeds no longer turn entities into
  "Ã©"; `http` links inside an `https` catalog are opened over HTTPS; a feed is capped at 1 MB.
- Downloads keep 256 KB free on the card, reject an EPUB cut short when the server closes early, and
  leftover `.part` files from a power loss are removed when the Rede starts.
- `/api/info` could return invalid JSON with long collection names; an invalid `col` is refused (400)
  instead of falling back to the root.
- Taps: a quick double tap no longer hits a button of the reading menu that just opened; bookmarks are
  deleted only from the "x"; a finger still down after a long network operation no longer taps the next
  screen.
- A hand-edited `settings.txt` over 1 KB keeps the settings that fit instead of resetting all of them; a
  failed progress save is retried; pending settings are saved before a serial OTA/REBOOT.
- With `bateria.instalada=1`, a critical battery puts the board to sleep (only BOOT wakes it).
- Diagnostics opened from Ajustes > Sistema goes back there; long values no longer overlap their labels.
  The "large folder" notice has its own row, and the library says why a too-deep or too-long item cannot
  be opened. The Receber hint, the auto-brightness hint, the Aqua title and the network screens without
  the sprite (flat band behind text) are fixed, and background ornaments no longer peek out between cards.

## [1.0.0-rc.1] — 12/12/2026

### Added

- Sounds and vibration (issue #36), for a speaker on the SPEAK connector (GPIO26 DAC) and a vibration motor on
  CN1 (GPIO27; a motor module with its own driver, or a transistor and a diode). Turning on, sleep/power off, end of book and errors beep and
  buzz by default; page turns and button taps are optional, each with its own choice ("Páginas" and
  "Toques": Nada, Som, Vibrar, Os dois). New screen
  **Configurações > Sons e vibração** with volume, strength and a **Testar** button. The turn-on sound can be
  replaced by `/.cyd/sons/inicio.wav` on the card (8-bit mono PCM, 8 to 32 kHz). New `settings.txt` keys:
  `som.ligado`, `som.volume`, `vibra.ligada`, `vibra.forca`, `som.pagina`, `som.toque`.

### Changed

- **Configurações > Aparência** shows each theme with the `nome`, colors and styles of its `theme.txt` on the
  card, in the list and in the preview (before, only after **Aplicar**).
- Automatic brightness no longer flickers (issue #35). It works on the light level in log scale (the
  light sensor follows a power law), reads the sensor 4 times per second with a fast and a slow average,
  waits for the light to really change (4 s to brighten, 8 s to darken) and glides to the new level
  instead of jumping.
- Automatic brightness learns from you: with it on, moving the brightness control (in the settings or in the
  reading menu) sets the brightness for the light around you. "Aqui é claro", "Aqui é escuro" and the minimum stepper are gone; **Recomeçar
  ajuste** returns to the factory curve.
- New built-in themes in the Frutiger Aero family (issues #32 and #34), with descriptive names instead of
  trademarks. Five themes were replaced:

  | Removed | Now opens as |
  |---|---|
  | Grafite (`grafite`, before `macos`) | Aqua (`aqua`) |
  | Plano (`plano`, before `win10`) | Metro (`metro`) |
  | Vidro (`vidro`, before `win7`) | Aero Céu (`aero-ceu`) |
  | Vidro Escuro (`vidro-escuro`, before `vista`) and Noturno (`noturno`) | Aero Noite (`aero-noite`) |

  - **Aero Céu:** a glass sky title bar with clouds and a cyan waterline; the background is underwater,
    with bubbles, light rays and seaweed; lime gel buttons.
  - **Aero Fruta:** a giant orange slice, bokeh and sparkles; a lime title bar with water drops; orange gel
    buttons.
  - **Aqua:** a pinstriped title bar with three gel circles, blue gel buttons and a beach.
  - **Metro:** flat square pieces over vector swooshes and rings.
  - **Aero Noite:** night-blue glass with stars; an aurora, the moon and a city with lit windows.

  The old ids still work in saved settings and in `base=`, leading to the replacement. Customization
  folders with the old names are no longer read.
- The backgrounds are drawn by code as a pure function of the pixel position, with ordered dithering, so
  a partly redrawn screen always matches the rest. This also fixes the Natal snow, which moved when only
  part of the screen was redrawn.
- Rounded buttons now show what is behind their corners (background, card) instead of a solid color.
- `theme.txt`: new keys and values `estilo.fundo` (`agua`, `fruta`, `praia`, `vetor`, `cidade`, `neve`,
  `nenhum`), `estilo.botao=gel`, `estilo.enfeite=nuvens|gotas` and `estilo.titulo=listras`. `estilo.enfeite`
  now decorates only the title bar; use `estilo.fundo` for the background. The `estilo.titulo` values `mac`
  and `win10` are now `listras` (or `circulos`) and `filete`; the old values still work.

## [0.7.1] — 07/12/2026

### Fixed

- Waking from sleep with a book open (issue #30): instead of reopening the book on the same page, the
  device showed "Formato não suportado nesta versão." and went to the library (since 0.3.0). The resume
  record in RTC memory was a C++ object with member initializers, so its constructor ran on every boot —
  waking from deep sleep included — and erased the book path, chapter and position, leaving only the
  validity marker. The record is now stored as raw bytes, like the Network app's restart intent. The serial
  log shows what was saved on `SONO` and what was read back on waking (`SONO volta`).

## [0.7.0] — 07/12/2026

Wi-Fi (issue #7): network set up on the device, OPDS catalogs with downloads, and sending books from a
phone or computer over Wi-Fi. The network features are a second firmware, the **Network app** ("Rede"),
installed next to the **Reader** ("Leitor") on the same board: the Reader stays as lean as 0.6.0 and the
Network app gets the whole memory for Wi-Fi and TLS. Entering a network feature restarts into the Network
app; leaving it restarts back to where you were.

### Added

- **Two firmwares on the board** (ADR-0009): the Reader in `app0` (env `cyd2usb`) and the Network app in
  `app1` (env `cyd2usb_net`), on the same `min_spiffs` partition table. **Catálogos** and **Receber livros
  por Wi-Fi** in the library menu record the screen to open and where you were in RTC memory, point the
  boot partition to the Network app and restart ("Abrindo a Rede..."). **Sair** / **Concluir** / **Ler
  agora** restart back into the same collection, the open book at the same page, or the book just
  downloaded. The Network app points the boot partition back to the Reader as soon as it starts, so any
  reset, power loss, crash, sleep or power-off returns to the Reader. If the Network app is missing or
  damaged, the Reader shows a message instead of restarting.
- **Wi-Fi on the device**: network list sorted by signal, with signal bars (unlit bars dimmed) and a
  padlock on protected networks; on-screen QWERTY keyboard with accents, upper case, symbols and
  **Mostrar** (show password); saved networks (up to three, most recent first) are joined automatically,
  best signal first, and can be forgotten (**Salvas > Esquecer**). Wrong password, missing network and
  timeouts are shown in Portuguese. Credentials live in a dedicated NVS namespace, never on the card or in
  logs.
- **OPDS 1.x catalogs** from `/.cyd/catalogs.txt` (written with the two Project Gutenberg defaults when
  missing): feed pages with local paging and the server's "next" link, a back stack, entry details (title,
  author, format, size, summary), search (catalog template, feed template or OpenSearch), and downloads to
  `/books/Downloads/<title>.epub` with a progress bar and **Cancelar**. Errors are specific (no Wi-Fi, DNS,
  connection, TLS, HTTP 404/401/403/4xx/5xx, card full, interrupted).
- **HTTPS** with the firmware's built-in CA bundle only (no insecure mode); DNS, TCP and TLS failures are
  told apart, and the heap before and during the handshake is measured.
- **Receive books over Wi-Fi**: a small HTTP server on port 80 with an embedded page (gzip, amber/sepia
  Material style, Portuguese and English, no CDN): drag and drop `.txt`/`.epub`, pick or create a
  collection, per-file progress, list of the books already in the collection. Files are streamed straight
  to a `.part` file on the card in 4 KB blocks and renamed only when complete; names follow the same
  FAT32 rule as the USB sender. The screen shows `http://<ip>/`, `http://cyd-ereader.local/` (mDNS), a QR
  code of the address, the file being received and the last results.
- **Network time** from NTP in the Network app header when connected (server in `rede.ntp` in
  `settings.txt`), in Brasília time (UTC−3).
- **Serial**: `PING` answers `PONG cyd-ereader <version> app=<leitor|rede> slot=<app0|app1> outro=...`;
  `APP leitor|rede` switches firmware; `OTA <bytes> <md5> [leitor|rede]` refuses the running firmware and
  an image of the wrong role (each firmware carries a role marker right after the app descriptor).
  `tools/ota/serial_ota.py flash <leitor.bin> <rede.bin> [--app leitor|rede|ambos]` reads the role from
  each image, switches firmware when the target is running, writes, and returns to the firmware that was
  running; `serial_ota.py app leitor|rede` switches by hand.
- **Network app console**: `wifi scan|status|join|forget`, `net get <url>` (status, bytes, heap during
  TLS), `opds <url> [n]`, `recv on|off`, `hora`. `wifi` lines are never echoed and are wiped from memory
  after use. In the Reader these commands answer that they belong to the Network app.
- Heap probes `H7` (Network app ready), `H7c` (connected), `H8` (before the first TLS) and `H9` (receive
  server up).

- **End of the book** (issue #25): tapping forward on the last page of a TXT or EPUB opens a "Fim do livro"
  screen with the title, the author, the cover (or, for TXT and EPUBs without one, a generic cover
  with the format) and 100%. "Recomeçar" opens the first page and saves
  that position; "Próximo" opens the next book of the same folder in the current library order (Título,
  Recentes or Autor; collections are skipped; disabled when it is the last book); "Biblioteca" goes to the
  book's folder, on the page that lists it; "Voltar" stays on the last page. Going back on the first page
  still does nothing. Normal page turns take the same path as before: the new screen only runs when the
  last page refuses to turn. Static RAM +16 B.
- **"Lido" in the library**: reaching the end marks the book as read in `/.cyd/library.txt`, and the library
  shows a small "Lido" on the book's second line. The mark is an optional fifth field (`L`) on the book's
  line; the header stays `versao=1`, so 0.6.0 catalogs are read as they are, and a 0.6.0 firmware still
  reads the new file (it ignores the extra field, and drops it the next time it writes the catalog).
  "Recomeçar" keeps the mark.
- Serial console: `fim` jumps to the last page of the open book (to test the end screen with `tap`).

### Changed

- **Energia** explains the three timeouts under them ("Sem uso, a tela escurece e depois apaga; um
  toque acende. Do sono, acorda com toque ou BOOT.").
- The library menu has eight items in six rows: Ordem, Catálogos, Receber livros por Wi-Fi,
  Configurações, Dormir | Desligar and Diagnóstico | Fechar (side by side).
- Release assets: `cyd-ereader-X.Y.Z.bin` (full image at `0x0`, now with both firmwares),
  `cyd-ereader-X.Y.Z-leitor.bin` and `cyd-ereader-X.Y.Z-rede.bin` (replace `-app.bin`), and the converter
  zip. `pio run -e cyd2usb_net -t upload` writes the Network app to `app1`.
- Memory: the Reader keeps the 0.6.0 footprint (static RAM 84.5 KB, flash 49%); linking Wi-Fi into one
  firmware had cost about 54 KB of free heap and taken flash to 97%. The Network app uses 79.4 KB of static
  RAM and 76% of its slot.

### Removed

- The clock in the reading menu header (the board loses the time without power and drifts while asleep),
  and the Reader's `hora` console command.

### Notes

- Each firmware writes the other one, so there is no longer a spare A/B copy: a failed update leaves the
  running firmware intact, and the full image over USB restores both.

### Fixed

- Diagnostics, "Energia" page (issue #26): without an open book, the hint "Abra um livro antes" was drawn
  without a background over the "Viradas" and "Reinícios anormais" rows. It now sits in its own card in
  place of the disabled "Virada automática" button, and points to the current path ("Ajustes" › "Sistema" ›
  "Diagnóstico"; the reading menu no longer has a "Diagnóstico" button). The "Heap" page also stops
  drawing rows under the footer buttons when there are more probes than fit (the rest is summarized;
  `heap` on the console lists them all).
- Diagnostics, "Tempos" page: the title was cut off ("Tempos (..."); the unit moved to the table header
  ("ms: últ / p95 / máx").
- Power (issue #29): changing "Dormir após" put the board to sleep at once, and changing "Escurecer após" or
  "Apagar após" dimmed or blanked the screen at once (since 0.3.0). The tap marked activity a few ms after
  the time the main loop had read, and the idle time, computed in unsigned arithmetic, became about 49
  days. The idle time is now signed: a time before the last activity counts as zero.

### Security

- Uploads only land under `/books`, never overwrite, have a 32 MB limit and must fit on the card with a
  256 KB reserve; the server only accepts `PUT` (a page on another site cannot send files without CORS,
  which the device never answers) and checks the `Host` header against the device address and
  `cyd-ereader.local` (DNS rebinding).

## [0.6.0] — 06/12/2026

Reading refinements (issue #21): bookmarks, a sortable library with "Continue reading", three levels of
margins and line spacing, and the chapter and a clock in the reading menu header. Page turns take the same
path as before: nothing new runs while turning a page.

### Added

- **Bookmarks** for TXT and EPUB. In the reading menu, "Marcar" bookmarks the current page and "Desmarcar"
  removes it; "Marcadores" lists the bookmarks (start of the page, percentage and chapter), opens one with
  a tap and deletes them with "Apagar". Stored next to `progress.txt` in `/.cyd/books/<id>/bookmarks.txt`
  (written through a `.tmp` file, with a `.bak`), up to 40 per book. Positions follow the `progress.txt`
  rule: TXT byte offset; EPUB chapter, offset and flow version, so a bookmark from another converter
  version opens the start of its chapter. The list is only loaded while it is used (no fixed RAM).
- **Library sort order**: "Menu" › "Ordem" chooses title ("Título", the previous order), most recently
  read ("Recentes") or author ("Autor"), saved as `biblioteca.ordem` in `settings.txt`. Collections stay
  first. The order comes from a small catalog, `/.cyd/library.txt`: a monotonic read counter (there is
  no reliable clock yet) plus the title and author of EPUBs, for up to 256 books (the least recently read
  ones drop out). It is read as a stream; the sort keys live in a temporary buffer of up to 16 KB that is
  freed right after sorting. Folders are still listed up to 256 items. A book enters the catalog after its
  page has been still for 1 s, or when it is closed — never during a page turn or while opening.
- **"Continuar lendo"** at the top of the library root opens the last book read.
- **Margins and line spacing in three levels** in "Ajustes" › "Leitura" (4/10/18 px and 105/120/140%;
  the middle level is the old default). Values set by hand in `settings.txt` keep working.
- **Reading menu header**: percentage plus the chapter (EPUB) or the file name (TXT), and the time on the
  right, in Brasília time (UTC−3, no daylight saving), only when the system clock is valid (year 2025 or
  later). There is no clock source yet, so the time stays hidden until network time arrives with the Wi-Fi
  release (0.7.0). No status bar on the page.
- Serial console: `bm add | list | go <n> | del <n>`, `lib sort recent|title|author`, `lib list` and
  `hora [<epoch>]` (shows or sets the system clock, to check the header clock before network time).

### Changed

- **Reading menu layout**: "Continuar" became "Marcar" (tapping the page above the menu, or the menu
  header, closes it), "Marcadores" sits next to it, "Sumário" moved to the second row (disabled for TXT)
  next to "Biblioteca", and "Ajustes", "Dormir" and "Desligar" share the last row. TXT and EPUB use the
  same layout.
- The library menu gained "Ordem" as its first item.
- The Wi-Fi features planned for this version move to 0.7.0.

### Verified on the device

- Page turn unchanged: TXT p50/p95 20/35 ms (open 50 ms), EPUB 20/28 ms, chapter change 69 ms; free heap
  and largest free block unchanged (154 KB / 81,908 B while reading an EPUB). Static RAM +264 B.
- Bookmark, list, jump and delete on a converted EPUB; sort dialog and "Recentes" order (kept after a
  reboot); "Continuar lendo" reopens the last page; large margins + larger line spacing + 17 px keep the
  page starting at the same text; header clock shows Brasília time when the clock is set.

## [0.5.0] — 06/12/2026

PC converter (issue #6): `cyd-convert` prepares a whole folder of books on your computer and writes them
to the microSD card, ready for the device. It outputs clean EPUB and UTF-8 TXT files — no new format — so
books can still be copied by hand. The firmware is unchanged apart from the version number. The Wi-Fi
features planned for this version move to 0.6.0.

### Added

- **`tools/converter/cyd_convert.py`** (Python 3.10+, standard library only; Pillow optional for covers).
  Guide: [docs/converter.md](docs/converter.md).
- **EPUB → optimized EPUB**: chapters rewritten as well-formed UTF-8 XHTML with only the tags the device
  renders; styles, scripts and embedded fonts removed; CSS italics/bold kept as `<i>`/`<b>`; covers scaled
  to 120×160 baseline JPEG; table of contents rebuilt (or generated); chapters over 256 KB split, with
  links fixed. Image-only pages (such as a cover page) leave the spine, so converted books open at the
  start of the text. Output is deterministic.
- **Repairs** for common broken EPUBs (missing or misplaced `mimetype`, broken `container.xml`, empty
  spine, bad CRCs, malformed XHTML, wrong declared encoding, deep nesting, huge attributes), each reported
  as a warning. Unrepairable files are reported as errors with the reason.
- **TXT → UTF-8** with the same encoding rule as the firmware, applied to the whole file; optional
  `--strip-gutenberg`.
- **HTML/XHTML → EPUB 3.**
- **Card layout**: input subfolders become collections (or `--by-author`); FAT32-safe names that fit the
  firmware's 159-byte path limit, with accents kept (or `--ascii-names`) and collisions numbered.
- **Verified, idempotent writes**: temporary file + SHA-256 check before replacing; state in
  `books/.cyd-convert.json`; running again rewrites nothing; files not created by the converter are never
  overwritten without `--force`; nothing is ever deleted. `--dry-run` shows the report without writing.
- **Never touches DRM**: protected books are ignored with a clear message.
- 139 `pytest` tests (corpus of 59 EPUB cases, structural validation of every generated EPUB, random
  mutation, encodings, names, batch behavior), run in CI.

### Verified on the device

- A real EPUB (Project Gutenberg's *Dom Casmurro*) converted and sent to the card: library entry with
  cover, text, hyphenation, bold and table of contents as in the original; page turn p50/p95 20/25 ms;
  open 141 ms once cached (first open builds the index and the chapter, ~1.3 s, as for any EPUB).

## [0.4.0] — 05/12/2026

EPUB reading (issue #12): EPUB 2 and 3 without DRM, chapter by chapter, with a table of contents,
whole-book progress, Portuguese hyphenation and covers in the library. Each chapter is converted once into
a compact text file in the book's cache on the microSD, so turning pages inside a chapter costs the same as
in a TXT file, and the next chapter is prepared in the background while you read.

### Added

- **EPUB 2 and 3** (no DRM). Paragraphs, headings (H1–H6), block quotes, lists, line breaks, horizontal
  rules, tables (one row per line), bold and italic. Images are shown as a short placeholder with their
  description. Text in ISO-8859-1/Windows-1252 is converted; invalid UTF-8 never stops the book.
- **Book cache** in `/.cyd/books/<id>/`: `book.idx` (title, author, language, spine, table of contents,
  cover), one file per chapter in `flow/<version>/chNNNN.flw` with the positions of the table-of-contents
  anchors in `chNNNN.anc`, the cover thumbnail and the cover JPEG. Everything is written to a `.tmp` file
  and only renamed when complete, so a power cut or a removed card never leaves a broken cache file.
- **First open** indexes the book and converts the opening chapter with a progress window ("Preparando o
  livro...", "Preparando o capítulo..."). Later opens read only the index and the chapter file.
- **Background preparation**: while you read, a task on the other CPU core converts the next chapter (and
  then the previous one), so turning into a new chapter only opens a ready file. It yields the CPU every
  ~20 ms and is cancelled before any foreground conversion and whenever the book closes.
- **Table of contents** ("Sumário" in the reading menu): entries from the EPUB 3 nav or the EPUB 2 NCX,
  indented by level. Tapping an entry opens the page that starts at its `#id` anchor, with the chapter
  heading as the first line (a short heading just before it, such as the chapter number, is kept on the
  same page). The highlighted entry is the last one whose anchor is at or before the current page, and the
  list opens on its page. Books without a usable table of contents list their chapters ("Capítulo N").
- **Whole-book progress**: the percentage covers the whole book (weighted by chapter size), and
  `progress.txt` stores the chapter, the position inside it and the chapter file version (a position from
  another version restarts the chapter instead of landing in the wrong place).
- **Portuguese hyphenation** with Liang patterns (hyph-pt, BSD 3-Clause), chosen from the EPUB language;
  TXT files use Portuguese. Soft hyphens (U+00AD) and explicit hyphens are honored in any language.
- **Bold and italic** drawn from the regular reading font (synthetic bold and a slant), with headings in
  bold and centered, quotes indented on both sides and no first-line indent after a line break.
- **Library**: EPUBs already opened show their title, author and a cover thumbnail (JPEG baseline covers;
  others keep the book icon). The list refreshes by itself after a serial `put`.
- **Cover page**: a spine item that holds only the cover image is shown as the whole cover, centered on
  the reading background. Other image-only items are skipped; a page never shows only "[imagem]".
- **Errors without freezing**: "Livro protegido por DRM — não suportado", an invalid-EPUB message, and a
  short notice when a chapter is missing or too large and is skipped.
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) with the licenses of hyph-pt, the fonts and LovyanGFX.
- Serial bench with `.epub`: `bench`/`benchb` accept an EPUB (the offset argument is the chapter),
  `BENCHOPEN` reports `index_ms` and `conv_ms`, and a `BENCHCAP` line reports page turns that crossed a
  chapter (`cap_n`, `cap_max_ms`, `cap_conv`).

### Changed

- The microSD is mounted with 5 open files (was 4): the background task, the open chapter and the
  progress save can work at the same time.
- The reading menu row "Continuar lendo" is split into "Continuar" and "Sumário" for EPUBs.
- The percentage moved from the page footer to the reading menu header ("14% · <chapter>" for EPUBs, only
  the percentage for TXT); the footer is gone, so every page has one more line of text. The saved position
  stays valid: the book reopens on a page that starts at the same place.
- The "no books" message mentions `.epub` files.
- Going to sleep stores the EPUB chapter, so waking up returns to the same page.
- The EPUB work buffers and the background task stack are reserved at boot, before the microSD is
  mounted, so opening books does not split the largest free heap block (reported as `H1e` by the heap
  probe).

## [0.3.0] — 05/12/2026

Personalization (issue #5): settings, five reading font sizes, themes, reading colors, automatic
brightness and power off. Measured on the board (Dom Casmurro, 15 px, 100 page turns): **page turn p50
19 ms, p95 32 ms forward and 44 ms back** (back was up to 210 ms before the history change), drawing a
page in 4.5 ms; free heap while reading **194 KB with a 110 KB largest block** (0.2.0: 134 KB / 43 KB).

Project page: English README with a Portuguese translation and screenshots, contribution guide, issue
templates and automatic GitHub Releases with ready-to-flash binaries.

### Added

- **Settings** (library: Menu > Configurações; reading menu: Ajustes) with five sections: Brightness,
  Reading, Appearance, Power and System. Changes are saved atomically to `/.cyd/settings.txt` when you
  leave a section.
- **Five reading font sizes**: Literata at 13, 15, 17, 19 and 22 px (default 15), built into the firmware
  and read directly from flash. A−/A+ in the reading menu and in Settings > Reading. Changing the size,
  margins or line spacing keeps the page you were reading: the new layout starts at the line that contains
  the beginning of that page, and going A+, A+, A− returns to the same page. An optional
  `/.cyd/fonts/leitura-<px>.vlw` on the microSD replaces one size.
- **Seven themes**: Clássico, macOS, Windows 10, Windows 7, Windows Vista, Natal and Noturno, drawn by
  code (title bars, buttons, gradients, corners; no logos). Each theme can be customized with a
  `theme.txt` and optional images in `/.cyd/themes/<id>/`; an image that is too large or invalid is
  ignored. Settings > Appearance previews a theme before applying it. See [docs/themes.md](docs/themes.md).
- **Reading colors**: Light, Sepia and Dark, or the colors suggested by the theme. They can be changed at
  any time from the reading menu. The reading page never uses theme images.
- **New reading menu** (tap the center of the page): brightness slider, A−/A+, reading colors, Continue
  reading, Library, Settings, Sleep and Power off. The page stays visible above the menu, so size and
  color changes show immediately.
- **Automatic brightness** from the board's light sensor (GPIO34), with a filter and hysteresis so the
  backlight does not flicker. Settings > Brightness has the minimum level in the dark and two buttons to
  calibrate the sensor ("Aqui é claro" / "Aqui é escuro").
- **Power off**: deep sleep that only wakes with the BOOT or RST button (touch does not wake it). Available
  in the reading menu and in the library menu, next to Sleep.
- **Power settings**: time to dim, to turn the screen off and to sleep, adjustable on the device.
- Library: rows drawn as cards with book and collection icons; the "Diag." button became **Menu**
  (Settings, Diagnostics, Sleep, Power off, Close).
- Serial console commands for remote testing: `tap <x> <y>` (injects a touch through the same path as a
  real one), `shot` (screen capture; `tools/ota/shot.py` saves a PNG), `put <path> <bytes> <md5>` (writes
  a file to the microSD with acknowledgements; `serial_ota.py put`), `ldr` (light sensor and automatic
  brightness), `fonte flash|ram` (reading font memory, to compare with `bench`) and `glifos rapido|lgfx`
  (glyph drawing path, to compare with `bench`; the `BENCH` line now ends with `glifos=`).
- New `settings.txt` keys: `fonte.tamanho`, `fonte.memoria`, `leitura.cores`, `tema`, `brilho.auto`,
  `brilho.auto_min`, `brilho.ldr_claro`, `brilho.ldr_escuro`. Files from 0.2.0 still load.

### Changed

- The reading font no longer comes from the microSD card. The default build ignores `fonte.leitura` and
  the `.vlw` files in `/.cyd/fonts` (except the optional per-size override); the `cyd2usb_legacy` build
  still uses them. The font is no longer copied to RAM, which leaves the 50–68 KB that 0.2.0 used for that
  copy free while reading. `fonte.memoria=ram` restores the RAM copy for comparison.
- Diagnostics: the System page shows the reading font source and size and the theme; the Power page
  shows the light sensor.
- **Turning back is as fast as turning forward.** The device remembers where the last 512 pages started
  (it remembered 16), and right after a book opens it works out the previous pages while you read, so
  going back no longer re-lays out the whole paragraph (up to ~200 ms on the board).
- **Faster page drawing.** Glyphs are copied straight into the screen buffer with a precomputed color
  table, instead of the graphics library's generic path that painted every edge pixel separately.
- Library: book names are shown without the `.txt`/`.epub` extension.
- Buttons: a label that does not fit switches to a smaller font (Noto Sans 13 px) and, only if still too
  long, is shortened with "...".
- Windows Vista theme: a dark "Aero" look (black glass title bar with a reflection and a cyan glow,
  graphite cards), clearly different from Windows 7. Theme decorations (snow, stars) are never drawn over
  text.

### Fixed

- Boot error `Pin is not configured as analog channel` on GPIO35 (battery input).
- The battery is shown only when the reading is plausible for a lithium cell (2.9–4.4 V and stable);
  otherwise the device shows "não detectada" instead of a random value.

## [0.2.0] — 05/12/2026

Reading performance (issue #3). Measured on the board with the serial benchmark, Dom Casmurro, phase 1
code path versus the new one: **page turn p95 from 2,072 ms to 26 ms** and **book opening from 1,828 ms
to 50 ms**.

### Added

- Serial diagnostics console: `bench <path> <n> [offset]`, `benchb`, `heap`, `irq`, `sleep` and `help`,
  with `KEY k=v` output lines.
- `cyd2usb_legacy` build environment (`CYD_PERF_LEGACY=1`) to compare against the phase 1 code path.
- Firmware updates over USB serial, without the BOOT/RST buttons (`PING`, `OTA <bytes> <md5>`, `REBOOT`),
  with the `tools/ota/serial_ota.py` script. `flash` refuses images without serial update support
  (`--force` overrides).
- The new image is confirmed after the first full loop: with bootloader rollback enabled, an image that
  hangs before that falls back to the previous one on the next reset.
- Semantic versioning: a single version in `platformio.ini` (`[cyd] version`), validated by
  `tools/version.py`, which also adds the build metadata `+g<hash>[.dirty]`. The version is shown on boot,
  in the `PONG` reply and in the diagnostics screen.
- Diagnostics, "System" page: reading font mode (`ram <KB>`, `sd` or `none`).
- `irq` and `sleep` console commands to diagnose sleep over serial. Before sleeping, the serial port
  prints `SONO irq=… toque_desperta=… ext0=… ext1=…`.

### Changed

- The reading font is copied to RAM as a whole (50–68 KB); glyphs are no longer read from the SD card on
  every draw. Without a large enough free block, the font is read from the SD card as before.
- Page text cache: each page is decoded once and the 8 screen bands are drawn from that cache.
- Opening a book: the start of the file is read once and reused for the book ID, the encoding detection
  and the first text window. `last.txt` is only written when it changes, after the first page.
- Touch: while a finger is on the screen, the loop polls every 2 ms. A release is confirmed after 10 ms,
  and two page turns from touches are at least 120 ms apart.
- Touch calibration starts with a tap after the instructions; serial updates keep working meanwhile.
- Remounting the card keeps the font already in RAM and reloads it only if the file changed.
- Benchmark percentiles cover all `n` page turns (histogram), `n` goes up to 65,535, and the benchmark
  returns to the previous screen and book when it ends.

### Fixed

- "Sleep" turned the screen off but a touch did not wake the board: the touch SPI pins (CS 33, CLK 25,
  DIN 32) floated during deep sleep and could disable the XPT2046 PENIRQ. They are now held (CS high, CLK
  and DIN low) and released on boot, and the firmware waits for PENIRQ before deciding whether touch can
  wake the board.
- Out-of-bounds read with a truncated font file in RAM: the font loader now rejects files smaller than
  their glyph tables declare, and glyph reads are bounded by the copy size.
- The benchmark overwrote the real reading progress and `last.txt`; it no longer writes reading state.
- Benchmark percentiles covered only the last 64 page turns.
- Risk of a double page turn with the previous 6 ms release confirmation.
- Serial updates were unreachable during the blocking touch calibration, and waiting for the finger to
  lift had no timeout.
- With a failed display, the board keeps answering serial updates while there is serial traffic before
  sleeping.
- Serial update: the `\n` of a header ending in `\r\n` no longer becomes the first image byte, and the idle
  timer restarts after an update attempt.
- Font in RAM without memory for its tables: the copy is released and the firmware falls back to the SD
  card.
- An I/O error while redrawing the page now leads to the card error screen.

## [0.1.0] — 05/12/2026

Foundation.

### Added

- Display (ST7789 and ILI9341 profiles) with band rendering; XPT2046 touch with calibration stored in NVS
  and an accuracy test.
- FAT32 microSD and a folder-based library with collections (subfolders) up to 4 levels deep.
- TXT reading in UTF-8 and Windows-1252, with pagination, percentage and position resume; progress is
  saved with an atomic swap.
- Diagnostics (system, display, touch/SD, heap, timings, power), a 2,000-page automatic page-turn test and
  a boot guard against problematic books.
- Power: dim, screen off, sleep, and wake by touch or by the BOOT button.
- Native unit tests (Unity) for the pure logic, TXT and EPUB test corpus, and VLW fonts generated by
  `tools/fontgen`.

[Unreleased]: https://github.com/rodovalhofs/cyd-ereader/compare/v1.2.0...HEAD
[1.2.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v1.1.0...v1.2.0
[1.1.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v1.0.0-rc.1...v1.0.0
[1.0.0-rc.1]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.7.1...v1.0.0-rc.1
[0.7.1]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.7.0...v0.7.1
[0.7.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/rodovalhofs/cyd-ereader/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/rodovalhofs/cyd-ereader/releases/tag/v0.1.0
