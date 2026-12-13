# Contributing to cyd-ereader

Thanks for your interest! Bug reports, ideas and pull requests are welcome.

## Before you start

- **Questions and ideas:** use [Discussions](https://github.com/rodovalhofs/cyd-ereader/discussions).
- **Bugs:** open an [issue](https://github.com/rodovalhofs/cyd-ereader/issues/new/choose) with the
  firmware version (shown on boot and in the diagnostics screen) and the steps to reproduce.
- **Larger changes:** open an issue first so we can agree on the approach.

## Development setup

You need Python 3.10+ and [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html).

```sh
pio run -e cyd2usb              # build the Reader (app0)
pio run -e cyd2usb_net          # build the Network app (app1, ADR-0009)
pio run -e cyd2usb -t upload    # flash the Reader over USB
pio run -e cyd2usb_net -t upload  # flash the Network app over USB (app1)
pio device monitor -b 115200    # serial monitor
pio test -e native              # unit tests on your computer
```

The first ESP32 build recompiles the Arduino-ESP32 framework with the settings in `custom_sdkconfig`
(TCP window, TLS buffers) and takes several minutes; later builds reuse it. On Windows, run it from
PowerShell or cmd: ESP-IDF refuses MSYS/Git Bash shells. If the Rede build stops at "framework sem a janela
TCP de 16 KB", the framework package was reinstalled without these settings: delete `sdkconfig.defaults` and
`sdkconfig.cyd2usb*` in the project root and build again.

The `native` environment needs a host GCC. On Windows, install [MSYS2](https://www.msys2.org/) and put
`C:\msys64\mingw64\bin` on your PATH (`tools/test-native.ps1` and `tools/test-native.sh` do this for you).

Once a board runs the firmware, you can update it over USB without pressing BOOT/RST:

```sh
python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb/firmware.bin .pio/build/cyd2usb_net/firmware.bin
```

Each firmware only writes the other one; the tool reads the role from each image and switches between the
Reader and the Network app by itself. `--app leitor|rede` writes only one.

## Project layout

| Path | Contents |
|---|---|
| `src/` | Firmware: hardware layer (`hal/`), screens (`ui/`), application (`app/`) |
| `lib/` | Hardware-independent modules (text, layout, reader, library, storage…), unit-tested on the PC |
| `test/` | Unity test suites and fixtures |
| `tools/` | Font generator, test corpus generators, serial updater |
| `docs/` | Public documentation (for example, [theme customization](docs/themes.md)) |
| `data/fonts/` | Font license and `.vlw` files for the optional microSD override and the `cyd2usb_legacy` build (the reading fonts are built into the firmware since 0.3.0) |

## Pull requests

1. Branch from `main` (`feat/<issue>-short-name` or `fix/<issue>-short-name`).
2. Keep the logic in `lib/` testable on the PC and add tests for it.
3. Make sure `pio test -e native` passes and every firmware environment builds; CI checks both.
4. Changes to the firmware must be tested on a real board; say in the PR what you tested.
5. Reference the issue (`Closes #N`) and add an entry to [CHANGELOG.md](CHANGELOG.md) under *Unreleased*.

Code comments and the device interface are in Brazilian Portuguese; English is fine in issues and PRs.

By contributing, you agree that your contributions are licensed under the [GPL-3.0](LICENSE).
