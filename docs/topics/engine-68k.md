<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# 68k engine

> Basilisk II on Circle: the CPU and FPU cores, the ROM and the model it announces, the core's build, and
> what it costs. Main files: `src/kernel/kernel.cpp`, `src/common/main_okapia.cpp`,
> `src/common/cpu_ticks_okapia.cpp`, `src/common/emul_op_hook_okapia.cpp`, `src/common/config.h`,
> `src/hosts/circle/compat/`, `src/common/fpu_selftest.h`, `src/hosts/circle/jit_arm64_circle.cpp`,
> `patches/macemu/0003`, `0005`–`0010`, `0012`–`0015`, `scripts/gen-cpu.sh`, `scripts/check-rom.py`.

## Using it

- **ROM and Systems**: Macintosh SE (`B2E362A8`, `romse`) for System 1 to 4.0, Macintosh II
  (`9779D2C4`, `romii`) for System 4.1 to 6.x, and Quadra/Centris 610, 650 or 800 (`F1ACAD13`, `rom`) for
  System 7.0 to Mac OS 8.1. The early ROMs use 24-bit addressing. Use `scripts/check-rom.py`
  to check size, version and checksum. The two early models require their exact 256 KB ROMs.
  See [the ROM selection rules](../notes/research/macii-rom.md#which-rom-for-which-system).
- **Model**: leave `modelidauto true` — Okapia reads the System on the startup volume and picks the model.
- **CPU and FPU**: `cpu 4` (68040) and `fpu true`. The Mac II ROM, for Systems 4.1 to 6.x, sets `CPUType` to 2
  and uses 68881 floating-point behaviour when enabled (`patches/macemu/0039`). It shares the 68040 instruction
  table in `uae_cpu_2021`. The ROM takes a later processor for a 68020 and Gestalt reads a 68040 `FSAVE` frame
  as no FPU at all.
- **Translator** (experimental): a kernel built with `OKAPIA_JIT_ARM64=1` and `jit true`, or the boot menu's *JIT*
  box. On a Pi 4 with System 7.5.5 the [December CPU test](../contributing/benchmarks.md#results)
  scored 36.95 with translation and 6.24 without (5.9×). Translation stays off in 24-bit mode.

## How it works

### CPU: `uae_cpu_2021`, interpreted

The core macemu builds on AArch64. `scripts/gen-cpu.sh` runs the two-stage generator: `table68k` → `build68k`
(built **for the host**) → `cpudefs.cpp` → `gencpu` (host) → `cpuemu.cpp` in eight parts, `cpustbl.cpp`,
`cpufunctbl.cpp`, `cputbl.h` — about 195,000 generated lines. Size budget measured: the interpreter ~310 KB
of text, the dispatch table 512 KB of data (65,536 pointers), the whole 68k core ~861 KB. Object files are
several times larger because Circle compiles with `-g`; `text`/`data` are what count.

Dispatch is a 524,288-byte table with a `blr`/`ret` per instruction; there are 1,551 distinct `op_xxxx`
handlers (205,904 bytes). Flags are generic (20 bytes in `regflags`).

**Exceptions** use C++ exceptions, upstream's default path. Circle builds with `-fno-exceptions`, so the core
adds `-fexceptions` per file. `EXCEPTIONS_VIA_LONGJMP` exists in the core but no upstream platform enables it,
so nothing tests it and nothing defines its macros — prefer the path upstream actually walks.

### Periodic seam

`cpu_do_check_ticks()` fires when `emulated_ticks` wraps. The quantum is recalibrated against the clock every
64 visits to hold 1 kHz (measured 209 to 1,076 visits per five seconds before, 999/s after). The seam drains
input ([Input](input.md)), and every five seconds watches the ARM clock, prints the `perfreport` counters and
flushes the log to the card.

### Memory

`DIRECT_ADDRESSING`: host = Mac address + `MEMBaseDiff`, set once in `MacMemoryAllocate()`. The globals
(`RAMBaseHost`, `ROMBaseHost`, `MEMBaseDiff`…) belong to `basilisk_glue.cpp`; the platform fills them and
never defines them. Mac RAM sits at Mac address 0 and the ROM at `0x10000000`. Hardware base addresses are
redirected to scratch memory by the ROM patches — **except the ASC's** (`rom_patches.cpp:1053`: "Fake
address only if this is not the ASC base"), so a guest write to the sound chip's address lands at its Mac
address plus `MEMBaseDiff` — on a 4 GB Pi 4, in the Pi's own RAM.

**24-bit mode** (`addressing24`, chosen from a System 6 volume under `modelidauto`, [Model ID](#model-id);
`patches/macemu/0034`-`0036`, built in unless `OKAPIA_ADDR24=0`): the
Mac sees 16 MB, RAM from 0 (8 MB at most), the ROM at `$800000`, the frame buffer in slot E's window at
`$E00000` (modes up to 1 MB), I/O from `$F00000`. Every accessor ANDs the guest address with `MEMAddrMask`
(`0x00ffffff`, all ones in 32-bit mode) before adding `MEMBaseDiff`, so every guest address, flags in its high
byte or not, lands in those 16 MB of the block. The block is claimed once at `ramsize` (16 MB at least) by
`MacMemoryAllocate()`, and laid out at every start by `MacMemoryLayout()` (`main_okapia.cpp`), called in
`CKernel::StartMacintosh()` after the System is read and before the ROM is loaded where the layout puts it: a
24-bit start zeroes the 16 MB outside its RAM and ROM, since a System 7 start before it may have left anything
there. 6.0.8 → 7.5.5 → 6.0.8 by restarts, in one session on the desktop, reached each Finder (2026-11-29). The translator stays off: it adds `MEMBaseDiff` to
an address as it stands. Cost of the mask, compiled in for both modes: 29 KB of image (3,299 KB against 3,270 KB on
QEMU) and +0.5 % on OkapiaBench 7.5.5 on the desktop (all 101 checks equal), not yet measured on a Pi. The ROM
patches make it a 24-bit start with no MMU (`MMU32bit` false, a
`_SwapMMUMode` that always answers 24-bit) — without that System 6's Finder stops on "Finder is older version"
([study](../notes/research/system6-24bit.md#the-finder-blocker-and-its-fix)).

**The SE and Mac II ROMs** (`patches/macemu/0037`-`0044`, [study](../notes/research/macii-rom.md)) run on the same
mask, for the Systems before 7.0: the SE's (`B2E362A8`) in the compacts' map (4 MB of RAM at most, the ROM at
`$400000`, the 512×342 screen at `MemTop - $5900`, `MacMemoryLayout (…, bCompact)`), the Mac II's (`9779D2C4`) in the
24-bit one, its video card in slot E and `_SwapMMUMode` switching the mask between `$00FFFFFF` and `$0FFFFFFF`, which
keeps the slot nibble for the Slot Manager's 32-bit reads: the block spans 256 MB for them (`MACII_SPACE`). The
layout follows the ROM's version word, read before it is loaded (`MacMemoryLayoutFor`). Which ROM a start takes is
the System's to say (`FirmwareRom68kFor`): the SE's before 4.1, the Mac II's to 6.x, `rom` from 7.0, each when the
card has it (`romse`, `romii`, or found in the card's root). Neither ROM reaches `EMUL_OP_RESET`: their starts pass
`EMUL_OP_WARMSTART`, which `emul_op_hook_okapia.cpp` counts the same way, and with no soft power the Shut Down ends
in traps the core reports (`ShutDownTrap`). Sound: the Mac II's Apple Sound Chip and the SE's sound buffer, modelled
(`asc.cpp`, `sound_compact.cpp`; [Sound](sound.md)).

### ROM

Basilisk accepts a ROM only if the big-endian word at offset 8 is `0x067C`, the 32-bit-clean marker required
by `DIRECT_ADDRESSING` (`rom_patches.cpp:838`), or, with the 24-bit mask, `0x0276` and `0x0178` (above; the Mac II
patcher takes `9779D2C4` alone, its offsets being that ROM's). The checksum is the leading long, the sum of every 16-bit
word from offset 4. `ROMSize` is only known once the ROM is loaded, which is why the boot menu measures the
file instead.

#### System 7.1 ROM checks on desktop

On 2026-12-08, Okapia at `be20471` on Apple silicon used the 68K interpreter and a fresh copy of the same
`boot71.img` for each of 24 ROMs. All 24 reported version `$067C` and matched their stored checksum. The
upstream `CheckROM()` checks the version word, and Okapia’s welcome page checks the checksum as well.
A 32-bit-clean ROM can still fail while applying patches or while booting. The Finder was checked from
screen captures after nine seconds. The ROMs still on a welcome or grey screen were run again for
up to 20 seconds on fresh copies.

| Result with the System 7.1 test disk | ROM checksums |
| --- | --- |
| Finder | `F1ACAD13`, `F1A6F343`, `EC904829`, `ECBBC41C`, `E33B2724`, `ECFA989B` |
| Finder system error 12 | `420DBFF3`, `3DC27823`, `4957EB49`, `368CADFE`, `4147DD77`, `350EACF0`, `36B7FB6C`, `35C28F5F` |
| Welcome screen | `ECD99DC0`, `0024D346`, `EDE66CBD`, `FF7439EE`, `015621D7`, `06684214`, `FDA22562`, `064DC91D` |
| Grey screen, before the Finder | `B6909089` |
| Host process exited before a screen capture | `3193670E` |

A follow-up on the same desktop build used fresh copies of System 7.5.3 and Mac OS 8.1. All six ROMs that
reached the System 7.1 Finder also reached the Finder on both of those disks. `F1ACAD13` remains the reference
ROM for the 68K engine.

### Model ID

**The machine's identity does not come from the ROM and must not be deduced from it.** `modelid` is written
into the loaded ROM's `productKind` (`rom_patches.cpp:1036`) as "Gestalt model ID minus 6", and Basilisk
disables the NuBus slots in the same `UniversalInfo`: the emulated machine is a synthetic one with a chosen
label.

| `modelid` | Announced | For |
|---|---|---|
| `5` | Mac IIci | System 6 and System 7.x before Mac OS 8.0 |
| `14` | Quadra 900 | Mac OS 8.x |

Verified on 2026-08-29: with `14`, System 7.1 with its System Enabler 040 stops on an empty "Welcome to
Macintosh" box (the enabler checks the machine); with `5` it reaches the Finder; 7.6 boots with either.
System 6 has a check of its own: `PTCH 0` refuses a colour machine above `13` (the LC) with `dsOldSystem`, "This
startup disk will not work on this Macintosh model" (2026-11-29, `modelid 14` against `13`,
[study](../notes/research/system6-24bit.md#why-the-quadra-rom-runs-system-6)).

`CKernel::MatchMachineToSystem()` (`kernel.cpp:203`) reads the startup volume's System version before
`InitAll()`, because `rom_patches.cpp` reads `modelid` while patching and `main.cpp` reads `addressing24`:
`HfsSystemVersion()` walks the catalogue to the System file of the blessed folder — **found by type and creator
(`zsys` or `ZSYS` / `MACS`) and its `boot` resources, never by name**, since a French System is called `Système`
and System 6's folder holds four `ZSYS` files, MultiFinder's `vers` saying 6.0.8 too — and decodes its `vers`
resource read-only. The boundary is 8.0 for the model; `addressing24` is true below 7
(`HfsSystemWants24Bit()`), and both are replaced at every start, so a restart into another System gets its own.
`modelidauto false` forces the file's values; a failed detection is logged and falls back to them.

### Performance work (Pi 4)

The first Pi 4 Speedometer run (2026-09-12) was far below expectations; seven changes were applied together
(2026-09-13), then a pc-relative fetch:

| Change | Where |
|---|---|
| ARM clock raised from the firmware's 600 MHz to its maximum (`CCPUThrottle`); throttling watched | `hal_circle.cpp` |
| libhfs's byte-by-byte `memcmp` removed from the link, which had replaced the optimised one everywhere | `src/kernel/Makefile` |
| newlib built with `-O2` (circle-stdlib's release flags omitted it) | `patches/circle-stdlib/0001` |
| Card formatted with 32 KB clusters | [Getting started](../getting-started.md) |
| Periodic serial reports behind `perfreport` (a polled PL011 character costs ~87 µs) | seams |
| Dead `fault_pc` store removed (`M68K_NO_FAULT_PC`), `SPCFLAGS` set and cleared without a lock | `patches/macemu/0009` |
| Instruction fetch through `regs.pc_p`, as `uae_cpu` did, instead of recomputing the PC | `patches/macemu/0010` |

Result (Speedometer 4, Pi 4, before → after the first seven): CPU 2.25 → 6.84, benchmark average 2.38 → 7.15,
FPU 1.12 → 2.98, colour 1.92 → 5.58 — 5.2× a Quadra 650 on CPU. See [Benchmarks](../contributing/benchmarks.md)
and the [bottleneck study](../notes/research/bottlenecks.md) for the remaining ranks.

### FPU: the 68881 in 80-bit softfloat

See [Decisions](../project/decisions.md#fpu-the-68881-in-80-bit-softfloat). `fpu_softfloat.cpp`
(`patches/macemu/0014`) is upstream's `fpu_mpfr.cpp` with MPFR replaced by the 68K softfloat of WinUAE and
Previous (`0013`, `uae_cpu_2021/fpu/softfloat/`, provenance in its `README`):

- **The register is the 68881's own value**: sign, 15-bit exponent, 64-bit significand with its integer bit,
  laid out as softfloat's `floatx80` (`fpu/types.h`).
- **Every result is rounded as FPCR says** (mode and precision), and softfloat's flags become the exception
  byte, the accrued byte following. The 68040's `FS…`/`FD…` forms round to single or double regardless.
- **The transcendentals are the 68040 FPSP's algorithms**, the ones a Quadra runs from its ROM; packed decimal
  goes through softfloat's conversions; `FMOVECR` returns the constant ROM as a 68881 does, its two truncated
  entries included.
- **Only 64-bit integers**: no `long double`, no host floating-point state, no allocation. The same bits on
  every host — the digest below is identical on Apple silicon (Clang) and AArch64 (GCC).
- **A fast path for the common case** (`fpu/softfloat_fast.h`, inside softfloat's `floatx80_add`, `_sub` and
  `_mul`): two normal values at extended precision rounded to nearest, in one 128-bit integer, softfloat's
  result bit for bit — the FPSP's transcendentals run that way inside and gain too; and softfloat's
  `mul64To128()` as `mul` + `umulh`. Around it, FPCR's mode is read only when it changes and an instruction
  that raises nothing or only `INEX2` skips the general exception logic.
- **Unnormal operands are normalised first**, as the 6888x does in hardware and the FPSP in software.
- **Not done**: exceptions enabled in FPCR are recorded, not taken (as in `fpu_mpfr.cpp`); `FMOVECR`'s
  undefined offsets read zero.

`OKAPIA_FPU=ieee` builds the binary128 core of `patches/macemu/0008` instead, to compare against; the
`macemu-jit` route (`OKAPIA_JIT=1`) has only that one. Under `OKAPIA_TRACE`, `kernel.cpp` runs
`src/common/fpu_selftest.h` before the Macintosh starts: sixteen answers computed independently, then the
digest of 60,000 operations over every mode and precision, compared with the constant `tests/host/check_fpu`
pins on the development machine, and the fast paths against softfloat over 600,000 operations. On the host,
`tests/host/check_fpu_core` runs `fpu_softfloat.cpp` itself on a million random instructions and pins the hash
of the FPU state. `trace_fpu_circle.cpp` counts and times the instructions.

### The translator (`OKAPIA_JIT_ARM64=1`, experimental)

`patches/macemu/0012` adds a 68k to AArch64 translator beside the interpreter, in `uae_cpu_2021/jit_arm64/`.
It is compiled with `make -C src/kernel OKAPIA_JIT_ARM64=1` (after `okapia-clean`) and used when the card says
`jit true`; the interpreter, its tables and the softfloat FPU are the ones described above, and are what runs
every instruction the translator does not know.

- **Registers**: D0–D7 in `w19`–`w26`, A0–A7 in `w8`–`w15`, for as long as translated code runs. Condition
  codes are the host's NZCV; X is in `w17`.
- **Blocks** branch to each other directly; returns and indirect jumps go through a table of 65,536 entries.
  Every backward transfer spends a budget kept in `w16`, so the execution loop is reached every few thousand
  of them: that is where interrupts are seen and where `jit_arm64_host_poll()` calls the seam by the clock.
- **A-line traps** are the 68040's exception written out in the block, in supervisor state with no trace.
- **FPU instructions** (with the softfloat FPU) are calls into the FPU core from inside the block
  (`fpu/fpu_jit.h`), through `call_thunk`, which keeps A0–A7, the budget, X and the flags: the translator decodes
  the instruction, computes the effective address and passes the source fetched or addressed; `FADD`, `FSUB`,
  `FMUL`, `FMOVE` and `FMOVE.D` out take direct paths when FPCR is zero. `FBcc`, `FDBcc` and `FScc` test FPSR's
  condition codes in the block against a mask the core computes at translation time, and branch like `Bcc`.
  `FMOVEM` and the moves of `FPCR`, `FPSR` and `FPIAR` are calls too, and an immediate operand is read where it
  lies in the instruction stream; only `FTRAPcc`, `FSAVE` and `FRESTORE` stay the interpreter's. A trace build
  (`JIT_ARM64_REPORT_DECLINES`) prints each F-line form left to the interpreter, once, as `jit: declined`.
- **What it does not know leaves the block**: the instruction is run by the interpreter's handler, called from
  translated code, and the block ends there. An emulator opcode is one of those, so every `EmulOp` is a
  journey: the sixteen registers and the flags written out, the handler, everything read back, and a jump
  through the return table. `MOVE CCR,<ea>` and `MOVE <ea>,CCR` are translated for that reason alone — the
  QuickDraw trampolines (now on `wip-quickdraw`) opened and closed with them, and each call used to make that
  journey three times.
- **Coherence**: a `CPUSHA`, or a `FlushCodeCache()` over translated code, raises an epoch. A block of an
  older epoch leaves at its first instruction and is compared, byte for byte, with its source before it runs
  again; nothing is rewritten in translated code for that, and no checksum stands in for the comparison.
- **Circle's side** is `jit_arm64_circle.cpp`: 16 MB of heap made executable once, claimed after the Mac RAM
  block, and the 1 kHz seam. The block is `ExecMemArena()` (`execmem_circle.cpp`), which the PowerPC translator
  takes too after an engine switch (2026-11-28).

It was developed and tested in upstream Basilisk II on macOS (Apple silicon), where it boots System 7.5.5 and
runs a benchmark of twenty tests in a tenth of the interpreter's time, with identical results.

On Circle (2026-11-15): the kernel builds for QEMU (3,406 KB) and for the Pi 4 (3,455 KB). Under QEMU, System
7.5.5 reaches the Finder with `jit true` in 14 s, the screen is the interpreter's, and
`OKAPIA_EXTRA_PREFS='jit true' ./scripts/run-test.sh 40` gives its usual verdict (killed, scavenged, clean).
On a Pi 4 (2026-11-15 and 16, System 7.6.1, sessions ended with Shut Down), Speedometer 4 gives 5.4× the
interpreter on CPU, 10 to 16× on the integer tests, 7× on Graf, and the Mac's tick count stays within 0.2 % of the
clock; with the FPU instructions translated, the FPU average goes from 3.81 to 6.26
([Benchmarks](../contributing/benchmarks.md#raspberry-pi-4-with-the-68k-translator-2026-11-15)).

With the translator the `k opcodes` figure of the five-second line is not a speed: the seam is reached by the
clock, so it counts visits times a quantum (about 500 k/s whatever the Macintosh does).

### Build glue

- A hand-written **`config.h`** replaces autoconf's: it **declares and never includes** — pulled in ahead of
  everything, an `#include <arpa/inet.h>` there broke the include order of 39 core files.
- An Okapia **`sysdeps.h`** like every upstream platform's; `-std=gnu++17`, not `c++17` (which defines
  `__STRICT_ANSI__` and hides `strdup` in newlib).
- `src/hosts/circle/compat/`: `utime` (through `f_utime`), `<sys/ioctl.h>` and resolver stubs for `ether.cpp`'s UDP
  tunnel, a path Okapia never takes but which is chosen at run time and must compile. Stubs log their call.
- `okapia_circle.h` defines `ASSERT_STATIC` then includes Circle: `circle/types.h` expects it from Circle's
  `assert.h`, and newlib's wins the include search. `circle/new.h` conflicts with `<new>`; allocate raw blocks
  with `CMemorySystem::HeapAllocate`.

## Status

- [x] Core compiled and linked against circle-stdlib, generated tables for AArch64 (2026-08-26)
- [x] ROM loaded and checked, patches applied, 68040 running (2026-08-26)
- [x] Finder reached under QEMU (2026-08-26) and on a Pi 4 (2026-09-12)
- [x] `modelid` from the installed System (2026-08-29)
- [x] FPU in binary128 with a self-test (2026-09-08)
- [x] FPU replaced by the 68881 in 80-bit softfloat; same bits on the Mac and under QEMU, System 7.5.5 to the
      Finder (2026-11-15)
- [x] The softfloat FPU on a Pi 4: Speedometer's FPU tests (2026-11-16, see the development notes)
- [ ] The fast paths on a Pi 4: the traced boot's lines, Speedometer's FPU tests, and the time per operation
      from `trace_fpu_circle.cpp`
- [x] FPU instructions in the translator: the core called from inside the block (T1), `FBcc`, `FDBcc`, `FScc`
      translated (T2), direct paths for the common operations (T3); OkapiaBench's FPU tests 1.75 times as fast on the
      M4, same checks as the interpreter (2026-11-16)
- [x] The same on a Pi 4: Speedometer's FPU average 6.26 against 3.81 with binary128, FFT and Matrix doubled
      ([Benchmarks](../contributing/benchmarks.md#raspberry-pi-4-the-fpu-translated-2026-11-16), 2026-11-16)
- [x] On a Pi 4, the trace build's self-test: the same bits as the Mac (2026-11-16)
- [x] `FMOVEM` and the control registers translated, and declined F-line instructions no longer marked by their
      opcode word (2026-11-16): on the Pi, the trace had shown ~270,000 `FDIV`, `FSUB`, `FMOVE.D` a second run by the
      interpreter after an `FMOVEM` sharing their opcode word
- [x] Immediate FPU operands translated; on the Pi, Speedometer with that (2026-11-16): FFT 4.64, Matrix 5.87,
      FPU K'Whet 8.1 then 10.7, and no FPU instruction left to the interpreter after the boot; `jit: declined` names
      only `CPUSHA`, `FSAVE`, `FRESTORE` and `FE05`
- [ ] `trace_fpu_circle.cpp` to time the translator's calls (`fpu_jit_*`), which it does not see; code generated
      inline for `FADD` and `FMUL` only if that profile says the call is what costs
- [ ] The first pass of a Speedometer test under the translator: K'Whet 85 then 97, a deficit no longer the FPU's
- [x] Seam recalibrated to 1 kHz (2026-09-08)
- [x] Bottleneck ranks 1–7 and the `pc_p` fetch (2026-09-13)
- [ ] Log the initial PC and SP at 68040 initialisation
- [ ] Remaining bottleneck ranks: FatFs fast seek, PMU counters, AArch64 host flags from `macemu-jit`, S1,
      tail-call dispatch — see the [study](../notes/research/bottlenecks.md)
- [ ] Understand the System 7.1 crash with odd sound from the jack (2026-09-14): a stray guest write through
      the unredirected ASC address is the leading hypothesis, unconfirmed
- [x] System 6 in 24-bit mode in this engine, same ROM (2026-11-29): `addressing24`, the mask and the 24-bit
      start with no MMU; 6.0.8 to the Finder on the desktop and under QEMU
- [x] System 6 chosen from the volume (2026-11-29): `zsys|ZSYS` + `boot` + `vers`, `addressing24` and the
      memory layout set at every start; the boot menu says "24-bit"; 6.0.8 with no setting to the Finder on the
      desktop and under QEMU, and 6 → 7 → 6 by restarts on the desktop
- [ ] Evaluate host page aliases to reduce masking costs ([study](../notes/research/system6-24bit.md#plan)).
- [x] The SE and Mac II ROMs for Systems 1.0 to 6.x, chosen from the volume as `modelid` is, with their sound,
      Restart and Shut Down on desktop (2026-11-30). The [Mac II tests](../notes/research/macii-rom.md#where-it-stands)
      also reached the Finder on 3.3 and 6.0.8 under QEMU.
- [ ] Validate the early ROMs on a physical Pi 4
- [ ] 68k JIT of `macemu-jit` — experimental behind `OKAPIA_JIT=1`; boots System 7.1 under QEMU, at best parity
      with the interpreter on a Pi 4. Superseded by the translator below, kept for reference
      ([study](../notes/research/jit-68k.md#first-boot-2026-11-14))
- [x] 68k translator (`OKAPIA_JIT_ARM64=1`, `patches/macemu/0012`): boots System 7.5.5 under QEMU and passes
      `run-test.sh` with `jit true` (2026-11-15)
- [x] The code buffer bounded instruction by instruction: a block of sixty-four `MOVEM.W` near the end of the
      buffer could be written past it (found in review, 2026-11-26); OkapiaBench identical with a 128 KB buffer
- [x] The translator on a Pi 4: System 7.6.1, Speedometer and OkapiaBench timed, sessions ended with Shut Down, the
      tick count within 0.2 % of the clock (2026-11-15)
- [ ] The translator, before it can be the default ([Decisions](../project/decisions.md#no-jit-by-default-two-experimental-ones)):
      System 7.1, five restarts in a row, `run-test.sh` on the Pi's card, then the allocations it makes while the
      Macintosh runs

## Pitfalls

- **The translator allocates while the Macintosh runs** (`malloc` per block for its copy of the source,
  `std::unordered_map` and `std::vector` for its bookkeeping). That breaks the resource rule of `AGENTS.md`
  and is owed before it can be anything but an experiment: preallocated arenas, reset when everything is
  forgotten.
- **A translator makes 68040-clean code a requirement.** Code modified without a cache flush runs stale until
  the next one, as it would on a real 68040 with a larger cache than any ever built. The interpreter forgives
  it; `jit true` does not.
- **Leaving translated code is the unit of cost under the translator**, and QEMU overstates it: every indirect
  branch leaves TCG's chained code. On the QuickDraw hooks (`wip-quickdraw`), a call the host declined cost 1.3 µs
  under QEMU with three journeys, 0.5 µs with one, and a hook declined 21.8 million times in one OkapiaBench turned
  126 ticks of lines into 1,063. A call into the host has to save more than the guest's own loop costs, which is
  why native stand-ins for guest code pay less once that code is translated
  ([Decisions](../project/decisions.md#quickdraw-acceleration-set-aside)).
- **A fault that moves with timing is not yet a fault of the translator.** One drawing check of OkapiaBench
  differed by nine pixels between two configurations, stably, and only with `jit true`. A long run of
  suspicion went to the carry shortcut between blocks; the cause was the Font Manager failing to reallocate a
  scaled Chicago strike in a full system heap and drawing from the 12 point one. Trace the guest (which
  string, which strike handle) before bisecting the translator. Two test modes came out of the hunt and stay:
  `B2_JIT_POISON` enters every block said to ignore incoming flags with those flags inverted, `B2_JIT_IRQ=n`
  raises an interrupt every n returns to the loop (hosted builds; see `jit-test/README.md` upstream).

- **`uae_cpu_2021`, not `uae_cpu`**: the latter is not what macemu builds on AArch64.
- **`gencpu` and `gencomp` are built for the host** and run during the build.
- **A Macintosh boot proves nothing about the FPU.** System 7.1 reaches the Finder in four FPU instructions,
  which is how upstream's binary128 case sat broken for twenty years with 1.0 coming back as 1.5.
- **The interpreter's chaining of declined opcodes must not key F-line instructions by their opcode word.** After
  an instruction the translator declines, the interpreter goes on with the next ones whose opcode word was declined
  before (`opcode_declined`); an FPU instruction's opcode word only says its effective address, so an `FMOVEM
  d16(A6)` declined once took every `FSUB.D d16(A6)` after it into the interpreter. Seen on the Pi 4 by the trace
  build: ~270,000 interpreted FPU instructions a second during Speedometer, with the translator on.
- **More bits than a 68881 is not more exact.** The binary128 core kept 113 bits and so gave answers a 68881
  never gives, ignored FPCR's mode and precision, and raised no exception but in `FSCALE`. Reading it for the
  softfloat change found four more defects: `isnan()`/`isinf()` took the `double` branch under
  `USE_QUAD_DOUBLE` (`mathlib.h:363`, `:423`), so every operation called `__trunctfdf2` four or five times and
  any finite value past 1.8e308 counted as infinite; `FINT`, `FINTRZ`, `FMOD`, `FREM` and `FMOVE` to an integer
  went through `(int)x` and `(int)(x + 0.5)` (`mathlib.h:1223-1232`), wrong past 2^31, for negatives and for
  ties; `FMOVE.X` out truncated; and by reading, `FMOVE.D` set a fraction bit worth 2^-49
  (`extract_double()`). The known answers in `fpu_selftest.h` are those cases.
- **softfloat must never see an unnormal.** It reads one as an invalid encoding, and its FPSP algorithms do not
  expect one: `FSIN` of an unnormal near 2^3919, loaded with `FMOVE.X`, never returned — a guest could hang the
  emulator. Found by `check_fpu_core`'s random stream on its first run; `normalized()` in `fpu_softfloat.cpp`.
- **An overflow raises OVFL, not OVFL and INEX2.** Motorola's accrued rule ORs `OVFL` into `INEX` for that
  reason; a test written from IEEE 754 expects both and is wrong.
- **`quit_program` stays set** after the interpreter leaves; see
  [Startup and shutdown](startup-and-shutdown.md).
- **`DEPTH` is compiled into `libcircle.a`**, so `-DDEPTH=8` in an application Makefile does nothing.
- **Objects in `src/kernel/emu-<engine>/` do not depend on the Makefile.** After changing a flag or a `#define`,
  `make okapia-clean`: stale objects compiled while Basilisk's `D(bug())` tracing was on flooded the serial
  port and cost 4.8× guest speed. `strings kernel8.img | grep 'EmulOp %04x'` tells in a second whether debug
  tracing is linked in.
- **A stray guest address is not a fault here.** With `DIRECT_ADDRESSING` there is no guard in production;
  `DIRECT_ADDRESSING_GUARD` (`patches/macemu/0007`, trace builds) counts accesses beyond the block and names
  the first one and the first far one. The Mac's frame buffer lives past the block, so the first stray is
  usually a pixel.

## Development notes

- **2026-08-26** — Compile probe: 24 of 28 core files unchanged. Link probe: 163 undefined symbols, 87 from the
  libraries, 76 to write; `extfs_unix.cpp` and `sys_unix.cpp` then covered 39 of them unchanged. Kernel 1.76 MB.
- **2026-08-26** — The Happy Mac froze with only `EmulOp 7129` (IRQ) running: the 60 Hz tick was not yet wired.
  `-display none` changed guest behaviour at the time (question-mark floppy headless, Happy Mac windowed).
- **2026-08-29** — `modelid 14` stops System 7.1 at an empty Welcome box; the model follows the System.
- **2026-09-08** — `fpu_uae` replaced by binary128 after 1.0 came back as 1.5 in upstream's disabled path.
- **2026-11-15** — With the translator, FPU 1.3× against 5.4× on CPU. Binary128 replaced by the 68K softfloat
  (patches `0013`–`0015`): the same digest on an Apple M4 and under QEMU's AArch64, clean under UBSan and ASan.
  On the M4, add 8.8 ns, mul 7.2, div 19.5, sqrt 17.8, sin 208, etox 160. Kernel 3,408 KB (the core 12 KB,
  the softfloat 68 KB).
- **2026-11-16** — Speedometer 4 on the Pi 4 with the translator, softfloat against binary128 (one run each):
  FPU average 3.79 against 3.81, but K'Whet +20% (6.09; the FPSP's transcendentals beat newlib's `long double`
  ones) and FFT −15% (2.29), Matrix −18% (3.00): softfloat's add and multiply, written for 32-bit hosts, lost
  to libgcc. Fast path for `FADD`/`FSUB`/`FMUL` and a 128-bit `mul64To128()` added: on the M4 a multiplication
  2.2 ns against 8.3; 179 million operations compared with softfloat, none differing; the same under QEMU's
  AArch64. Not yet measured on the Pi. The iMac G3 the owner compared with (FPU 27.74) runs Speedometer's
  PowerPC code on a hardware double FPU.
- **2026-11-16** — The fast path moved inside softfloat, the core's per-instruction work trimmed, unnormals
  normalised (the `FSIN` hang). On the M4, softfloat alone: mul 2.5 ns (8.3 before both changes), div 7.3
  (19.5), sin 104 (208); through `fpuop_arithmetic`: `FMOVE` 4.8 ns (8.7), `FTST` 4.6 (6.4), `FADD` 8.4, `FMUL`
  7.2, `FSIN` 118. A sine is some thirty FPSP additions and multiplications; staying the Quadra's bits keeps
  it there. The traced kernel under QEMU: same digest, fast paths identical, Finder.
- **2026-11-15** — The translator (`0012`) on a Pi 4: Speedometer CPU 35.01 against 6.53 interpreted, Dhry 15.9×,
  Towers 12.6×; FPU 1.3× only, which set off the softfloat work above.
- **2026-11-16** — On the Pi, after `FMOVEM` was translated, the first pass of K'Whet fell to 2.4 (10.2 after): the
  trace showed ~250,000 `FDIV`, `FSUB`, `FMOVE.D` a second sent to the interpreter, each ending its block. Declined
  F-line forms are no longer chained by opcode word, and immediates are translated: first pass 8.1, then 10.7.
- **2026-09-13** — Pi 4 performance: frequency, libraries and loop taxes before any architectural work; see the
  bottleneck study.

## References

- `BasiliskII/src/rom_patches.cpp:838`, `:1036`, `:1053`, `:1069`; `uae_cpu_2021/newcpu.h:281`, `:329-333`;
  `uae_cpu_2021/fpu/types.h:67`; `Unix/configure.ac:1651`, `:1660`, `:1691`, `:1881-1885`
- [Bottleneck study](../notes/research/bottlenecks.md), [68k JIT study](../notes/research/jit-68k.md),
  [System 6 study](../notes/research/system6-24bit.md)
