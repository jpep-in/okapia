<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Known issues to confirm

Defects seen once and not fixed, each still to be tried again: some may be gone since. The topic page linked from
each row holds the evidence and stays the source of truth; this page is the list to go through, by platform.

**Desktop** is the macOS application, **Pi** the Circle kernel on a board (or under QEMU, said so). An issue
confirmed gone is removed here and checked in its topic's *Status*, with the date of the trial.

| Issue | Where | Seen | Details |
|---|---|---|---|
| System 7.1 crashed with odd sound from the jack, then restarted to the boot menu | Pi 4 | 2026-09-14 | [Sound](../topics/sound.md#status), [68k engine](../topics/engine-68k.md#status) |
| A 68k restart from System 7.6.1 to 7.1.2, chosen in the boot menu, froze in the ROM | Pi 4 | 2026-11-11 | [Startup and shutdown](../topics/startup-and-shutdown.md#status) |
| Wi-Fi drops 3 to 4 s after joining while the Macintosh starts, then rejoins within 8 s | Pi 4 | 2026-11-11 | [Network](../topics/network.md#pitfalls) |
| Under the 68k translator, Speedometer's first pass is slower than the next ones (K'Whet 85 then 97), no longer for the FPU's sake | Pi (QEMU) | 2026-11-16 | [Benchmarks](../contributing/benchmarks.md), [68k engine](../topics/engine-68k.md#status) |
| Mac OS 9 on the NanoKernel 2 route stops on a black screen after "Into the 68K fire" with a 750 (G3); Okapia presents a 7400 to that route meanwhile | Both | 2026-12-20 | [PowerPC engine](../topics/engine-powerpc.md#status) |
| The host test `check_addressing24` crashes (segmentation fault) before its checks, with or without the day's changes | Desktop (host tests) | 2026-12-20 | [Testing and debugging](../contributing/testing-and-debugging.md) |
| `fsck_hfs` crashes (`Trace/BPT trap`) inside `scripts/run-test.sh`, which still prints "fsck says ok"; the verdict then rests on the volume's clean flag and the repair | Desktop (host tools) | 2026-12-20 | [Storage](../topics/storage.md) |
| The System 2.0 test volume asks for minor repairs at every start, repaired or not, shut down cleanly or not; likely the image's own | Both (SE ROM) | 2026-12-20 | [Early Systems](../notes/research/macii-rom.md#what-the-probe-found-in-the-engine) |

## Limits, not defects

Known and accepted until the work is done; listed so that they are not reported again.

| Limit | Where | Details |
|---|---|---|
| The PowerPC engine cannot be entered a second time in place: a different startup resets the board | Pi | [Startup and shutdown](../topics/startup-and-shutdown.md#status) |
| Systems 1.x and 2.x do not run on the Mac II ROM (the SE ROM runs them) | Both | [Early Systems](../notes/research/macii-rom.md#not-done) |
| MFS volumes are not listed in the boot menu | Both | [Early Systems](../notes/research/macii-rom.md#not-done) |
