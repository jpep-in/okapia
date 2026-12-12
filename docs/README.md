<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Okapia documentation

Okapia runs a classic Macintosh on macOS and directly on Raspberry Pi hardware. Basilisk II (68k) and
SheepShaver (PowerPC) share the boot menu and platform layer; Circle lets a Pi boot straight into Mac OS. This tree is the single
reference for how it works, what is done, what is left, and what it cost to learn.

Every page on a subject covers both how to use it and how it is built. A fact carries its evidence — a
`file:line`, a measurement, or a source — so it can be checked instead of believed.

## Reading paths

**You want to run it.** Start [on a Mac](using/mac.md) or [on a Raspberry Pi](using/pi.md). [Help](using/help.md)
covers the common questions; [Getting started](getting-started.md) covers manual Pi setup, then [Preferences](preferences.md). The
"Using it" section of any topic page covers the rest.

**You want to contribute.** [Vision](project/vision.md) → [Architecture](project/architecture.md) →
[Decisions](project/decisions.md) → [Contributor guide](contributing/guide.md) →
[Building](contributing/build.md) → [Testing and debugging](contributing/testing-and-debugging.md), then
the topic you are touching.

**You are an AI agent.** [`AGENTS.md`](../AGENTS.md) holds the rules for every session. Read
[Architecture](project/architecture.md) once, then the topic page before changing anything in its area:
the "Pitfalls" section there is what previous sessions paid for.

## Map

### Project

| Page | What it answers |
|---|---|
| [Vision](project/vision.md) | What Okapia is for, and what it is not |
| [Decisions](project/decisions.md) | What is settled, why, and what would reopen it |
| [Architecture](project/architecture.md) | Layers, the merged image, what exists once, memory, timing, repository layout |
| [Roadmap](project/roadmap.md) | Where each topic stands, and the milestones |
| [Glossary](project/glossary.md) | The vocabulary of the Macintosh, Circle and the two emulators |

### Using Okapia

| Page | What it answers |
|---|---|
| [Start on Mac](using/mac.md) | Workspace, ROM, disk and the first Finder |
| [Start on Raspberry Pi](using/pi.md) | Prepare a card with the desktop app, connect and boot |
| [Help](using/help.md) | ROMs, disk formats, compatible systems and troubleshooting |
| [Advanced](using/advanced.md) | Manual setup, preferences and paths into the technical documentation |
| [Architecture overview](using/architecture.md) | Shared engines and layers, Circle/Desktop hosts, available and planned platforms |
| [Public benchmarks](using/benchmarks.md) | 68K and PowerPC JIT, System comparisons, application workloads and Pi measurements |
| [Making Of](using/making.md) | Research, testing, AI assistance, upstream contributors and licences |
| [About Okapia](using/about.md) | Jonathan Pepin’s account of why he started the project |
| [System extensions](using/extensions.md) | Sound Manager and File System Manager requirements, shared by both startup guides |
| [Getting started](getting-started.md) | Hardware, the SD card, ROMs, the first boot |
| [Preferences](preferences.md) | Every keyword of `Okapia_Prefs`, including those that do nothing here |

### Topics

| Page | Subject |
|---|---|
| [Startup and shutdown](topics/startup-and-shutdown.md) | Power-on, engine switch, restart, shut down |
| [Boot menu](topics/boot-menu.md) | The Okapia firmware: chooser, settings, UI toolkit, translations |
| [68k engine](topics/engine-68k.md) | Basilisk II: CPU, FPU, the experimental translator, ROM, model ID, performance |
| [PowerPC engine](topics/engine-powerpc.md) | SheepShaver: CPU, memory layout, ROMs, integration |
| [Display](topics/display.md) | Outputs, EDID, resolutions, the compositor |
| [Sound](topics/sound.md) | Outputs, volume, the audio pump, the startup chime |
| [Input](topics/input.md) | Keyboard and mouse |
| [Storage](topics/storage.md) | Disk images, data safety, repair, CD-ROM, provisioning |
| [Shared folder](topics/shared-folder.md) | Exchanging files with the card |
| [Clock and PRAM](topics/clock-and-pram.md) | Time, and what the Macintosh remembers |
| [Desktop](topics/desktop.md) | Okapia on macOS: a card folder, the same menu and Macintosh, the test mode |
| [Network](topics/network.md) | Cable and Wi-Fi: the Mac shares the Pi's MAC address; settings, design, trials left |

### Contributing

