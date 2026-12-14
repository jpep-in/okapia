<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
![Okapia logo: a compact Macintosh with an okapi's stripes](assets/logo/okapia.svg)

# Okapia

**Run classic Mac OS on an Apple silicon Mac or boot it directly on a Raspberry Pi 4.** Okapia combines
[Basilisk II and SheepShaver](https://github.com/kanjitalk755/macemu) in one macOS app and one bare-metal Pi kernel.
The Mac app offers crisp Retina scaling and prepares Pi SD cards. The Pi boots straight into classic Mac OS
without Linux or a host operating system, using [Circle](https://github.com/rsta2/circle).

[**Okapia website**](https://jpep-in.github.io/okapia/) ·
[Get started on Mac](https://jpep-in.github.io/okapia/start/mac/) ·
[Get started on Pi 4](https://jpep-in.github.io/okapia/start/pi/) ·
[Downloads](https://jpep-in.github.io/okapia/downloads/)

| Engine | Compatible systems |
|---|---|
| [68k · Basilisk II](docs/topics/engine-68k.md) | System 1 to 6 with the SE or Mac II ROM in 24-bit mode. System 7 through Mac OS 8.1 with the Quadra/Centris ROM. |
| [PowerPC · SheepShaver](docs/topics/engine-powerpc.md) | Mac OS 7.5.2 through 9.0.4 on the legacy route, plus Mac OS 9.0, 9.1 and 9.2.2 with a matching New World ROM and Apple’s NanoKernel 2. Emulates a G4 7400 with AltiVec. |

Bring a bootable disk image and a compatible Macintosh ROM. A New World startup disk can supply its own
**Mac OS ROM** from the System Folder. See the [ROM and System compatibility table](https://jpep-in.github.io/okapia/help/#which-systems).

## Get started

**On macOS**, create or open an **Okapia Workspace**, add your Macintosh files, then choose **Continue**.
**On Raspberry Pi 4**, prepare your SD card in the Mac app or install the Pi release files by hand.
[Mac guide](https://jpep-in.github.io/okapia/start/mac/) · [Pi guide](https://jpep-in.github.io/okapia/start/pi/)

Hold **Option** at startup to open the shared boot menu. On the Pi, use **Special → Shut Down** in Mac OS
before switching off the power.

## Current status

Both engines have reached the Finder on Apple silicon and Raspberry Pi 4. The Pi supports Wi-Fi and Ethernet.
System 7.5.5 and Mac OS 8.1, 8.6 and 9.2.2 completed Speedometer on a physical Pi 4 with and without JIT.
Under System 7.5.5, the Pi scored 4.7× a Quadra 650 in the CPU test with the interpreter and 28.1× with JIT.
The Pi now uses a second core for display composition. Early 24-bit ROMs still await physical Pi validation.

Apple silicon builds include the 68k-to-AArch64 translator, controlled by `jit`. Pi builds can opt in with
`OKAPIA_JIT_ARM64=1`. The PowerPC translator is optional on both hosts through `OKAPIA_JIT_PPC=1` and `jitppc`.
[Architecture](https://jpep-in.github.io/okapia/advanced/architecture/) ·
[Benchmarks](https://jpep-in.github.io/okapia/advanced/benchmarks/)

## Build from source

On an Apple silicon Mac with Homebrew and the Xcode command-line tools, initialise the dependencies and generate
the 68k opcode tables:

```bash
./scripts/install-tools.sh
git submodule update --init
./scripts/bootstrap.sh
./scripts/gen-cpu.sh
```

For macOS, build the app bundle at `build/desktop/Okapia.app`:

```bash
brew install pkgconf sdl3
./scripts/make-desktop-app.sh
```

For a Raspberry Pi 4, build the kernel and stage the card files in `rpi4-sd-contents/`:

```bash
brew install bash
./scripts/build-libs.sh pi4
. scripts/env.sh && "$MAKE" -C src/kernel
./scripts/make-pi-sd.sh
```

See [Build](docs/contributing/build.md) for target switching and
[Testing and debugging](docs/contributing/testing-and-debugging.md) for QEMU and host tests.

## Documentation

- [Documentation index](docs/README.md) and [preferences reference](docs/preferences.md)
- [Architecture](docs/project/architecture.md) and [roadmap](docs/project/roadmap.md)
- [Contributor guide](docs/contributing/guide.md) and [release procedure](docs/contributing/release.md)

AI agents should start with [`AGENTS.md`](AGENTS.md).

## Licence

Okapia is written by Jonathan Pepin and released under the [GPLv3 or later](LICENSE). Circle is GPLv3 (Rene Stange).
Basilisk II and SheepShaver are GPLv2-or-later (Christian Bauer, Marc Hellwig and contributors, carried on by
kanjitalk755). libhfs is GPLv2-or-later (Robert Leslie).

Okapia is an independent project with no affiliation with, endorsement by or sponsorship from Apple Inc.
Apple, Macintosh, Mac OS, Power Macintosh and Quadra are trademarks of Apple Inc., registered in the U.S. and
other countries.
