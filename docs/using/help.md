<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

## What does Okapia include?

The Macintosh emulator, the boot menu and, in the desktop application, the tools to prepare a Raspberry Pi card. It does not include Apple ROMs, Mac OS, applications or bootable disk images. You supply those files.

## Which systems?

Okapia runs classic Macintosh systems from **System 1 to Mac OS 9.2.2**. The system on your startup disk normally
chooses the engine and, on 68K, the Macintosh model. Use the ROM that matches that system.

| System on your disk | ROM to look for | Engine |
| --- | --- | --- |
| System 1 to 4.0 | Macintosh SE, checksum `B2E362A8` **(Recommended)** | 68K, 24-bit |
| System 4.1 to 6.x | Macintosh II, checksum `9779D2C4` **(Recommended)** | 68K, 24-bit |
| System 7 to Mac OS 8.1 | Quadra/Centris 610, 650 or 800, checksum `F1ACAD13` **(Recommended)** | 68K |
| System 7.5.2 to Mac OS 9.0.4 | Old World ROM, for example Boot TNT 0.1p<br>Power Macintosh 9500 v1 `96CD923D` · v2 `9630C68B`<br>Power Macintosh 9600 v1 `960E4BE9` **(Recommended)** · v2 `960FC647` | PowerPC |
| Mac OS 8.5 and 8.6 | The matching **Mac OS ROM** inside the startup disk’s System Folder | PowerPC, New World |
| Mac OS 9.0, 9.1 and 9.2.2 | The matching **Mac OS ROM** inside the startup disk’s System Folder | PowerPC, New World, NanoKernel 2 |

In **24-bit mode**, the Macintosh can use up to **4 MB of RAM with the SE ROM** or **8 MB with the Mac II ROM**.
The Mac II ROM also supports display modes with **up to 256 colours**.

The recommended 68K ROMs in the table have reached the Finder in Okapia development tests. The Quadra/Centris
`F1ACAD13` is the reference ROM for System 7 to Mac OS 8.1.

<details class="rom-recommendations">
<summary>More 68K ROMs recommended for System 7.x to 8.1</summary>

These alternatives reached the Finder on **System 7.1, System 7.5.3 and Mac OS 8.1** on Apple silicon,
using Okapia’s 68K interpreter.

| ROM | Checksum |
| --- | --- |
| Quadra/Centris 610 and 650 | `F1A6F343` |
| Macintosh LC III, earlier revision | `EC904829` |
| Macintosh LC III, later revision | `ECBBC41C` |
| PowerBook 160, 165, 165c, 180 and 180c | `E33B2724` |
| PowerBook Duo 210, 230 and 250 | `ECFA989B` |

