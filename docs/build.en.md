# Build

[中文](build.md)

Build on a Mac (Apple Silicon or Intel) or on Linux. The programs for the head unit are cross-compiled in Docker.

## What you need
| Purpose | Requirement |
|---|---|
| Third-party sources | `git submodule update --init` (RmlUi, FreeType, ID6 apps, pinned to fixed commits) |
| Building and testing on your machine | CMake 3.16 or later, Ninja, a C++17 compiler, Python 3 |
| `make view` (window preview) | SDL2 (Mac: `brew install sdl2`) |
| Regenerating fonts and entry plugin resources | Python packages Pillow and fontTools: `python3 -m venv .venv && .venv/bin/pip install -r requirements.txt` |
| Formatting after code changes (`make format`) | clang-format and Black, pinned versions: `.venv/bin/pip install -r requirements-dev.txt` |
| Building for the head unit | Docker, and two QNX 6.5 cross-compile images (see below) |
| Building for the head unit | Library files copied from your own car (see below) |

### QNX cross-compile images
Build the two images yourself with [luka-dev/qnx65-armv7-toolchain](https://github.com/luka-dev/qnx65-armv7-toolchain):

```bash
./host-scripts/qnx-run.sh build 8.5
```

```bash
./host-scripts/qnx-run.sh build 4.9
```

- Run these in the directory of that repository.
- You get two images: `qnx65-armv7-toolchain:8.5` and `qnx65-armv7-toolchain:4.9`. The UI program uses GCC 8.5 (C++17). The entry plugin and the reader program use GCC 4.9, because the entry plugin must be compatible with the head unit's C++ runtime library.
- The images contain the QNX 6.5 SDK, which is closed source. This repository does not provide it and does not distribute images built with it.

### Library files from the car
The entry plugin links against the BMW HMI framework libraries on the head unit. After building, you also check the result against the car's libc, libm, libsocket and libstdc++: every symbol the programs use must exist on the car.
These libraries are copied read-only from your own car into `car-libs/`. This directory is not committed to git.

1. First log in to the head unit by following step 2 of [install.en.md](install.en.md).
2. Run:

```bash
scripts/fetch-car-libs.sh
```

- On the head unit it only runs `uname`, `test`, `ls` and `cat`. It changes nothing.
- It tells you whether the framework library is the version this project was tested with.
- It also lists the Etch connector numbers of the plugins already installed on the car. The entry plugin uses 108, which must not conflict with another plugin.

## Settings
Copy `local.env.example` to `local.env` and edit it as needed. This file is not committed. The commonly used settings:

| Setting | Default | Description |
|---|---|---|
| `CAR_LIBS` | `car-libs` | Location of the car's library files |
| `QNX_IMAGE` / `QNX_IMAGE_49` | `qnx65-armv7-toolchain:8.5` / `:4.9` | Cross-compile images |
| `PYTHON` | `.venv/bin/python`, or `python3` if it does not exist | Python with Pillow and fontTools installed |
| `SPEED_UNIT` | `kmh` | Speed unit at startup on the head unit, `kmh` or `mph` |

Environment variables take priority over `local.env`. Relative paths are relative to the repository root.

## Common commands
| Command | What it does |
|---|---|
| `make host` | Builds the host version into `build/host/` |
| `make test` | Runs all tests that can run on your machine. No car or Docker image needed |
| `make view` | Opens a window and previews with simulated driving data |
| `make snapshots` | Renders every page to `build/shots/*.png` and compares with `tests/golden/snapshots.txt` |
| `make qnx` | Cross-compiles the UI program |
| `make reader` | Cross-compiles the reader program |
| `make entry` | Builds the entry plugin |
| `make package` | Packages into `dist/`, which the install script uses |
| `make all` | test + qnx + reader + entry + package |
| `make format` | Formats C/C++ (clang-format) and Python (Black) in the project style, see "Code format" below |
| `make font` | Regenerates the font subset after the UI text changed. It needs the full font: download it first with `scripts/fetch-font.sh` (about 49 MB, SHA-256 checked) |
| `make sim` | Runs tests and screenshots on QNX 6.5 running in QEMU (optional, see below) |

After cross-compiling, the script checks every imported symbol against the car's libraries and stops with an error if one is missing.
If `make package` finds that the source is newer than the built programs, it refuses to package, so that old programs are not installed on the car.

## Code format
The C/C++ style is in `.clang-format`, the Python style in `pyproject.toml` (Black). Both tools are pinned in `requirements-dev.txt`, so the same versions give exactly the same result.

- After changing code, run `make format`. To check without changing files: `scripts/format.sh --check`.
- In VS Code, install the recommended extensions "C/C++" (Microsoft) and "Black Formatter" when it asks. `.vscode/settings.json` points them at the same tool versions in `.venv` and formats on save.
- Tables that need their columns aligned (such as the request table in `reader/deck_most.c`) are wrapped in `clang-format off` / `clang-format on` comments and left alone.

## Tests
`make test` includes:
- Rasterizer coverage tests;
- Incremental redraw and full-screen redraw giving pixel-identical results under 300 random steps;
- No wake-up and no redraw when the picture is static;
- Screenshot hashes of every page matching the baseline;
- LayerManager handling (against a fake `LayerManagerControl`);
- The control port;
- The entry plugin's decision logic;
- The reader program (against the ID6 apps' fake MOST channel and fake DME);
- UI + reader + fake DME integration;
- The install script (against a fake head unit);
- The SSH tool (against a fake docker).

After you change the UI, the screenshot hashes will no longer match. First open the PNGs in `build/shots/` and confirm the pictures are what you want, then run the command below to update the baseline:

```bash
scripts/check-snapshots.sh --update
```

## Running QNX in QEMU (optional)
`make sim` runs the cross-compiled programs on QNX 6.5 (Cortex-A15) emulated by QEMU: it runs `deck-tests` and the CPU tests in three situations, then renders screenshots and compares their hashes with the screenshots made on the Mac. No car is needed.
You need to set these in `local.env`:
- `QEMU_BIN`: qemu-system-arm;
- `QNX_QEMU_BOOT`: the `tests/qemu` directory of the toolchain repository.

The emulator is much slower than the real hardware, so the CPU percentages should not be taken at face value. What you can use is "how many wake-ups, how many frames drawn, and whether it is 0 when static".
