# ID6 Drive Deck

[中文](README.md)

A dashboard for BMW NBT Evo (iDrive 6) head units. It adds a **Drive Deck** entry to the iDrive "My Vehicle" menu. When opened, it shows live engine, fuel and dynamics data in a pixel-style interface, operated with the center console knob.
Data is read **read-only** through the head unit's own MOST diagnostic channel. No external OBD device is needed.

![Overview page](docs/images/overview.png)

> **Note**
> - This is a personal project and is not affiliated with BMW. It has only been used on one car so far: a 2019 F36 420i (B48), NBT Evo software R19144I, screen 1280×480.
> - Other models, software versions and screen sizes have not been tested, and the diagnostic IDs may differ.
> - Installing means running a program on the head unit and writing to the plugin directory. Use at your own risk.
> - It does not change coding and does not flash anything. Uninstalling only moves the files aside.

## Features
- Five pages: Overview, Engine, Fuel, Dynamics, Diagnostics. Turn the knob to switch pages. Press it to see details for one item (minimum, average, maximum, and a bar chart of recent readings).
- 10 positions on the Overview page can be changed to other data. The speed unit, km/h or mph, can be switched (OPTION → Settings).
- The Diagnostics page can read fault codes. It is read-only and does not clear them.
- Data that cannot be read is shown as `--`. Readings above the warning limit turn red. Temperatures are shown in amber when the engine is cold.

![Dynamics page](docs/images/dynamics.png)

## Components
| Part | Location | Purpose |
|---|---|---|
| Entry plugin `F36Entry` | `entry/` | An RHMI plugin installed in iDrive: it adds the menu entry; shows / hides the gauge window when the page is opened or left; turns knob actions into commands; starts and watches the two programs below. It draws nothing itself |
| UI program `deck` | `src/`, `ui-px/` | RmlUi interface with CPU software rendering. It opens its own QNX Screen window on top of iDrive and redraws only the regions that changed. When the picture is static, CPU use is close to 0 |
| Reader program `deck-most` | `reader/` | Reads only the signals the current page needs, through the MOST diagnostic channel, and sends them to the UI over UDP. It stops when the page is left |

The three programs communicate over local UDP: 42892 carries commands, 42897 carries data, and 42898 carries "which signals to read".

## Quick start
RmlUi, FreeType and ID6 apps are git submodules pinned to fixed versions. Clone them together with the repository:

```bash
git clone --recursive https://github.com/ViceEye/ID6-DRIVE-DECK.git
```

If you already cloned without the submodules, run this in the repository:

```bash
git submodule update --init
```

Build and view the result on a Mac or Linux machine, no car needed:

```bash
make test
```

```bash
make view
```

`make view` needs SDL2. Use ←/→ to simulate turning the knob, Enter to press it, Backspace for BACK, and O for OPTION.

To build for and install on the head unit:
1. First prepare the cross-compile environment and copy the library files from your own car, following [docs/build.en.md](docs/build.en.md).
2. Then install step by step, following [docs/install.en.md](docs/install.en.md).

## Directory layout
| Path | Contents |
|---|---|
| `src/` | UI program: `render/` (software rasterizer, incremental redraw), `app/` (pages, data, knob), `platform/` (QNX Screen window, LayerManager, crash protection) |
| `ui-px/` | The interface's RML / RCSS and the pixel font subset |
| `entry/` | Entry plugin |
| `reader/` | Reader program |
| `install/` | Install script and its fake head unit tests |
| `nbt-ssh/` | SSH tool for logging in to the head unit from a Mac, see [nbt-ssh/README.en.md](nbt-ssh/README.en.md) |
| `scripts/` | Scripts for building, packaging, testing and fetching the car's library files |
| `tests/` | UI tests and screenshot hash baselines |
| `tools/` | Simulated data source, font subset tool |
| `third_party/` | The submodules RmlUi, FreeType and ID6 apps, and the two stb headers, see [THIRD_PARTY.md](THIRD_PARTY.md) |

## License
This project is licensed under [GPL-3.0-or-later](LICENSE). The licenses of third-party components are listed in [THIRD_PARTY.md](THIRD_PARTY.md).

The following items needed for building are closed source and are **not included in this repository**. You need to provide them yourself:
- The QNX 6.5 SDK (inside the cross-compile toolchain Docker image);
- The BMW HMI framework libraries on the head unit, and the QNX system libraries (copied read-only from your own car).

BMW and iDrive are trademarks of BMW AG.
