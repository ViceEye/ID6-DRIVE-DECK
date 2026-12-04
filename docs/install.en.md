# Install on the head unit

[中文](install.md)

## Read this first
- **Only used on one car**: a 2019 F36 420i, NBT Evo software R19144I, screen 1280×480. On other cars, do the in-memory trial run in step 4 first. Do not install directly.
- The install script writes only to these places and touches nothing else:
  - `/var/opt/hmi/data/ID5/Plugins/F36Entry`
  - `/var/opt/hmi/data/ID5/F36DeckUI`
  - `/var/opt/hmi/data/ID5/PluginStaging/`
  - The RAM disk `/dev/shmem`
- It does not change coding, does not flash, and does not mount system partitions. Old versions and uninstalled files are **moved** to `PluginStaging/`, not deleted.
- Steps that change the head unit or run programs on the car are not executed without `--confirmed`. They only print a description. Read it carefully, then run again with `--confirmed`.
- The reader program shares the head unit's MOST diagnostic channel with plugins such as BoostDeck and WarmDeck. When they run together, each of them becomes slower.
- Restarting iDrive (`install.sh restart`) reboots the whole hu-omap, and SSH will disconnect.

## 1. Prepare the install package
Build by following [build.en.md](build.en.md), then:

```bash
make all
```

This gives you `dist/`, which contains `F36Entry/`, `F36DeckUI/` and `SHA256SUMS`. The speed unit is set by `SPEED_UNIT` in `local.env`. After installation it can also be switched in the settings.

## 2. Connect to the head unit
1. Park the car, switch the ignition on or keep iDrive awake, and preferably connect a battery charger.
2. Connect the OBD port to your computer with an ENET cable. Set the computer's wired network card to DHCP. After about a minute it gets a `169.254.x.x` address.
3. **Enable SSH**: if SSH on the head unit is not enabled, use [Bavarian SSH Client](https://ssh.bavarian-aa.uk/) and choose **Enable SSH**. SSH enabled this way is temporary and is turned off when the head unit restarts. On some head units port 22 is always open, and you can skip this step.
4. **Log in**: the ssh that ships with macOS no longer supports the `ssh-dss` host key that the head unit accepts, so log in with `nbt-ssh/` (it runs OpenSSH 9 in Docker). See [nbt-ssh/README.en.md](../nbt-ssh/README.en.md). The install script requires the session to be on the hu-jacinto node:

```bash
nbt-ssh/nbt-ssh.sh --bg --node hu-jacinto
```

You enter the root password yourself. This project does not provide it.

## 3. Read-only check

```bash
install/install.sh check
```

It shows the following. It is read-only and changes nothing:
- Which node the session is on;
- Whether the install package matches `SHA256SUMS`;
- Free space and memory;
- Installed plugins;
- Whether the screen and LayerManager exist;
- Whether a program of this project is already running.

## 4. Trial run in memory (recommended, installs nothing)
The files are placed in `/dev/shmem` (memory) on hu-omap and are gone when the head unit restarts. Go step by step, and add `--confirmed` to every step:

| Command | What it does |
|---|---|
| `install/install.sh ram-put --confirmed` | Copies the programs and UI files into memory and reads them back to compare |
| `install/install.sh ram-test --confirmed` | Runs the drawing tests on the head unit (no window, no bus reads) |
| `install/install.sh ram-idle --confirmed` | Runs the UI without a window for 3 × 20 seconds (no data / unchanged data / changing data) and prints CPU use |
| `install/install.sh ram-read 30 --confirmed` | Runs the reader program alone for 30 seconds, reads MOST only, and prints the readings |
| `install/install.sh ram-screen 15 --confirmed` | **Opens the window** for 15 seconds with simulated driving data, then removes the window automatically; use it to check that the picture position is right |
| `install/install.sh ram-clean --confirmed` | Removes these files from memory on both nodes |

## 5. Install

```bash
install/install.sh stage --confirmed
```

```bash
install/install.sh install --confirmed
```

```bash
install/install.sh restart --confirmed
```

- `stage`: puts the install package into the memory of hu-jacinto.
- `install`: first copies to `PluginStaging/`, reads back and compares with `SHA256SUMS`; only if they match is it moved to the final location. An existing old version is first moved to `PluginStaging/*.prev-<time>`.
- `restart`: restarts iDrive, which loads plugins only at startup. hu-omap reboots completely. Log in again after about a minute. If SSH was enabled temporarily with Bavarian SSH Client, enable it again.

## 6. Use
- In the iDrive "My Vehicle" menu, select **Drive Deck**.
- Turn the knob: move between the page tabs and the data.
- Press: open the detail for one item.
- BACK: go back; pressing BACK at the top level returns to the menu.
- OPTION → **Settings**: change the data on the Overview page, switch km/h / mph, restore defaults.

After you leave this page, the gauge window is hidden and the reader program stops after 3 seconds.

## View the logs

```bash
install/install.sh log
```

It shows the following, read-only:
- The entry plugin log `/var/opt/hmi/data/ID5/F36Entry.log`;
- The UI log `/dev/shmem/f36deck.log`;
- The ports in use;
- The CPU time of the processes;
- Whether there are new crash dumps.

## Uninstall

```bash
install/install.sh uninstall --confirmed
```

```bash
install/install.sh restart --confirmed
```

`Plugins/F36Entry` and `F36DeckUI` are moved to `PluginStaging/*.removed-<time>`, not deleted. Once you are sure you do not need them, delete them yourself.

## Troubleshooting
| Symptom | What to do |
|---|---|
| No Drive Deck in the menu | Check the entry plugin log in `install.sh log` for `activate -> 1` and `onInit`. Check whether Etch number 108 is used by another plugin (`scripts/fetch-car-libs.sh` lists them) |
| The page opens but shows no picture | Check the UI log. Head units whose screen size is not 1280×480 have not been tested |
| The gauge window stays on top of iDrive | The UI program hides itself if it gets no command from the entry plugin for 3 seconds; when the UI program exits, the entry plugin also removes the window. If it still stays, uninstall and restart |
| Readings are always `--` | The reader program is competing with another plugin for the MOST channel, or your car uses different diagnostic IDs. Use `ram-read` to look at the readings on their own |
| `DIFFERENT` during install | The file read back does not match the install package. The file stays in `PluginStaging/` and is not installed. Run `ram-clean`, `stage` and `install` again |
| `Expected the session on hu-jacinto` | Log in again with `nbt-ssh/nbt-ssh.sh --bg --node hu-jacinto` |