See the [68K ROM test record](../topics/engine-68k.md#system-71-rom-checks-on-desktop).

</details>

Some versions from 7.5.2 through 8.1 come on disks that can start either engine. Mac OS 8.5 and later require
PowerPC. Mac OS X is outside this range.

**Apple silicon Mac** development tests reached the Finder on the early SE and Mac II systems, and on Mac OS
9.0, 9.1 and 9.2.2 with the New World route. **Pi kernel tests without a physical board** reached the Finder on System 3.3 and
6.0.8 with the Mac II ROM and on those three Mac OS 9 versions. On a **physical Pi 4**, System 7.5.5 and Mac OS 8.1,
8.6 and 9.2.2 completed [Speedometer](benchmarks.md) with and without JIT. The early 24-bit ROMs and the
9.0 and 9.1 NanoKernel 2 paths still await hardware confirmation. See the [early 68K test record](../notes/research/macii-rom.md#where-it-stands)
and the [NanoKernel 2 test record](../notes/research/nk2-on-pi.md#tests).

Some of the earliest images use MFS. They need a configured `disk` entry because the boot menu does not list MFS
volumes. See the [MFS setup notes](../notes/research/macii-rom.md#not-done).

## Where do I get a ROM?

A ROM is the Macintosh’s startup firmware. You need a suitable ROM file from your own Macintosh setup. Okapia does not distribute or link to ROM downloads.

Use the [table above](#which-systems) to match your ROM to the System. Add a standalone SE, Mac II, Quadra or
Old World PowerPC ROM on the welcome page to see how Okapia identifies it. A New World disk with a compatible
`Mac OS ROM` in its System Folder supplies its own ROM. Okapia reads it from the startup volume, including HFS+
volumes, before looking for a separate PowerPC ROM.

## Which disk images?

Use an **uncompressed, raw image** of a hard disk or a CD. An image may contain a single volume or a whole disk. HFS is supported, with HFS+ for systems that understand it.

Common names include `.img` and `.image` for hard disks, and `.iso`, `.toast` or `.cdr` for CDs. The filename alone does not prove the file’s format. Convert compressed `.dmg`, `.sit` and compressed Disk Copy images before adding them.

To start immediately, use a disk with Mac OS already installed. A data disk will mount, but it cannot start the Macintosh by itself.

## Why is there a question-mark floppy?

The Macintosh has not found a bootable system. Return to the boot menu and check that the chosen disk has Mac OS installed and is compatible with the selected ROM. The welcome page’s verdict helps identify a mismatch.

## How do I keep my disk images safe?

Shut down the classic Macintosh before quitting, removing the card or copying a workspace. Keep a backup of
important disk images and use a separate workspace for early Systems. A newer Finder can change an early
startup disk if it is mounted and writable.

Okapia checks the startup volume’s state. It can repair supported HFS volumes; Mac OS handles repair of HFS+
volumes. See [storage and repair](../topics/storage.md#hfs-volumes).

## Where is the shared folder?

The **shared** folder in your workspace is the way to exchange files with the classic Macintosh. Under some early System 7 versions, the File System Manager extension is needed before that volume appears. See [the shared folder guide](../topics/shared-folder.md#using-it).

## How do I open the boot menu?

Hold **Option** at startup, or enable **Show this menu at startup** in Okapia. With no bootable disk, the menu opens automatically.

The same boot menu lets you choose a startup disk, adjust settings and display options, and read the logs on Mac
and Raspberry Pi. On the **System** tab, select a volume to see its engine, ROM and disk status. Click a column
heading to sort the list, or choose **New Volume…** to make a blank HFS disk image.

<!-- boot-menu-preview -->

Use **Fast start** on a Mac OS 9.1 or 9.2.2 disk with its own ROM to speed up the trip to the Finder. It is
a setting for that startup volume. See [the boot menu guide](../topics/boot-menu.md#using-it) for details.

On PowerPC, **Special → Restart** brings you back through the boot menu. Starting the same legacy setup can
resume the Macintosh’s internal restart. Changing the startup disk or settings can require a full Okapia restart.
The NanoKernel 2 route restarts through the menu.

## Where are the logs?

Open the boot menu’s **Logs** page to read the current log. Select **Previous session** to see the preceding run.
These controls are shared by Mac and Raspberry Pi.

The log files are also kept in your workspace: **okapia-desktop.log** and **okapia-desktop-previous.log** for a
desktop session; **okapia.log** and **okapia-previous.log** for a Pi session. Shut down the classic Macintosh before
moving its workspace or removing its card to read these files on another computer.

## Can I use Linux or Windows?

The desktop application currently targets macOS first. Linux and Windows are potential future desktop platforms. The downloads page only lists platforms that have published release files.

## What should I include in a bug report?

Include your Okapia build, host or Pi model, ROM identity, Mac OS version, what you did and what happened. Screenshots help when the problem is visible.

Include the relevant session’s log from the **Logs** page or your workspace.

Read the log before sharing it: it may contain workspace paths or filenames. Keep Apple ROMs and disk images out of bug reports. Use [GitHub Issues](https://github.com/jpep-in/okapia/issues) to report a reproducible problem.
