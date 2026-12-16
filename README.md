# cyd-ereader

**A Kindle-like e-book reader for the ESP32 "Cheap Yellow Display" (ESP32-2432S028).**

[![CI](https://github.com/rodovalhofs/cyd-ereader/actions/workflows/ci.yml/badge.svg)](https://github.com/rodovalhofs/cyd-ereader/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/rodovalhofs/cyd-ereader?include_prereleases&sort=semver)](https://github.com/rodovalhofs/cyd-ereader/releases)
[![License: GPL-3.0](https://img.shields.io/github/license/rodovalhofs/cyd-ereader)](LICENSE)
![Platform: ESP32](https://img.shields.io/badge/platform-ESP32-informational)

**English** | [Português](README.pt-BR.md)

cyd-ereader turns a cheap ESP32 board with a 2.8" touchscreen into a dedicated reading device. Your
library lives on the microSD card, pages turn instantly, and the device remembers where you stopped in
every book.

<p align="center"><img src="docs/images/screens.png" alt="Reading screen in light, sepia and dark colors, and the reading menu" width="860"></p>

## Features

- **Fast reading.** A page turns in about 20 ms (95% of turns under 45 ms, forward or back) and a book opens
  in about 45 ms, measured on the board.
- **Your library on the microSD.** Subfolders become collections, and the device resumes every book
  where you left off. "Continue reading" at the top opens the last book, and books can be sorted by title,
  most recently read or author.
- **Bookmarks** in TXT and EPUB: mark a page from the reading menu and jump back from the bookmark list.
- **EPUB 2 and 3** (without DRM): headings, quotes, lists, bold and italic, a table of contents to jump
  between chapters, and progress for the whole book. The first time you open a book it is prepared once
  (a few seconds, with a progress bar); after that it opens instantly. The library shows the title, author
  and cover of EPUBs you have opened. Illustrations (JPEG and PNG, since 1.1.0) are shown in the text at the
  width of the page, with their caption; touch and hold one to see it full screen.
- **Manga, manhwa and comics** (since 1.2.0), in landscape and panel by panel so the balloons are readable.
  The phone converts a CBZ/ZIP or the page images on the "Livros por Wi-Fi" page, in the original reading
  direction (manga right to left, manhwa as a scrolling strip). The same converter runs on the
  [Comics page](https://rodovalhofs.github.io/cyd-ereader/comics.html) of the site, which saves the `.cydq` for you
  to copy to the card. No comics come with the firmware: bring your own.
- **TXT in UTF-8 and Windows-1252**, detected automatically.
- **Portuguese hyphenation** (Liang patterns from hyph-pt) for EPUBs in Portuguese and for TXT files.
- **Comfortable typography.** Literata for reading in five sizes (13 to 22 px) and Noto Sans for menus,
  both built into the firmware with full Portuguese accents. Margins and line spacing (three levels each)
  and justification are adjustable, and changing the layout keeps your page.
- **Reading colors.** Light, sepia or dark, switchable at any time from the reading menu.
- **Seven themes** for the library and menus, five of them in the Frutiger Aero family (Aero Céu
  underwater, Aero Fruta, Aqua, Metro and Aero Noite) plus Clássico and Natal, customizable with your own colors and images: see [docs/themes.md](docs/themes.md).
- **Brightness** set by hand or automatically from the board's light sensor.
- **Settings on the device**: reading, appearance, brightness, sounds and vibration, power timings and system
  information.
- **Battery friendly.** The screen dims and the device sleeps automatically; a touch wakes it up on the
  same page. **Power off** (in the library menu) puts it to sleep until you press BOOT or RST.
- **Wi-Fi set up on the device** (0.7.0): pick your network from a list with signal strength, type the
  password on an on-screen keyboard with accents and symbols, and up to three networks are remembered. The
  Wi-Fi features live in a separate firmware on the same board (see [The Network app](#the-network-app));
  leaving them brings you back where you were.
- **OPDS catalogs** (0.7.0; OPDS 2 in 1.1.0): browse Project Gutenberg (Portuguese and full catalog), books in Spanish and French (two catalogs), or your own catalogs
  (calibre, for example) listed in `/.cyd/catalogs.txt`, search, see the summary and size, and download a
  book straight to `/books/Downloads` with a progress bar. HTTPS is always verified. See
  [docs/opds.md](docs/opds.md).
- **Send books over Wi-Fi** (0.7.0): "Receber livros por Wi-Fi" shows an address (and a QR code) to open on
  any phone or computer on the same network; drag `.txt` and `.epub` files onto the page, pick a collection
  and they go straight to the microSD. No app or internet connection needed. The address carries a 4-digit
  code that changes every time the screen opens, so others on the network can't send or list books.
- **Updates over USB** without pressing BOOT/RST, once the firmware is installed (see [Updating](#updating)).
- **PC converter**: prepares a whole folder of EPUB, TXT and HTML files for the card in one go, repairing
  broken books and converting old TXT encodings: see [docs/converter.md](docs/converter.md).

## Themes

<p align="center"><img src="docs/images/themes.png" alt="The library in the seven built-in themes" width="760"></p>

The styles are inspired by those systems; no official logos or assets are used.

## What you need

| Item | Notes |
|---|---|
| **ESP32-2432S028 "CYD2USB"** | The version with **two USB ports** (micro-USB and USB-C), 240 × 320 screen, resistive touch |
| **microSD card** | FAT32, up to 32 GB |
| **USB cable with data lines** | A USB-C ↔ USB-C cable does not work on this board; use USB-A ↔ USB-C or micro-USB |
| **2.4 GHz Wi-Fi** (optional) | For catalogs and sending books over Wi-Fi (WPA2 or open; the ESP32 has no 5 GHz) |

## Install

Install from your browser: https://rodovalhofs.github.io/cyd-ereader

Or install by hand:

1. Download `cyd-ereader-<version>.bin` from the [latest release](https://github.com/rodovalhofs/cyd-ereader/releases).
2. Flash it at offset `0x0` (the image holds both firmwares, the reader and the Network app):

   ```sh
   pip install esptool
   esptool --chip esp32 --port COM5 write-flash 0x0 cyd-ereader-1.2.0.bin
   ```

   On Linux and macOS the port looks like `/dev/ttyUSB0`. If the tool cannot connect, hold **BOOT**, tap
   **RST**, release **BOOT** and try again.
3. Prepare the microSD card:

   ```
   /books/        ← your books (subfolders become collections)
   ```

   The reading fonts are built into the firmware. Optional: theme customizations in `/.cyd/themes/`
   ([docs/themes.md](docs/themes.md)).

4. Insert the card and power the board on. On first boot, the device asks you to calibrate the touch.

> You can also send books to the device from your browser: over USB at
> https://rodovalhofs.github.io/cyd-ereader/send.html (firmware 0.3.0 or newer, Chrome or Edge), or over
> Wi-Fi with **Menu > Livros por Wi-Fi > Receber livros por Wi-Fi** (firmware 0.7.0 or newer, any browser).

## The Network app

Since 0.7.0 the board carries two firmwares side by side: the **Reader** (library, reading, settings) and the
**Network app** (Wi-Fi, OPDS catalogs, downloads and receiving books over Wi-Fi). Keeping the network code out
of the reader leaves all of its memory for books, and gives the Wi-Fi and HTTPS code the whole memory when it
runs.

- **Menu > Livros por Wi-Fi** restarts the board into the Network app, which connects to a saved network and
  opens the Wi-Fi panel with **Catálogos**, **Receber livros por Wi-Fi** and **Trocar rede**. The switch takes
  a few seconds and shows "Abrindo a Rede...".
- **Sair** (or **Concluir**, or **Ler agora** after a download) restarts back into the Reader: the same
  collection, the open book at the same page, or the book you just downloaded.
- Any reset, power loss, crash or sleep in the Network app comes back to the Reader. If the Network app is
  missing or damaged, the Reader shows a message and keeps working.

## Updating

Once 0.7.0 is installed, update both firmwares over USB, no buttons needed:

```sh
pip install pyserial
python tools/ota/serial_ota.py --port COM5 flash cyd-ereader-<version>-leitor.bin cyd-ereader-<version>-rede.bin
```

Each firmware can only write the other one, so the tool switches between them by itself (it may restart the
board two or three times) and ends in the firmware that was running. `--app leitor` or `--app rede` writes
only one. `python tools/ota/serial_ota.py --port COM5 app rede` switches firmware by hand, and `ping` shows
which one is running. Coming from 0.6.0 or older, run the same command: the first image goes in as before
and the second one is written by the new firmware. Writing the full image at `0x0` (see [Install](#install))
also works and always restores both.

## Roadmap

- [x] **0.1.0**: foundation (screen, touch, microSD, library with collections, TXT reading, sleep)
- [x] **0.2.0**: performance (page turn from ~1.9 s to ~25 ms), USB updates
- [x] **0.3.0**: settings, 5 font sizes, brightness (manual and automatic), 7 themes, light/sepia/dark
  reading colors, sleep and power-off
- [x] **0.4.0**: EPUB 2 and 3 (no DRM), table of contents, Portuguese hyphenation, covers in the library
- [x] **0.5.0**: PC converter
- [x] **0.6.0**: bookmarks, library sorting and "Continue reading", margins and line spacing
- [x] **0.7.0**: Wi-Fi, OPDS catalogs (Project Gutenberg and others), send books from your phone or
  computer over Wi-Fi, in a separate Network app
- [x] **1.0.0**: browser installer, user guide, ready-to-flash binaries
- [x] **1.1.0**: illustrations in EPUBs, OPDS 2 catalogs, one "Livros por Wi-Fi" button
- [x] **1.2.0**: manga, manhwa and comics panel by panel, converted on the phone; Komga catalog

Not planned: DRM, PDF, MOBI and catalogs with login.

## Building from source

The firmware uses [PlatformIO](https://platformio.org/), the Arduino-ESP32 framework and
[LovyanGFX](https://github.com/lovyan03/LovyanGFX).

```sh
pio run -e cyd2usb                 # build the Reader (app0)
pio run -e cyd2usb_net             # build the Network app (app1)
pio run -e cyd2usb -t upload       # flash the Reader over USB
pio run -e cyd2usb_net -t upload   # flash the Network app over USB (goes to app1)
pio test -e native                 # unit tests on your computer (needs GCC)
```

See [CONTRIBUTING.md](CONTRIBUTING.md) for the development workflow.

## Versioning

Releases follow [Semantic Versioning](https://semver.org/). The version is shown on boot and in the
diagnostics screen. Changes are listed in the [CHANGELOG](CHANGELOG.md).

## License

cyd-ereader is free software under the [GNU GPL v3.0](LICENSE).

**Credits:**
- Fonts: [Literata](https://github.com/googlefonts/literata) and
  [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic), SIL Open Font License 1.1 (see
  [`data/fonts/OFL.txt`](data/fonts/OFL.txt)).
- Graphics: [LovyanGFX](https://github.com/lovyan03/LovyanGFX), FreeBSD license.
- Hyphenation: Portuguese patterns from [hyph-pt](https://github.com/hyphenation/tex-hyphen) (hyph-utf8),
  BSD 3-Clause license.

The full third-party license notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This project is not affiliated with Amazon, Kindle or the board manufacturers.
