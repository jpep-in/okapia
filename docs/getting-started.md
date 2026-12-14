<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Getting started

> Manual SD card setup for a Raspberry Pi 4, and kernel testing under QEMU.

For the application-led path, start [on a Mac](using/mac.md) or [prepare a Pi card with the desktop app](using/pi.md).
Those guides cover the welcome page, workspaces, ROM and disk selection. This page remains the reference for manual
card formatting, boot files and QEMU; building Okapia is not required once a suitable public release exists.

Okapia ships no ROM, no System and no disk image: you supply them. Building the kernel itself is described
in [Building](contributing/build.md).

## What you need

| | |
|---|---|
| Board | Raspberry Pi 4. Pi 3 is the emulated development target and Pi 5 remains a compatibility target |
| Power | the official 5.1 V / 3 A supply. A small yellow lightning bolt on screen is the Pi firmware reporting under-voltage |
| Display | HDMI. The firmware reads the monitor's EDID; see [Display](topics/display.md) for monitors it drives at the wrong mode |
| Input | a USB keyboard and a USB mouse |
| Card | a microSD card, FAT32, **32 KB clusters** (see below) |
| 68K ROM | SE (`B2E362A8`) for System 1–4.0, Mac II (`9779D2C4`) for 4.1–6.x, Quadra/Centris 610, 650 or 800 (`F1ACAD13`) for System 7 through Mac OS 8.1 |
| PowerPC ROM | For the legacy path, a 4 MB Old World ROM such as Power Macintosh 9600 v1 (`960E4BE9`). For New World startup, keep the matching `Mac OS ROM` in the disk’s System Folder |
| System | A bootable image with a [matching System and ROM](using/help.md#which-systems). Mac OS 9.1 and 9.2.2 need the startup volume’s own compatible ROM file |

A physical Pi 4 completed [Speedometer](contributing/benchmarks.md#results) on System 7.5.5 and Mac OS 8.1,
8.6 and 9.2.2. Early SE and Mac II configurations still need physical board testing.
For MFS disks, [set the startup image manually](notes/research/macii-rom.md#not-done).

`scripts/check-rom.py <file>` verifies the 68K size, version and checksum, including the SE and Mac II.
For PowerPC it distinguishes legacy ROMs from NanoKernel 2. A NanoKernel 2 result requires the matching
`Mac OS ROM` in the startup disk’s System Folder. A standalone file cannot verify that pairing.
See the [compatibility table](using/help.md#which-systems).

## The card

Format the card as FAT32 with **32 KB clusters**. The kernel reports the detected size in the log
(`Card: FAT32, 32768-byte clusters`). Larger clusters shorten the file chains that FatFs walks when
building [fast seek maps](topics/storage.md#fast-seek-a-map-of-the-clusters-not-a-cache) for files of
1 MB or more. If a map cannot fit, FatFs walks the chain on demand. The maps contain only locations.

Files at the root:

| File | What it is |
|---|---|
| `start4.elf`, `fixup4.dat`, `bcm2711-rpi-4-b.dtb`, `armstub8-rpi4.bin` | the Raspberry Pi 4 firmware and ARM stub |
| `config.txt` | the Pi firmware's configuration (below) |
| `kernel8-rpi4.img` | Okapia, built for the Pi 4 |
| `okapia.rom` | the default 68K ROM (set by `rom`). Use `romse` and `romii` to select early ROMs explicitly |
| `powermac9600v1.rom` | an external PowerPC ROM (`romppc`) for disks without their own ROM file |
| `*.image`, `*.img` | disk images; any name works |
| `Okapia_Prefs` | [preferences](preferences.md), written with commented examples on the first boot if absent |
| `BasiliskII_XPRAM`, `SheepShaver_XPRAM` | each Macintosh's parameter RAM, written by Okapia |
| `okapia.log`, `okapia-previous.log` | the log of this session and the previous one, written by Okapia |
| `shared/` | the [shared folder](topics/shared-folder.md) |
| `BasiliskII.keycodes` | optional key-mapping override (see `keycodefile`) |

### Staging it

With a Pi 4 kernel built (`scripts/build-libs.sh pi4`, then `make -C src/kernel`):

```bash
./scripts/make-pi-sd.sh
```

It refuses a kernel built for QEMU (which carries no real SD driver), fetches nothing, and stages
`rpi4-sd-contents/`: firmware, ARM stub, `config.txt`, the kernel renamed `kernel8-rpi4.img`, and everything
in `qemu/sd-contents/` that is not a disk image. Disk images are left out on purpose — copy the one you
want by hand. Then:

```bash
cp -R rpi4-sd-contents/ /Volumes/OKAPIA/
```

### `config.txt`

The staged file is Circle's `config64.txt` plus an `[all]` section:

| Line | Why |
|---|---|
| `hdmi_force_hotplug=1` | brings HDMI up even when nothing was plugged in at power-on |
| `disable_overscan=1` | no TV safety border: a 1920×1080 output otherwise came back as 1824×984 in a black frame |
| `disable_splash=1`, `boot_delay=0` | no rainbow square, no pause before the kernel. The Pi firmware offers no custom splash image — only its own or none |
| `hdmi_group=2`, `hdmi_mode=87`, `hdmi_cvt=…`, `max_framebuffer_*` | commented out: a custom mode for a monitor the firmware drives at the wrong resolution (see [Display](topics/display.md#using-it)) |

Forcing a CEA mode (`hdmi_group=1`, `hdmi_mode=16`) used to pin every monitor to 1080p; Okapia asks the
firmware for its preferred mode instead.

## First boot

1. Power on. The chime plays from the ROM of the Macintosh that is about to start
   ([Sound](topics/sound.md#startup-chime)).
2. Two seconds of plain grey. **Hold Option** to open the boot menu, or set `bootmenu true` to always open it.
   With nothing bootable on the card, the menu opens by itself.
3. In the menu, pick the startup volume, the emulator for a universal System, read-only or mounted per
   volume, and the settings (memory, screen refresh, sound, mouse, language) — see
   [Boot menu](topics/boot-menu.md).
4. The Macintosh starts. **Always leave through Special → Shut Down** — see
   [Startup and shutdown](topics/startup-and-shutdown.md). The Pi cannot cut its own power: the screen goes
   dark and you switch it off.

If something goes wrong, mount the card on another computer and read `okapia.log` (or
`okapia-previous.log` after a restart): the kernel logs what the firmware granted, what it chose and why.
The boot menu's **Logs** tab shows the same log without taking the card out. Tick *Performance counters* there
(or set `perfreport true`) for counters every five seconds, and *Serial output* (`serial true`) to have the lines on the
serial port too: it is off by default on a board.

## Under QEMU, without a board

Stage ROMs and disk images in `qemu/sd-contents/`, then:

```bash
./scripts/build-libs.sh qemu
. scripts/env.sh && $MAKE -C src/kernel
./scripts/make-sd-image.sh
./scripts/run-live.sh
```

`run-live.sh` opens a window and a monitor socket; end the session with Finder → Shut Down, never by closing
QEMU — see [Testing and debugging](contributing/testing-and-debugging.md). QEMU emulates no sound output and
no RTC, and accepts video modes a real Pi refuses: validate on hardware.

## Common first-boot problems

| Symptom | Cause |
|---|---|
| Question-mark floppy | no bootable volume — see [Storage](topics/storage.md) |
| A blank "Welcome to Macintosh" box on System 7.1 | the wrong `modelid` for that System; leave `modelidauto true` — see [68k engine](topics/engine-68k.md#model-id) |
| "System 6.0.8 does not work with 32-bit addressing" after forgetting the PRAM | the startup disk fell back to the first `disk` line; pick the volume again in the boot menu |
| No shared volume under System 7.0 through 7.5.x | install the File System Manager 1.2 extension — see [Shared folder](topics/shared-folder.md) |
| No sound under System 7.0 or 7.1: no volume slider, the menu bar flashes for an alert | install the Sound Manager 3.1 extension, and QuickTime first on 7.0 — see [Sound](topics/sound.md#using-it) |
| The picture uses only part of the screen | the Mac's resolution is smaller than the output; pick another in Monitors or set `screen` |
| Wrong fonts in menus and icon labels | a damaged System — restage the volume before suspecting video |
