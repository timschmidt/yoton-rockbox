# YM03 CPU clock and core voltage investigation

**First task for the next developer:** measure the core voltage selection
that Rockbox inherits on this player. Keep the CPU at 48 MHz and leave
regulator settings untouched during this first experiment. There is no
measurement yet that justifies changing the default.

The baseline is [port commit 900e607](https://github.com/timschmidt/yoton-rockbox/commit/900e607)
through patch `0021`. Release v1.0.0 ends at `0019`. See
[the comparison in section 17](../FINDINGS.md#17-cpu-frequency-and-core-voltage-2026-12-31)
for the operating points. This guide describes proposed experiments.
The host builds and SD tests have run. The clock experiments have not.

## Reproduce the baseline

Follow the [Linux prerequisites](../README.md#prerequisites-linux) and
[build instructions](../README.md#building) through card assembly in a fresh
checkout. They apply the numbered patches to Rockbox
`da70363db3f96b12af2808c9aa879b3ac9c5e8f8`. Run commands below from the
port repository root. The generated Rockbox checkout in `ext/rockbox`
is ignored by the outer repository.

Keep `build/ym03-main` unchanged as a reference. Make a second build for
the hooks in `apps/main.c`. Use a fresh directory each time the flags change.

```bash
set -e
sh tests/ym03_sd.sh
mkdir build/ym03-test
(export PATH="$PWD/tools/xbin:$PATH"
 cd build/ym03-test && ../../ext/rockbox/tools/configure --target=yotonym03 --type=N)
sed -i '/^export EXTRA_DEFINES=/s/$/ -DYM03_TESTMODE/' build/ym03-test/Makefile
grep -F -- '-DYM03_TESTMODE' build/ym03-test/Makefile
python3 tools/ym03_pagelink.py build/ym03-test link
arm-none-eabi-nm -n build/ym03-test/rockbox.elf |
  grep -E 'atj_pager_early_init|atj_usec|udelay|usb_drv_init|pager_init'
sha256sum build/ym03-{main,test}/rockbox.{ym03,pages}
```

With Arm GCC 15.2.0, the normal build produced a 64,200-byte resident image
and 384 KiB page store. The test build produced 65,144 bytes and 392 KiB.
These are reference sizes. Keep the ELF, resident image, pages, card files,
build flags and hashes for each run together. The SD test simulates commands
on the host and cannot validate physical timing.

## Read these implementations first

All Orpheus references below point to `d72b252eb15223658d6583db86b20834edb1cc5f`.
No Orpheus build or firmware installation is required.

| Question | Orpheus reference |
| --- | --- |
| Which voltage codes are allowed, and how are transitions tested? | [Level, vdd_write, switch and pairwise tests](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/crates/orpheus-power/src/clock.rs#L34-L195) |
| How are COREPLL, SYSCLK and SPI0 coordinated? | [Clock table and set_level](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/fw/atj2157-hal/src/clock.rs#L52-L130) and [resident NOR clock setter](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/fw/atj2157-hal/src/nor.rs#L185-L201) |
| What does the PMU register encode? | [VOUT_CTL fields](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/crates/atj2157-pac/src/pmu.rs#L20-L55) |
| How does timekeeping survive a change? | [Independent timer](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/fw/atj2157-hal/src/time.rs#L1-L11) and [delay calibration](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/fw/atj2157-hal/src/delay.rs#L1-L35) |
| When is a boost useful? | [Load policy, playback floors and USB cap](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/crates/orpheus-power/src/governor.rs) and [live governor inputs](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/fw/firmware/src/main.rs#L264-L310) |
| What was measured on the other firmware? | [Clock and decode benchmarks](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/docs/STATUS.md#L11048-L11060), [SD and USB DMA failures](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/docs/STATUS.md#L1307-L1319) and [unmeasured current costs](https://github.com/timschmidt/orpheus/blob/d72b252eb15223658d6583db86b20834edb1cc5f/docs/plan/01-hardware.md#L319) |

In the patched Rockbox checkout, start in `firmware/target/arm/atj2157/`.

| File or symbol | What to check |
| --- | --- |
| `crt0-atj2157.S`, `system-atj2157.c` | BSS is cleared before `atj_pager_early_init()`. Capture inherited state before `atj_rom_usb_clock_setup()`, which selects the 48 MHz PLL. |
| `usb-atj2157.c` | `usb_drv_init()` writes COREPLL again. Account for USB reconnection as well as startup. |
| `yotonym03/misc-yotonym03.c` | `dbg_hw_info()` is the existing **View HW info** screen. It shows SYSCLK and clock gates, but lacks VDD and COREPLL. |
| `system-atj2157.c`, `timer-atj2157.c` | SysTick, `atj_usec()` and `udelay()` use the fixed CPU rate. RTC timer T0 already serves the timer API and profiler. |
| `pager-atj2157.c`, `app.lds`, [page linker](../tools/ym03_pagelink.py) | `pager_init()` compares two NOR pages at boot. Check resident code, constants, callees and fault paths in the final ELF. |
| `yotonym03/pcm-yotonym03.c`, `yotonym03/sdmmc-yotonym03.c` | Monitor PCM DMA continuity and SD completion, including CMD13 failures. |
| `firmware/export/config/yotonym03.h`, `firmware/export/system.h` from the Rockbox root | `CPU_FREQ` is 48000000. Review Rockbox's existing `HAVE_ADJUSTABLE_CPU_FREQ` and `cpu_boost()` interface before considering a custom governor. |

## First experiment — read-only snapshots

1. In a diagnostic build, reserve a small fixed array in resident BSS.
   Save raw 32-bit register values at early entry, after ROM clock setup,
   after pager initialization, and before and after `usb_drv_init()`. Use
   explicit labels and a valid flag so an unreached stage is distinguishable
   from zero. Avoid logging, allocation and paged calls during early startup.
2. Display the captured values in `dbg_hw_info()` once the UI runs. The
   current screen and harness do not collect these snapshots automatically.
   A read with `yoton.py` after reboot measures the recovery environment.
   It cannot substitute for an in-firmware sample.
3. Compare cold NOR startup without USB, a RAM start from ADFU, and USB
   connection and removal. Record which stages actually ran. Repeat with
   the same card, player and build. Warm starts can inherit different state.

| Register | Address | Interpretation |
| --- | --- | --- |
| PMU VOUT_CTL | `0xc0010000` | Run VDD code is `word & 0x1f`. Preserve the full word to see USB supply changes in bits 29 and 28. |
| COREPLL_CTL | `0xc0000114` | Baseline setup writes `0x88`. |
| CMU_SYSCLK | `0xc0001000` | Baseline setup writes `0x03000002`. |
| CMU_SPI0CLK | `0xc0001020` | Record the selected low ten bits after the pager's clock test. |

For the documented codes, nominal millivolts are `700 + 25 * code`.
The reset default `0x14` corresponds to 1,200 mV. Orpheus uses `0x0c`
(1,000 mV) from 24 through 144 MHz. If Rockbox already reads `0x0c`,
there is no lower VDD in that table. If it reads higher, investigate
which boot stage selected it before considering any change. A register
code alone establishes neither measured rail voltage nor battery savings.

## Running on a player

Follow [hardware identification and backup](../README.md#installing-on-a-stock-yoton-ym03)
before any write. Keep both original 8 MiB backups and the known-good build
for that unit. Use a spare card with disposable test files. Confirm that
holding Right with the installed stub reaches ADFU before experimenting.

**The [RAM test harness](../tools/ym03_maintest.py) writes NOR by default.**
It replaces the page store starting at `0x762000` while loading the resident
image into RAM. The installed resident image at `0x7cc000` may then be
incompatible with the pages left on the player. Use `--no-pages` only when
the exact matching pages are already staged. The two baseline builds above
have different pages.

After the backup and recovery checks, the following are separate test runs
from ADFU. For playback, provide `/ym03test.mp3` on the card. The USB run
allows USB mode and does not perform the usual playback test.

```bash
python3 tools/ym03_maintest.py build/ym03-test --wps --png build/wps.png
python3 tools/ym03_maintest.py build/ym03-test --usb --png build/usb.png
```

The PNG captures the framebuffer after reboot. It only contains information
actually displayed. The test-mode fallback in `system-atj2157.c` checks
`current_tick > 60 * HZ` unless held. Clock bugs can invalidate
this timeout.

For a cold boot with the existing stub, stage a matching resident image
and page store together using the [update procedure](../README.md#updating-an-already-installed-player).
After testing, return to ADFU and use that procedure with the saved
known-good build and its card files before normal use. Do not reflash
sector 0 for clock experiments. If recovery fails, stop and record the
last working state.

## Only after the baseline is understood

* Test clock changes independently of voltage changes. Start with a
  fixed 48 MHz control and a test-only 96 MHz candidate at a confirmed
  common supply setting. Keep SD at its current speed. Defer 24 MHz idle
  until paging latency and USB clock requirements are understood.
* Establish an independent elapsed-time reference first. Check SysTick
  reload and phase, monotonic microseconds, delays crossing a switch,
  watchdog operation and profiler timing. A core-derived timer cannot
  independently verify its own frequency.
* Keep the entire transition resident. BASEPRI does not suppress the
  pager's high-priority faults. Quiesce NOR activity and account for DMA,
  interrupt paths and USB reinitialization. Orpheus switches SPI and CPU
  to independent sources during PLL changes, then restores the divider
  appropriate to the new rate. Its voltage increases precede clock
  increases and its voltage reductions follow clock reductions.
* Host-test all supported transitions, including equal levels, invalid
  requests and recovery from failure. On hardware compare known NOR
  data, SD file hashes after write and remount, USB transfers, repeated
  sleep/wake, and playback while browsing. Check for missed ticks, audio
  gaps, unexpected resets and extra SD errors. Stop on any regression.
* Measure idle and playback current separately under matched brightness,
  USB state, battery level, track, volume and DSP settings. Record the
  instrument and measurement point. USB input while charging includes
  charger load. Repeat trials and report variation before claiming a gain.

Record each run in this format, including failures.

```text
Port commit / Rockbox base / patches / compiler / flags / image hashes
Player revision / boot path / card / USB state / battery / instrument
Stage / VOUT_CTL / VDD code / COREPLL_CTL / SYSCLK / SPI0CLK
Workload / duration / external elapsed time / firmware ticks / current
NOR compare / SD hashes / USB errors / audio gaps / resets / recovery
Decision / remaining uncertainty
```

## Continue the patch series

Keep instrumentation, timing changes and policy in separate commits in
`ext/rockbox`. Check the current highest patch number before exporting.
For this baseline, mark the applied tip **before** editing, then export
only the new commits after review.

```bash
base=$(git -C ext/rockbox rev-parse HEAD)
# Edit and commit each change inside ext/rockbox in this shell.
git -C ext/rockbox diff --check "$base"..HEAD
git -C ext/rockbox format-patch --start-number 22 -o "$PWD/patches" "$base"..HEAD
```

Reapply the complete series to a fresh checkout of the pinned revision,
rerun the host tests and both builds, and check the installer size limits.
Commit the exported patches, tests and measured findings in the outer
repository. Keep device dumps and build outputs local.

The [installer](../tools/ym03_install.py) allows 424 KiB for pages
(`0x762000` to `0x7cc000`, end exclusive) and 77,808 bytes for the resident
image after its 16-byte header. The RAM harness also checks that the
resident image ends before the monitor at `0x118000`.
