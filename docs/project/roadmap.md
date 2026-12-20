<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Roadmap

> Updated 2026-12-14. See each topic’s **Status** section for individual checks and dates.

[Okapia is live on GitHub Pages](https://jpep-in.github.io/okapia/). A physical Raspberry Pi 4 completed
[Speedometer](../contributing/benchmarks.md#results) with both engines, interpreted and translated.
The Pi still defaults to the interpreter. The benchmarks cover four Systems and do not establish full
hardware compatibility across the [supported range](../using/help.md#which-systems).

## Milestones

| | Milestone | State |
|---|---|---|
| M0 | Complete local workstation, repository that builds | **done** (2026-08-25) |
| M1 | Circle under QEMU: frame buffer, input, SD, GDB | **done** (2026-08-26) |
| M2 | The same binary on real hardware | **done** on a Pi 4 (2026-09-12); Pi 3 and Pi 5 not tried |
| M3 | ROM loaded, 68040 running | **done** (2026-08-26) |
| M4 | Mac disk visible | **done** (2026-08-26) |
| M5 | First Mac pixels | **done** (2026-08-26) |
| M6 | **Usable Finder, under QEMU and on hardware** | **done** (QEMU 2026-08-26, Pi 4 2026-09-12) |
| M7 | Shared folder working | **done** (2026-08-29) |
| M8 | Clock, PRAM, clean shutdown | **done** (2026-08-29; shutdown display blanking 2026-09-14) |
| M9 | Reference measurements | [December comparisons](../using/benchmarks.md) against the Quadra 650 and iMac G3 on M4 and Pi 4 |
| M10 | Optimised video, no tearing | Display compositor on core 1 on Pi and a separate thread on Mac. Vertical sync and double buffering remain open |
| M11 | Network and sound | sound **done** (2026-09-14); network by Wi-Fi working on the Pi 4, Mamba at about 140 KB/s (2026-11-11); cable not yet tried on a Pi |
| M12 | Macintosh sequence: startup chime | **done** (2026-09-14); Happy Mac and Sad Mac out of scope (2026-09-17) |
| M13 | Okapia firmware: configuration with the mouse, no text file | **done** (2026-09-09) |
| M14 | Guest provisioning: usable without a prepared guest disk | catalogue and automatic guest provisioning not started; desktop workspace/card preparation is implemented separately |
| M15 | Pi appliance polish and full hardware validation | open; direct boot without a host OS already works |
| — | Early Macintosh systems | SE and Mac II ROMs in the existing 24-bit interpreter path. Physical Pi tests remain open |
| — | PowerPC and NanoKernel 2 | G4 with AltiVec. Retail 8.5 through 9.2.2 installers tested on desktop. Mac OS 9.2.2 benchmarked on Pi 4 |
| — | 68K and PowerPC translation | Optional Pi builds. Speedometer CPU gains over the corresponding Pi interpreter range from 5.9× on 7.5.5 to 11.6× on 9.2.2 |
| — | Desktop host: the same menu and both Macintosh engines on macOS | **implemented** (2026-11-21–24); guest audio/network and manual restart validation remain open ([Desktop](../topics/desktop.md#status)) |
| — | Integrated card installer and release announcements | **implemented**, folder tests pass; real-card preparation, macOS signing, first public release and app self-replacement remain open ([Releases](../contributing/release.md)) |
| — | User-facing website on GitHub Pages | [Published](../contributing/website.md#status). French translation remains open |

## By topic

| Topic | Next checks |
|---|---|
| [Startup and shutdown](../topics/startup-and-shutdown.md) | The 7.6.1 → 7.1.2 restart freeze; appliance start |
| [Boot menu](../topics/boot-menu.md) | Open the menu with the reason when the Macintosh cannot start; repair dialog |
| [68k engine](../topics/engine-68k.md) | The translator's remaining safety checks (System 7.1, five restarts, `run-test.sh` on the Pi); the System 7.1 crash |
| [PowerPC engine](../topics/engine-powerpc.md) | Validate NanoKernel 2 sound, restarts and input on Pi hardware |
| [Display](../topics/display.md) | Vertical sync and double buffering |
| [Sound](../topics/sound.md) | Understand the System 7.1 crash; hear the Quadra and IIci chimes on a Pi |
| [Input](../topics/input.md) | `mousedpi` measured for a real mouse on the Pi 4 |
| [Storage](../topics/storage.md) | Test full cards, write failures and removal. Investigate the lower Speedometer Disk rating with fast seek |
| [Shared folder](../topics/shared-folder.md) | A hint when the System needs the FSM 1.2 extension |
| [Clock and PRAM](../topics/clock-and-pram.md) | RTC; NTP by cable; validate clock setting from the guest control panel |
| [Network](../topics/network.md) | Why Wi-Fi drops while the Mac starts; DHCP by cable; a group rekey |
| [Build](../contributing/build.md) | Continuous integration without Apple ROMs |
| [Testing and debugging](../contributing/testing-and-debugging.md) | Automated boot checks in CI |
| [Benchmarks](../contributing/benchmarks.md) | Five-run campaigns and OkapiaBench 2 coverage of both Pi engines with and without translation |
| [Desktop](../topics/desktop.md) | Validate guest sound, networking, restarts and power-loss behaviour. Test the Linux build |

## Distribution

One application serves desktop users and prepares Pi cards; the installer is not a separate download in the new
user path. R1, R2, R4 and R5 are implemented; R3 (signing/notarisation), R6 (app replacement) and R7 (emulator CI)
remain open. The active GitHub Pages workflow builds and deploys the website independently of application
releases. Details live in [Releases](../contributing/release.md) and [Website](../contributing/website.md).

## Known defects

Found and not yet fixed — each is tracked in its topic; [Known issues](known-issues.md) lists them all, by
platform and date, to be tried again:

- **System 7.1: one crash with odd sound from the jack** ([Sound](../topics/sound.md),
  [68k engine](../topics/engine-68k.md)); System 7.0 and 7.1 have no sound without the Sound Manager 3
  extension.
- **A restart from System 7.6.1 to 7.1.2 froze in the ROM** ([Startup and shutdown](../topics/startup-and-shutdown.md)).

## Proposals under consideration

- Sound output chosen automatically from the display's EDID.
- `NO_CALIBRATE_DELAY` to save about 0.66 s at power-on (Circle calibrates its delay loop at boot).
- Keep the early boot and chime lines readable after a restart when the log wraps.
- Host page aliases to reduce 24-bit masking overhead ([study](../notes/research/system6-24bit.md)).
- Move the emulation loop off core 0. The compositor already runs on core 1 ([Architecture](architecture.md#multicore)).

## Out of scope unless measurements demand it

NVMe, a Happy Mac or Sad Mac drawn by Okapia (the ROM already draws
its own; a Sad Mac would mean simulating a hardware failure), Mini vMac for System 1 to 7.5, a CRT mode. Later candidates:
A shared clipboard, a ready-to-flash SD image and full Pi 5 support.
QuickDraw acceleration is set aside on `wip-quickdraw` ([Decisions](decisions.md#quickdraw-acceleration-set-aside)).
