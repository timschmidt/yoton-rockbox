# Rockbox on the Yoton YM03

This repository ports [Rockbox](https://www.rockbox.org) to the Yoton YM03 MP3 player
and includes USB tools for testing, installation, and recovery. The tested unit
has an Actions ATJ2157 (Cortex-M4 at 48 MHz), 320 KiB SRAM, 8 MiB SPI NOR,
a microSD slot, and a 128×128 LCD.

## Port highlights

[JoustaGuy](https://github.com/JoustaGuy/yoton-rockbox) contributed patches
`0005`–`0019`, page linker fixes, and the microSD assembly tool.

* **Clean hardware audio (`0007`, `0008`):** Matches the stock `AUD_DEV.DRV`
  DAC/PA setup and replaces software volume scaling with a native ATJ2157
  hardware DAC volume codec (`-72..0 dB`, soft-ramp, mute-on-stop) — removes
  background DAC buzz and expands usable volume headroom.
* **2.8× larger audio RAM (`0005`, `0006`, `0009`–`0012`):** Frees ~40 KiB of
  SRAM0 (giving **61.7 KiB** `audiobuffer`, vs. ~22 KiB stock port) while
  keeping full `.rock` plugin ABI compatibility (`rockbox_api = 0x604`).
* **Gapless transitions & smooth UI (`0013`–`0015`, `0018`):** Eliminates
  end-of-track stalls and transition stutter, fixes duplicate WPS seek bars,
  sleeps the ST7735S LCD panel with the backlight, and yields during the 120 ms
  screen-wake delay to reduce audio dropouts on wake.
* **Fast main-menu `Shuffle All` & quality-of-life (`0016`, `0017`, `0019`):**
  One-click `Shuffle All` streaming 8 KiB sector-aligned `CMD25` writes to
  `/.rockbox/shuffle_all.m3u8` (up to 2000 tracks by default), USB power and
  charger enable monitoring, 4.8 V BATADC scaling, `Filter First Keypress`
  enabled by default, and 6 safe bundled `.fnt` font sizes.
* **microSD reliability (`0020`, `0021`)** — The YM03 driver checks card
  errors and timeouts after writes and retries unanswered initialization
  probes on warm boots. These changes adapt techniques from
  [Orpheus](https://github.com/timschmidt/orpheus).

See [FINDINGS.md](FINDINGS.md) for hardware notes. Section 13 describes the
original port. Section 14 covers audio and memory improvements. Section 16
covers the SD driver changes and host test results.
For clock and voltage work, start with the [CPU and power investigation guide](docs/cpu-power.md).

## Layout

* `patches/` – the Rockbox port as numbered patches against upstream Rockbox
  (`0001`–`0021`, branched from Rockbox commit `da70363db3`).
* `yoton.py` – USB access to the player: boot-ROM recovery mode (ADFU), a small
  RAM monitor (`ymon`), NOR read/write, payload execution.
* `payloads/` – bare-metal code run from RAM or installed to NOR: the two-stage
  boot stub (`ym03boot1.c`, `ym03stub.c`), the NOR programmer, probes.
* `tools/ym03_pagelink.py` – links the demand-paged firmware (resident image +
  page store) using the profiled hot-section list `tools/ym03_hot.txt`.
* `tools/ym03_sdcard.py` – compiles the codecs and plugins that fit in RAM and
  assembles a lean, ready-to-copy `.rockbox/` + `Playlists/` tree for the
  microSD card (bundling 6 safe `.fnt` fonts and stripping heavy bitmap themes
  like `cabbiev2` that exceed YM03's RAM).
* `tools/ym03_install.py` – stages Rockbox to NOR and installs/restores the boot
  stub (`stage`, `flash-stub --i-have-a-backup`, `restore-vendor`).
* `tools/ym03_maintest.py` – boots a build from RAM in test mode and reads the
  results back (playback timing, UI key injection, fault/CPU profiles, …).

## Prerequisites (Linux)

* ARM cross-compiler (`arm-none-eabi-gcc` / `gcc-arm-none-eabi` + binutils)
* `git`, `make`, `perl`, `gcc` (host compiler for Rockbox build tools)
* Python 3 for building, plus `pyusb` (`python3-usb` or `pip install pyusb`) for USB access
* `lsscsi` to identify the player, plus udev permissions for non-root USB and `/dev/sg*` access:

```bash
sudo cp 99-actions-yoton.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

## Building

Use a fresh checkout for these steps. Configure Git's `user.name` and
`user.email` before running `git am`.
`tools/xbin` provides the `arm-elf-eabi-*` symlinks Rockbox's build system
expects (pointing to `/usr/bin/arm-none-eabi-*`).

```bash
git clone https://github.com/timschmidt/yoton-rockbox
cd yoton-rockbox

# 1. Clone Rockbox at the matching base commit and apply all port patches
git clone https://github.com/Rockbox/rockbox ext/rockbox
git -C ext/rockbox checkout da70363db3f96b12af2808c9aa879b3ac9c5e8f8
git -C ext/rockbox am "$PWD"/patches/*.patch

# Optional host regression tests for the patched YM03 SD driver
sh tests/ym03_sd.sh

# 2. Configure and build the demand-paged firmware
mkdir -p build/ym03-main
(export PATH="$PWD/tools/xbin:$PATH"
 cd build/ym03-main && ../../ext/rockbox/tools/configure --target=yotonym03 --type=N)
python3 tools/ym03_pagelink.py build/ym03-main link

# 3. Build all USB/NOR helper payloads and the two-stage NOR boot stub
make -C payloads

# 4. Assemble the card files in a dedicated local output directory
python3 tools/ym03_sdcard.py build/ym03-main sd-card
```

Check that `build/ym03-main/` contains both `rockbox.ym03` and `rockbox.pages`.
The installer also uses the helpers in `payloads/`, including `ym03boot1.raw`
and `ym03stub2.raw`. Check the card tool's summary for codecs, plugins, and
fonts. Use a separate output directory because the tool deletes existing
theme and font directories under the output's `.rockbox/`.

For profiling or key injection with `tools/ym03_maintest.py`, build in a fresh
build directory with `-DYM03_TESTMODE` added to the generated Makefile's
`EXTRA_DEFINES` before running the page linker.

### GitHub Actions

The manual [build workflow](.github/workflows/build.yml) contributed by
[matte-oss](https://github.com/matte-oss/yoton-rockbox) builds three helpers
(`bootof.bin`, `wdreset.bin`, `bkflag.bin`) and attempts a standard Rockbox
ZIP against upstream HEAD. Its `output` artifact may contain only the helpers if the
build fails. Use the local steps above for installation because the workflow
omits the page linker, boot stubs, and microSD assembly step.

## Installing on a Stock Yoton YM03

> **Safety warning:** Different hardware revisions of the Yoton YM03 exist.
> Always verify the chip ID and SPI NOR JEDEC ID **and** save a full 8 MiB NOR
> backup of your specific unit before writing anything to NOR.

### 1. Enter ADFU recovery mode and verify hardware

Connect the stock player (`10d6:1101`) and unmount its filesystems. Identify
its SCSI generic device with `lsscsi -g`. Replace `/dev/sg0` throughout this
guide with the player’s actual device before rebooting into ADFU (`10d6:10d6`).

```bash
python3 actions_probe.py --sg /dev/sg0 adfu-reboot
```

Confirm this unit has the supported **ATJ2157** SoC and **8 MiB Zbit SPI NOR**:

```bash
python3 actions_probe.py --usb adfu-info        # must print: chip id 0x3051 -> ATJ2157
python3 yoton.py run payloads/spiid.bin         # must contain JEDEC ID: 5e 40 17
```

Do **not** proceed if either ID differs.

### 2. Back up your unit's full 8 MiB SPI NOR

`tools/ym03_install.py` requires **both** the raw and descrambled 8 MiB backups
under `dumps/` (keep these files somewhere safe):

```bash
mkdir -p dumps
python3 yoton.py nordump 0 0x800000 dumps/nor_backup_8m.bin
python3 yoton.py nordump --descramble 0 0x800000 dumps/nor_descrambled_8m.bin
```

Confirm that each file is exactly 8,388,608 bytes and save copies elsewhere.
Keep the original files in `dumps/` for updates and recovery.

### 3. Stage Rockbox and install the boot stub

```bash
python3 tools/ym03_install.py build/ym03-main stage
python3 tools/ym03_install.py build/ym03-main flash-stub --i-have-a-backup
```

Proceed only if staging succeeded and the installer printed `sector 0 verify: OK`.

### 4. Cold-boot into Rockbox and copy `.rockbox/` to the microSD card

Reboot out of ADFU into Rockbox:

```bash
python3 yoton.py run payloads/bkflag.bin --args 1
python3 yoton.py run payloads/wdreset.bin       # USB disconnect error here is normal
```

Rockbox enumerates over USB as `10d6:1157` (`Rockbox media player`).

* **MicroSD format:** Rockbox requires **MBR + FAT32**. Large microSD cards
  (64–256 GB) typically ship as exFAT and must be reformatted to MBR + FAT32
  first.
* Copy the `sd-card/.rockbox` and `sd-card/Playlists` folders generated by
  `ym03_sdcard.py` to the root of your FAT32 microSD card, along with your music,
  then safely unmount/eject.
* **Theme / RAM note:** Avoid bitmap backdrops or full bitmap themes like
  `cabbiev2` (its RGB565 bitmaps alone require ~96 KiB vs. the YM03's ~62 KiB
  `buflib` audio pool and will starve playback / blank WPS). Solid/gradient UI
  colors, built-in `08-Rockfont`, and built-in monochrome icons use zero extra
  RAM; `tools/ym03_sdcard.py` bundles 6 safe `.fnt` font options (~5–6 KiB each
  when active).

## Updating an Already-Installed Player

Build the new firmware, payloads, and card files together. Keep the original
`dumps/nor_descrambled_8m.bin` in place for `stage`. This updates the staging
region, including the second boot stage, and leaves sector 0 intact.

Unmount the Rockbox player (`10d6:1157`) and use its SCSI generic device.

```bash
python3 actions_probe.py --sg /dev/sg0 adfu-reboot
```

Alternatively, hold **Right** while connecting the powered-off player. Once
ADFU (`10d6:10d6`) appears, run these commands from the repository root.

```bash
python3 tools/ym03_install.py build/ym03-main stage
python3 yoton.py run payloads/bkflag.bin --args 1
python3 yoton.py run payloads/wdreset.bin       # USB disconnect error is normal
```

After reboot, copy the updated `sd-card/.rockbox/` to the card root so the
codecs and plugins match the firmware. Preserve your settings and playlists.

## Controls & Boot Keys

| Context | Key | Action |
|---|---|---|
| **Boot** | *(none)* | Boot Rockbox (3 failed boots fall back to ADFU automatically) |
| **Boot** | Hold **Select** | Boot untouched stock Yoton firmware |
| **Boot** | Hold **Right** | Enter boot-ROM ADFU recovery mode (`10d6:10d6`) |
| **Menus / Lists** | **Up / Down** | Move selection |
| **Menus / Lists** | **Select** / **Right** | Open / confirm (hold **Select** = context menu) |
| **Menus / Lists** | **Back** / **Left** | Back (hold **Back** = jump to Now Playing) |
| **Menus / Lists** | **Menu** | Main menu (hold **Menu** = Quick Screen) |
| **Menus / Lists** | **Vol+ / Vol−** | Adjust hardware DAC volume directly from lists |
| **Now Playing** | **Select** / **Power** | Play / Pause (hold **Select** = context menu) |
| **Now Playing** | **Left / Right** | Previous / Next track (hold = rewind / fast-forward) |
| **Now Playing** | **Up / Down** or **Vol+ / Vol−** | Volume up / down (`-72..0 dB`) |
| **Now Playing** | **Back** | Return to browser (hold **Back** = stop playback) |
| **Main Menu** | **Shuffle All** | Scan `/Music` (or `/`) to `shuffle_all.m3u8`, shuffle, and play |

## Restore the stock boot record

Enter ADFU mode and confirm that `dumps/nor_backup_8m.bin` is the original
raw backup from this player. This command restores only sector 0 and leaves
the staged Rockbox data in place. Check for `sector 0 restored: OK`.

```bash
python3 tools/ym03_install.py build/ym03-main restore-vendor
```
