# cyd-convert

PC converter for cyd-ereader: prepares EPUB, TXT and HTML files for the device and writes everything to
`<destination>/books/<collection>/`. The full guide, with options, limits and examples, is in
[`docs/converter.md`](../../docs/converter.md).

```
python -m pip install --user -r tools/converter/requirements.txt   # Pillow (optional) and pytest
python tools/converter/cyd_convert.py C:\Books --out D:\
python tools/converter/cyd_convert.py C:\Books --out D:\ --dry-run
python -m pytest tools/converter/tests -q
```

Requires Python 3.10 or newer. Only the standard library is required; without Pillow the cover is
removed instead of resized, and the report says so.

## Layout

| File | Role |
|---|---|
| `cyd_convert.py` | entry point (`python tools/converter/cyd_convert.py …`) |
| `cydconvert/cli.py` | command-line options |
| `cydconvert/batch.py` | discovery, collections, verified idempotent writes, report |
| `cydconvert/epub.py` | EPUB → optimized EPUB (DRM, OPF, spine, TOC, cover, chapter splitting) |
| `cydconvert/markup.py` | tolerant XML/XHTML reading, the tag subset the device renders, well-formed output |
| `cydconvert/textenc.py` | encoding detection (same rule as the firmware) and UTF-8 TXT |
| `cydconvert/naming.py` | FAT32-safe names and the firmware's path limit |
| `cydconvert/cover.py` | baseline JPEG cover (Pillow) |
| `tests/` | `pytest` over the fixtures in `test/fixtures/` (read in place) |
