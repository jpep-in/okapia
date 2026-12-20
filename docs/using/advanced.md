<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

## Basilisk II + SheepShaver, reimagined

Think of Okapia as a new generation of the Basilisk II and SheepShaver experience: their proven Macintosh engines,
brought together in one application with a shared interface and a host layer for modern Macs and bare-metal Pi.
The emulators’ authors and upstream projects remain the foundation; Okapia adds the integration around them.

- **Two Macintosh generations in one app.** The startup disk selects the 68K or PowerPC engine, through one boot menu.
- **A display that belongs on a modern Mac.** Retina-aware menus and crisp, integer-scaled classic pixels.
- **A welcome page instead of a separate preferences editor.** Create a workspace, identify a ROM, add disks and start.
- **A Pi that boots directly into Mac OS.** The same application prepares its card; the Pi runs without Linux or a host OS.
- **Shared improvements below the interface.** An 80-bit softfloat FPU, AArch64 translators for 68K and PowerPC, a shared compositor and startup volume inspection.

Linux and Windows remain future desktop targets. The [desktop comparison](../topics/desktop.md#against-upstream-basilisk-ii-on-a-mac)
records the implementation details and current validation limits.

## 24-bit addressing on the 68K engine

The earliest Systems reuse Okapia’s `uae_cpu_2021` interpreter and its **68040 instruction table**. With the
Macintosh II ROM, Okapia presents a **68020** to the guest and uses **68881** floating-point behaviour when enabled.
That matters because the ROM’s FPU detection checks the saved FPU state. A 68040-format state makes System 6 report
that there is no FPU. The SE ROM also boots on this interpreter for the earlier Systems.

Classic Mac OS used the upper byte of some pointers for flags. Okapia applies **`0x00FFFFFF`** before translating
a guest address into a host address, so those flags stay in the pointer and do not affect the memory access. The
Mac II’s Slot Manager briefly switches addressing modes to find expansion cards. Okapia changes the mask to
`0x0FFFFFFF` for those reads to preserve the slot number and let the ROM find the video card.

Basilisk II’s older `uae_cpu` implements 24-bit access through memory banks. Okapia uses **masked direct
addressing** in the existing interpreter, so the early Systems fit into the same two-engine design. The 68K JIT
stays off during 24-bit starts. See the [System 6 addressing study](../notes/research/system6-24bit.md#what-24-bit-means)
and the [Mac II and SE ROM notes](../notes/research/macii-rom.md#video-in-slot-e).

## The 68K translator and FPU

The in-tree translator turns blocks of 68K instructions into AArch64 code and hands the remaining instructions
to the interpreter. It calls the same **80-bit softfloat FPU** for guest floating-point operations.

On **Apple silicon**, the translator is compiled in. The workspace’s `jit` preference controls its use.
On **Raspberry Pi**, the interpreter is the default. Translation needs an experimental build with
`OKAPIA_JIT_ARM64=1` and `jit true` in `Okapia_Prefs`.
Read the [68K engine notes](../topics/engine-68k.md#the-translator-okapia_jit_arm641-experimental) for details.

## PowerPC G4 with AltiVec

Okapia’s PowerPC engine emulates a **PowerPC 7400 (G4)** by default, including its **AltiVec** vector instructions.
Mac OS 9.2.2 uses those instructions to blend anti-aliased text. Visibility of the feature to classic software
depends on the System and ROM. The boot menu's **Settings → PowerPC CPU** chooses what the Macintosh is told it has;
**Auto** presents a 604e up to Mac OS 7.6.1, a G3 to Mac OS 8.0–8.6 (whose Apple System Profiler shows a G4 as
"Unknown type") and a G4 to Mac OS 9. The choice changes what Mac OS and its programs see, not the speed of the
emulation.

The PowerPC engine has its own optional **AArch64 JIT**. On both hosts, build with `OKAPIA_JIT_PPC=1` and enable
`jitppc true`. The translator runs supported instructions in host code, including selected AltiVec loads and
stores. Other instructions use the engine’s handlers. The [PowerPC engine notes](../topics/engine-powerpc.md#cpu-kpx_cpu-interpreted)
and [benchmark results](benchmarks.md) cover both execution paths.

The translator now remembers where translated subroutines should return and handles more common PowerPC
instructions directly. On a Pi 4 with Mac OS 9.2.2, enabling the translator raised Speedometer’s CPU score
from 3.77 to 43.88. That **11.6×** gain compares the whole JIT with the interpreter.

## How Mac OS 9 starts

Mac OS 9.1 and later expect services from **NanoKernel 2**, Apple’s low-level PowerPC kernel. The classic
SheepShaver path starts with NanoKernel 1 and keeps it running. Okapia’s New World path runs **Apple’s own
NanoKernel 2**, using the matching **Mac OS ROM** from the startup disk.

The challenge was to give Apple’s kernel the startup state it expects from a New World Macintosh. Okapia
provides the Open Firmware services that Apple’s **Trampoline** calls. The Trampoline builds the device tree and
boot records in the same Okapia process on both hosts, before the emulated devices are initialised. Okapia saves
those records for later starts and adapts them to its device model. The PowerPC engine then runs Apple’s kernel
without emulating a guest hardware MMU.

<figure class="boot-paths">
<figcaption id="boot-paths-caption">Four PowerPC boot paths, from ROM to Finder<span class="boot-paths-hint">Scroll sideways to compare</span></figcaption>
<ul class="boot-paths-legend" aria-label="Boot path legend">
<li><span class="boot-tag boot-apple">Apple original</span> Used as supplied by Apple</li>
<li><span class="boot-tag boot-patched">Patched</span> Apple code or boot data modified</li>
<li><span class="boot-tag boot-replaced">Reimplemented</span> Supplied by Okapia or SheepShaver</li>
<li><span class="boot-tag boot-skipped">Skipped</span> Apple stage bypassed</li>
</ul>
<div class="boot-paths-scroll" role="region" aria-labelledby="boot-paths-caption" tabindex="0">
<table>
<thead>
<tr>
  <th scope="col">Stage</th>
  <th scope="col">Original Mac<br><small>New World</small></th>
  <th scope="col">Okapia<br><small>New World ROM</small></th>
  <th scope="col">Okapia<br><small>Old World ROM</small></th>
  <th scope="col">Original Mac<br><small>Old World</small></th>
</tr>
</thead>
<tbody>
<tr>
  <th scope="row">ROM</th>
  <td>Boot ROM + the startup disk’s Mac OS ROM</td>
  <td><span class="boot-tag boot-apple">Apple original</span> Reads the disk’s own Mac OS ROM</td>
  <td><span class="boot-tag boot-patched">Patched</span> Loads a motherboard ROM, such as a Power Mac 9500 ROM, and patches it in memory</td>
  <td>4 MB ROM on the motherboard</td>
</tr>
<tr>
  <th scope="row">Firmware</th>
  <td>Open Firmware + Apple’s Trampoline</td>
  <td>
    <div><span class="boot-tag boot-replaced">Reimplemented</span> Open Firmware services</div>
    <div><span class="boot-tag boot-apple">Apple original</span> Trampoline runs using those services</div>
  </td>
  <td><span class="boot-tag boot-skipped">Skipped</span> Hardware initialisation and Open Firmware</td>
  <td>Hardware initialisation + Open Firmware</td>
</tr>
<tr>
  <th scope="row">Boot data</th>
  <td>Apple’s Trampoline builds boot records and flattens the device tree</td>
  <td><span class="boot-tag boot-patched">Adapted</span> Trampoline records and tree, saved and tailored to Okapia’s devices</td>
  <td><span class="boot-tag boot-patched">Patched</span> ROM configuration with SheepShaver device entries</td>
  <td>Firmware device tree and ROM configuration</td>
</tr>
<tr>
  <th scope="row">NanoKernel</th>
  <td>Apple NanoKernel 2 on later Mac OS 9</td>
  <td class="boot-key-cell boot-apple"><span class="boot-tag boot-apple">Apple original</span> NanoKernel 2 runs as supplied on the emulated PowerPC</td>
  <td class="boot-key-cell boot-patched"><span class="boot-tag boot-patched">Patched</span> NanoKernel 1 stays in use</td>
  <td>Starts on Apple NanoKernel 1</td>
</tr>
<tr>
  <th scope="row">System startup</th>
  <td>Apple’s 68K emulator and Toolbox startup</td>
  <td><span class="boot-tag boot-patched">Patched</span> SheepShaver adapts Apple’s 68K emulator and parts of the Toolbox</td>
  <td><span class="boot-tag boot-skipped">Skipped</span> The System’s switch to NanoKernel 2 is disabled</td>
  <td>The System can switch to NanoKernel 2 on compatible Macs</td>
</tr>
<tr>
  <th scope="row">Finder</th>
  <td>For example, 9.2.2 on compatible G3 and G4 Macs</td>
  <td>9.0, 9.1 and 9.2.2 reached the Finder in development tests</td>
  <td>Classic SheepShaver route through 9.0.4</td>
  <td>For example, 9.1 on a Power Mac 9500</td>
</tr>
</tbody>
</table>
</div>
</figure>

New World Mac OS 8.5 and 8.6 disks with NanoKernel 1 still follow the classic SheepShaver route. The NanoKernel 2
tests reached the Finder on Apple silicon. On a physical Pi 4, Mac OS 9.2.2 completed all three
Speedometer rounds with the interpreter and again with the PowerPC JIT. See the [full layer-by-layer diagram](../notes/research/macos9-boot-paths.md#side-by-side-layer-by-layer)
and the [shared startup implementation and tests](../notes/research/nk2-on-pi.md).

## Faster access to the SD card

Okapia maps the clusters of large disk images so that a seek can jump straight to the right part of the card.
It reuses the map when it can and reads whole files such as the cached Mac OS ROM directly. On the test Pi 4,
Mac OS 9.2.2 went from **36.83 to 29.49 seconds** to idle. The map holds locations only. Guest writes still go
to the card. [See the startup measurements](benchmarks.md#faster-starts-on-raspberry-pi).

## One foundation, two hosts

The [architecture illustration](architecture.md) shows the layers: the two emulators, Okapia’s shared code, Circle
for Raspberry Pi, and the desktop host for macOS, with Linux and Windows shown as coming soon.

## A workspace is a folder

Okapia keeps ROMs, disk images, preferences, parameter RAM and the shared folder together. The desktop host opens the same layout used by a Pi card. Shut down before moving that workspace between hosts, and run only one Okapia against it at a time.

The preferences file is **Okapia_Prefs**. Many settings can be changed in the boot menu; the [preferences reference](../preferences.md) documents the rest.

## Install a Pi release by hand

Download the archive for **Raspberry Pi 4** from the official release. Extract its contents onto a FAT32 card with 32 KB clusters, then add your ROMs and disk images.

The archive contains Okapia and the Pi boot files. It does not contain a Macintosh ROM or Mac OS. See the [manual card layout](../getting-started.md#the-card).

## Build the desktop application

From a prepared source checkout, the desktop build is:

```sh
make -C src/hosts/desktop
./scripts/make-desktop-app.sh
```

The result is `build/desktop/Okapia.app`. Dependencies, supported host behaviour and the headless test mode are described in [Desktop](../topics/desktop.md).

## Build for Raspberry Pi

The [build guide](../contributing/build.md) covers the toolchain, pinned submodules and patches. The [getting started documentation](../getting-started.md) explains staging the card.

Validate network, audio and storage behaviour on a physical Raspberry Pi before relying on a development build.

## Explore the project

- [Architecture](architecture.md): an illustrated view of the shared layers, hosts and platforms.
- [Storage](../topics/storage.md): disk access, repair and data safety.
- [Releases](../contributing/release.md): manifests, packaging and the release procedure.
- [Testing and debugging](../contributing/testing-and-debugging.md): host and hardware checks.
- [Contributor guide](../contributing/guide.md): conventions, licensing and working rules.

Okapia is GPLv3 or later, built on Basilisk II, SheepShaver and Circle. The [source repository](https://github.com/jpep-in/okapia) holds the code, documentation, issues and release files.

## Behind Okapia

Read [Making Of](making.md) for the development process, AI assistance, contributors and licences, or
[About Okapia](about.md) for Jonathan Pepin’s personal account of why it began.
