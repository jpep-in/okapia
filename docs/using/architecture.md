<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

## Two engines, one Okapia

Basilisk II provides the 68K Macintosh; SheepShaver provides the PowerPC Macintosh. Both are included in the
desktop application and the Pi kernel. The selected startup disk determines which one runs.

Okapia’s shared layer handles Macintosh-facing video, sound, input, disks and timing. The common firmware supplies
the welcome and boot-menu pages. Hardware-specific work stays in the host implementations.

## Interpreting and translating

The 68K engine can interpret instructions or translate blocks to AArch64. Translation belongs to the engine,
above the Circle/Desktop host boundary, and calls the shared 80-bit softfloat FPU for floating-point work.
Apple silicon desktop builds include the translator. The Pi interpreter remains the default and its translator
is an experimental build option. The PowerPC engine emulates a G4 7400 with AltiVec and has a separate optional
AArch64 translator on both hosts. Its New World startup path runs Apple’s Trampoline and NanoKernel 2.
See [how Mac OS 9 starts](advanced.md#how-mac-os-9-starts).

## Two cores at work

<div class="pi-cores" aria-label="Raspberry Pi 4 processor layout">
  <div><strong>Core 0</strong>68K or PowerPC<br/>Input, timers and I/O</div>
  <div><strong>Core 1</strong>Display compositor<br/>Conversion and scaling</div>
  <div><strong>Core 2</strong>Idle</div>
  <div><strong>Core 3</strong>Idle</div>
</div>

While the Macintosh keeps running, a second core prepares the picture for the screen. On a Mac, a separate
thread does the same job. On Pi 4 under Mac OS 9.2.2 with PowerPC JIT, OkapiaBench finished its timed work
in **595.1 seconds instead of 652.5**. Drawing rectangles ran 1.52× as fast and copying 16-bit pixels ran
1.50× as fast. [Display measurements and method](../topics/display.md#the-compositor).

## Circle and Desktop

**Circle** runs on the Raspberry Pi, with circle-stdlib supplying the C and C++ runtime. It gives Okapia access to
the board’s display, USB devices, card, audio and network. There is no Linux or host operating system underneath it.

**Desktop** uses SDL3 and host services to run Okapia as an application. The firmware asks for host services through
`okapia_host.h`; the shared emulator platform also uses board-compatible interfaces. This boundary lets the shared
Macintosh experience support additional hosts as their platform-specific implementations are developed.

## Available and coming soon

The current targets are **Raspberry Pi 4** and **macOS**, developed on Apple silicon. Linux has partial host support
but still needs a validated build. Windows needs host-specific work, including file access. Linux and Windows are
shown in grey as **Coming soon**; no release date or downloadable build is implied.

## Go deeper

The [technical architecture](../project/architecture.md) covers symbol separation, memory, timing and Pi multicore
plans. [Desktop](../topics/desktop.md) describes the current host implementation and its validation status.