| Page | What it answers |
|---|---|
| [Contributor guide](contributing/guide.md) | Working rules, code conventions, git, licence |
| [Building](contributing/build.md) | Toolchain, targets, the merged image, dependencies, patches |
| [Testing and debugging](contributing/testing-and-debugging.md) | Host tests, QEMU scripts, crash testing, traces, logs |
| [Benchmarks](contributing/benchmarks.md) | Method and results |
| [Releases](contributing/release.md) | Versions, the manifest, signing, the release procedure, updates (a plan) |
| [Website](contributing/website.md) | Public site, content, animation, downloads and GitHub Pages deployment |

### Notes

Dated development notes and research studies, kept for the reasoning behind a result.

| Note | Subject |
|---|---|
| [2026-09-08 — The stuttering pointer](notes/dev/2026-09-08-stuttering-pointer.md) | Four causes, found by measuring and by eye |
| [2026-09-09 — The PowerPC mouse](notes/dev/2026-09-09-powerpc-mouse.md) | The ROM's acceleration curve and where its setting lives |
| [Startup chime](notes/research/startup-chime.md) | Reading each Macintosh's chime from its own ROM |
| [Bottleneck study](notes/research/bottlenecks.md) | Where the 68k engine spends its time on a Pi 4 |
| [infinite-mac](notes/research/infinite-mac.md) | What the WebAssembly port teaches a bare-metal one |
| [System 6 in 24-bit mode](notes/research/system6-24bit.md) | System 6 in the 68k engine with the high byte ignored, chosen from the volume; the compacts in a third engine |
| [The Mac II ROM](notes/research/macii-rom.md) | Probe: Systems 1.0 to 6.0.8 in the 68k engine, from 3.0 on the Mac II ROM in colour, before it on the SE ROM; no sound |
| [Sound before Sound Manager 3](notes/research/sound-before-sm3.md) | Why nothing before 7.5 plays, and a probe that plays 4.1 to 6.0.8 on the Mac II ROM (ASC, VIA timer) and 1.0 to 6.0.8 on the SE ROM (sound buffer); the Quadra ROM's missing component |
| [68k JIT](notes/research/jit-68k.md) | Whether and how to enable a 68k→AArch64 JIT; `macemu-jit` measured at parity, our own translator taken instead |
| [pom68k](notes/research/pom68k.md) | Whether a low-level 68k emulator with an AArch64 JIT would beat Basilisk on a Pi |
| [Emu68](notes/research/emu68.md) | The 68k→AArch64 JIT built for AArch64, and what a JIT shaped like it would ask of Okapia |
| [PowerPC JIT](notes/research/jit-ppc.md) | The PowerPC→AArch64 translators that exist, why none can be taken, and the plan for one of our own |
| [The guest space](notes/research/guest-space.md) | The PowerPC engine's 4 GB mapped whole: no range check, no stub, no cascade in `vm.hpp`; the plan (2026-12-11) |
| [AppleTalk and SMB gateways](notes/research/appletalk-smb-gateways.md) | Existing projects bridging classic Macs to modern shares |
| [Mac OS 9.1 to 9.2.2](notes/research/macos9-nanokernel2.md) | Why the PowerPC engine stops at 9.0.4: SheepShaver keeps NanoKernel 1, 9.1 needs NanoKernel 2's interface; the 44 New World ROM files compared; Classic and Blue run 9.1+ with no MMU; a probe runs Apple's NanoKernel 2.21 and Trampoline without one, and 9.1 reaches the Finder on SheepShaver's video; every SheepShaver patch on that route inventoried; 9.1 usable (input, power, sound, startup disk), the JIT and a fast clock tried on that route |
| [Mac OS boot paths](notes/research/macos9-boot-paths.md) | Diagrams: how an Old World and a New World Mac reach their NanoKernel, how SheepShaver, Blue and DingusPPC do it, and the two routes to NanoKernel 2 (the New World one is patches 0049 to 0054) |
| [NanoKernel 2 switches](notes/research/nk2-switches-triage.md) | Patch 0034's 203 `PROBE_*` switches sorted (route, Trampoline protocol, knobs, diagnostics, experiments) and what became of each in patches 0049 to 0053; the old and new names |
| [NanoKernel 2 on the Pi](notes/research/nk2-on-pi.md) | The Trampoline stage moved into the engine's own process (patch 0050): one path on both hosts, what it touches and what puts it back, the state-hash test, QEMU results |
| [Okapia on a desktop](notes/research/desktop-host.md) | A macOS, Linux and Windows variant that opens a card folder: what is kept, the host interface, the test mode |
