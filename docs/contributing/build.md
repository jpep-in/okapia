<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Build

> Building the desktop application, Pi/QEMU kernels and public website: tools, dependencies, targets and the patches
> Okapia applies to its upstreams. Main files: `scripts/install-tools.sh`, `scripts/bootstrap.sh`,
> `scripts/build-libs.sh`, `scripts/lib-stamp.sh`, `scripts/target.sh`, `scripts/env.sh`, `scripts/apply-patches.sh`,
> `scripts/check-patch-series.sh`, `src/kernel/Makefile`.

## Using it

### Desktop application (macOS)

Prepare the pinned submodules and patches with `scripts/bootstrap.sh`. The desktop build needs Xcode Command Line
Tools, `make`, `pkg-config`, SDL3 and libcurl; the Makefile gets SDL3 flags from `pkg-config` and links `-lcurl`
(`src/hosts/desktop/Makefile:41-42,212`). `install-tools.sh` sets up the Pi cross-build tools; it does not install SDL3.

```bash
./scripts/gen-cpu.sh
make -C src/hosts/desktop
./scripts/make-desktop-app.sh
```

The results are `build/desktop/okapia` and `build/desktop/Okapia.app`, with both engines. The bundle includes SDL3
and is currently signed ad hoc (`scripts/make-desktop-app.sh:85-88`); Developer ID signing and notarisation are
still [release work](release.md#signing-and-notarisation-macos). No Circle library build is needed for desktop.
See [Desktop](../topics/desktop.md) for compiler/SDK details, the workspace, runtime settings and headless tests.

### Pi and QEMU kernels

```bash
./scripts/install-tools.sh      # Homebrew packages and the ARM toolchain
./scripts/bootstrap.sh          # submodules, pinned, and the patches
./scripts/build-libs.sh qemu    # or pi4 (pi3, pi5): circle-stdlib for one board
. scripts/env.sh && $MAKE -C src/kernel
```

The result is `src/kernel/kernel8.img`, carrying both Macintosh. Its size depends on the options; the merge prints
it, with its `.bss`, against Circle's reservation (`IMG kernel8.img 3282 KB, 3897 KB with .bss, 16384 KB reserved`).
Then:

- **QEMU**: `./scripts/make-sd-image.sh` and `./scripts/run-live.sh` — see
  [Testing and debugging](testing-and-debugging.md).
- **A Pi 4**: `./scripts/build-libs.sh pi4`, build, then `./scripts/make-pi-sd.sh` stages the firmware, device tree,
  ARM stub, `config.txt` and the kernel in `rpi4-sd-contents/` — see [Getting started](../getting-started.md).
- **Host tests**: `make -C tests/host`.

### Website

The static website builds independently of the emulators and ARM toolchain:

```bash
cd site
npm ci
npm run build
npm run check-links
```

See [Website](website.md) for the supported Node.js version, local preview, release downloads and GitHub Pages.
Its guides are imported from `docs/using/`, so content corrections belong in those Markdown files.

## How it works

### Tools (macOS)

`install-tools.sh` is idempotent. It installs `qemu`, `make` 4.x (Apple's is 3.81; Homebrew's installs as `gmake`,
which `env.sh` exports as `$MAKE`), `dtc` and `gnu-getopt` with Homebrew, and the **ARM GNU 15.2.Rel1
`aarch64-none-elf`** toolchain from ARM — the version Circle and circle-stdlib are tested with, not Homebrew's
`aarch64-elf-gcc`. `ccache` is used when present: rebuilding the UAE core is long.

`scripts/env.sh` puts the toolchain and GNU getopt on `PATH` and sets `TOOLCHAIN_PREFIX`; source it before `make`.

### Dependencies

| Submodule | Upstream | Pinned to | Notes |
|---|---|---|---|
| `external/circle-stdlib` | `github.com/smuehlst/circle-stdlib` (back from Codeberg since August 2026; circle-newlib too) | a **tag** (`v21`, Circle Step51.1.1) | newlib and libstdc++; **Circle lives in `libs/circle/`**, pinned by circle-stdlib, with its docs in `libs/circle/doc/` |
| `external/macemu` | `github.com/kanjitalk755/macemu` | a **SHA** (upstream's last tags date from 2017) | Basilisk II and SheepShaver. Not `emaculation/macemu`, dormant since April 2022 |
| `external/hfsutils` | `github.com/JotaRandom/hfsutils` | a SHA | libhfs, GPL v2 or later. See below |
| `external/stb` | `github.com/nothings/stb` | a SHA | `stb_truetype`, used for firmware outline fonts |
| `external/miniz` | `github.com/richgel999/miniz` | a SHA | ZIP reading for desktop card preparation |
| `external/macemu-jit` | `github.com/rcarmo/macemu-jit` | a SHA | alternate experimental 68k core, selected by `OKAPIA_JIT=1` |
| `external/embench-iot` | `github.com/embench/embench-iot` | a SHA (no 2.0 tag yet) | Embench-IoT, GPL-3.0-or-later: OkapiaBench's `emb_` tests; `patches/embench-iot/0001` makes `md5sum` correct on a big-endian host |
| `external/coremark` | `github.com/eembc/coremark` | a SHA (v1.01 dates from 2018) | CoreMark, Apache-2.0: OkapiaBench's `cpu_coremark`, compiled unmodified |

**Why this fork of hfsutils.** Robert Leslie's last release is 3.2.6 (`mars.org/home/rob/proj/hfs/`); the other
GitHub copies are frozen imports of it, and no other maintained libhfs exists. JotaRandom's is the only active fork —
a work in progress, reworked in 2025 around the build system and `hfsck`. Only `libhfs/*.c` is compiled
(`src/kernel/Makefile`, `tests/host/Makefile`), and there the pinned SHA differs from 3.2.6 by two signatures
(`long *` becoming `unsigned long *` in `insertx` and `v_resolve`) and one line of `os.c`. Moving this pin therefore
starts with `git diff <old>..<new> -- libhfs` read line by line: this is the code that repairs guest volumes. If the
fork disappears, the fallbacks are the 3.2.6 tarball from mars.org or Debian's `hfsutils` source package (3.2.6 with
its own patches).

Never `git submodule update --remote`: it moves pins blindly. `scripts/check-upstreams.sh` (the one script that needs
the network, read-only) shows each pin, its date and tag, and the upstream commits not taken.

**Moving a pin** — never together with another change:

1. read the upstream commits (`check-upstreams.sh` lists them);
2. check out the tag or SHA in the submodule;
3. re-apply the patches — **one that no longer applies is the most useful information of the operation**; settle it
   first; for circle-stdlib, `build-libs.sh <target>` for every target in use (each is cleaned and rebuilt, its
   stamp no longer matching) and `make -C src/kernel okapia-clean`;
4. build for QEMU, run the host tests, boot Mac OS under QEMU, validate on hardware, compare with the
   [benchmarks](benchmarks.md);
5. a dedicated commit whose message says **why**.

Cadence: on need, or just before a milestone; never a comfort upgrade mid-feature.

**References** (`reference/`, ignored by git) are cloned on demand, shallow, by `scripts/fetch-reference.sh`; with no
argument it lists what exists and what is local. Ask before cloning one. Never build from them, never modify them.

### One tree, one target

circle-stdlib configures newlib and Circle for a single board: newlib records its CFLAGS in an autoconf cache,
Circle's objects carry `-mcpu` and `-DRASPPI`, and so do ours. Reconfiguring over the top fails halfway ("changes in
the environment can compromise the build"). So `build-libs.sh <target>` **moves the current target's build aside**
into `build/libs/<target>/` and brings the requested one back: the first build of a target costs what it costs,
every later switch is a rename. `scripts/target.sh` reads `libs/circle/Config.mk` to say which target the tree is
built for, and every script that runs a kernel checks it — a Pi 4 kernel addresses peripherals at `0xFE000000`, QEMU's
`raspi3b` puts them at `0x3F000000`, so the wrong build does not fail, it goes quiet. A QEMU build also carries
`NO_SDHOST` and dies silently on a board.

circle-stdlib's `configure` is run with `--kernel-max-size` 16 MB (Circle alone reserves 2 MB; the stamp below
includes it) and `-o ARM_ALLOW_MULTI_CORE` (`CIRCLE_OPTIONS`, in the stamp too: the compositor runs on core 1,
[Architecture](../project/architecture.md#multicore)); newlib is built with
`-O2` thanks to `patches/circle-stdlib/0001`. A target's libraries carry a stamp of what they were built from
(`install/.okapia-patches`): the digest of the circle-stdlib patches and the revisions of circle-stdlib, Circle,
circle-newlib and hostap. A target brought back with another stamp is cleaned and built again, and so is the active
one — Circle tracks no headers, so after a pin moves its old objects would link against the new classes.
`scripts/lib-stamp.sh` computes the stamp for both sides: `build-libs.sh` writes it, and the kernel's `libs-check`
compares it before every link with the libraries `Config.mk` names, wherever they are (a revision git cannot read,
in a copy without `.git`, is taken as recorded).

### The merged image

`make -C src/kernel` (goal `okapia`) builds **one image carrying both engines**:

1. `patches-check` — `apply-patches.sh --check`, silent when the patches are in. A fresh clone without them builds
   and misbehaves far from the cause (no `HasIdleTime()`, a `double` FPU register, no PowerPC seam).
2. `ENGINE=basilisk objects` then `ENGINE=sheepshaver objects` into `emu-basilisk/` and `emu-sheepshaver/`; objects
   whose source left the build are removed, since the link takes a glob.
3. `shared` — `SHARED_SRCS` into `obj-shared/`: the board (`hal_circle.cpp`), its sound, chime and power-off
   (`board_sound_circle.cpp`), the Mac RAM block, the entry point (`okapia_boot.cpp`), `rom_chime.cpp` and the
   firmware. Only these exist once
   ([Architecture](../project/architecture.md#what-exists-once-and-what-exists-twice)).
4. `merge` — each engine is partially linked (`ld -r`, with `ENGINE_WRAPS`) into `engine-68k.o` and `engine-ppc.o`;
   every symbol the PowerPC half **defines**, plus the `__real_` references the linker fabricates, is listed into
   `engine-ppc.rename` with the prefix `ppc__` (the list is generated at each build) and renamed with
   `objcopy --redefine-syms`; `OkapiaRunPowerPC` is left out. Then the final link and `objcopy` to `kernel8.img`.

Both cores export `InitAll`, `ExitAll`, `PatchROM`, `Execute68k`…, hence the rename; nothing in `external/` is touched.
The seam between the halves is `OkapiaRun68k()` and `OkapiaRunPowerPC()` (`okapia_boot.h`), with C linkage.

`ENGINE=basilisk|sheepshaver` still selects one tree for `objects`. `make okapia-clean` removes both engines' objects,
the shared ones and the merge intermediates.

### Build options

These are the Pi kernel's options. The desktop Makefile has its own defaults: `-O3`, softfloat, and the in-tree
68k translator compiled on arm64 (`src/hosts/desktop/Makefile:47-70`). Compiling a translator does not force `jit`
on in a workspace. Clean the relevant target's objects after changing compiler flags or defines.

| Option | Effect |
|---|---|
| `OKAPIA_TRACE=1` | trace build: disk read/write wraps with short-read detection, exception and trap traces, FPU instruction counts and times, `DIRECT_ADDRESSING_GUARD`, `FPU_SELFTEST`, `SOUND_SELFTEST`, `NET_SELFTEST` |
| `OKAPIA_NETBENCH=1` | the network bench, run at power-on when the card names a machine with `netbench` ([Network](../topics/network.md#the-bench)); absent from a normal kernel |
| `OKAPIA_FPU` | `softfloat` (default): the 68881 in 80-bit softfloat; `ieee`: the binary128 core, to compare against. `okapia-clean` when switching ([68k engine](../topics/engine-68k.md#fpu-the-68881-in-80-bit-softfloat)) |
| `OKAPIA_JIT_ARM64=1` | compile the in-tree experimental 68k translator beside `uae_cpu_2021`; runtime use still requires `jit true` |
| `OKAPIA_JIT=1` | use the alternate core in `external/macemu-jit`; distinct from the in-tree translator |
| `OPTIMIZE` | `-O2` by default. `-O3` measured no faster, and vectorised `GfxBlit()` into an alignment fault on Device memory ([Display](../topics/display.md)) |
| `OKAPIA_BUILD_TIME` | the clock's fallback, `date +%s` by default ([Clock and PRAM](../topics/clock-and-pram.md)) |

Generated at build time, never typed: the 68k opcode tables (`scripts/gen-cpu.sh`, host-built `build68k` and `gencpu`,
about 195,000 lines), kpx_cpu's execute table (`scripts/gen-ppc-exec.sh`), the key table (`gen-keycodes.py`), the
MacRoman table (`gen-macroman.py`), the firmware's strings (`gen-strings.py` from `assets/strings.tsv`), fonts
(`gen-blob.py`, the outline faces as bytes) and icons (`gen-icons.py`).

### Version

The build is named `YYMMDD-sha`: the date of the commit built and its short hash, from `scripts/gen-version.sh`. It is
the build's date that was never worth anything — two builds of one commit differ in it, and an object that was not
recompiled keeps the old one. A tree with changes, tracked or new, adds `+` and four characters of a hash of those
changes:

| Name | Meaning |
|---|---|
| `261116-5926cec` | a clean checkout of that commit |
| `261116-5926cec+3fa9` | that commit with edits; another edit gives another suffix, a commit removes it |
| `unknown` | no git, as in a downloaded archive |

The Makefiles of `src/kernel` and `src/hosts/circle/firmware` run the script each time they are read and it writes
`build/generated/okapia_version.h` only when the version moved, so a build of the same state rebuilds nothing and a new
one rebuilds `hal_circle.cpp` and `okapia_menu.cpp`, the two files that include it. `external/` and `reference/` are
left out of the hash: a submodule's work tree is not this project's change, and `apply-patches.sh --check` covers the
patches. The version is the first line of the log (`Okapia 261116-5926cec+3fa9 (pi4, jit-arm64), built …`, with the
image's target and experimental options) and the Information page's first row. The clock still starts from `__DATE__`, which
is what it is for.

### Desktop

`make -C src/hosts/desktop` builds `build/desktop/okapia` with the host's clang and SDL3 (`brew install sdl3`):
the boot menu, the 68k engine and the translator, as [Desktop](../topics/desktop.md) describes. The 68k opcode
tables come from `build/generated/` (`scripts/gen-cpu.sh`). The kernel's `--wrap` hooks become a `-D` renaming on
the one upstream file that defines each name, plus `src/hosts/desktop/wraps_desktop.cpp`: Apple's linker has no
`--wrap`.

### Patches

Upstream changes live in `patches/<submodule>/` as minimal patches, each explaining itself in its header, each a
candidate to send upstream — never a fork, because a patch that stops applying is an immediate and readable signal
where a fork silently accumulates rebase debt. `apply-patches.sh` is idempotent (bootstrap runs it); a patch already
applied is skipped. A series may stack, a later patch adding lines beside an earlier one's (`0043` adds a line to the
accessors `0034` wraps), but **a patch never rewrites a line an earlier patch added**: a correction goes into the
patch that wrote the line, and an extension is written as lines of its own (`0041` accepts the SE's ROM on a line
beside `0039`'s Mac II one), so that each patch reads as its final state. Where the later line would change an
earlier one, the earlier patch takes a shape the later one only adds to: `0027` writes `guest_low()` as a function
body, `0053` adds its `if (nk2_version)`; `0027` writes the address check as `emit_mem_check()`, and `0062`,
`0068` and `0069` each put their form at its head, the first that applies returning. A later patch that finds no
such shape gives the earlier one a shape first, a correction of that patch; it never emits the earlier form and then
takes it back (`code_ptr` rewound, a stub removed, a value computed twice), which hides how many forms there are
and leaves each patch reading as an undo of the one before. `scripts/check-patch-series.sh [patches/<submodule>]` holds every set to
this: it commits the patches one by one over the pin's files in a scratch repository, blames every line a patch
removes on its parent, and fails on any that an earlier patch wrote. A rewritten patch is developed in a clone of
the pin with one commit per patch, amended at its own commit, the rest rebased over it, and exported; the exported
series must rebuild the clone's tree exactly. A patch taken from upstream says so in an `Upstream:` paragraph (the commit, its title, its pull request) and keeps
upstream's diff unchanged, so that it is dropped, not merged, when the pin reaches that commit (`0054`, `0055`). Which patches are in is asked of the series, taken off in reverse
order from a scratch copy of the files it touches, not of each patch alone.

| Patch | What it does |
|---|---|
| macemu `0001` vm: let a port place the guest itself | lets a bare-metal port choose where SheepShaver's Mac memory, Low Memory and Kernel Data live ([PowerPC engine](../topics/engine-powerpc.md#memory-layout)); a port defining `VM_FIRST_STRAY_HOOK` is told of the first stray at the access (`vm_first_stray`, 2026-11-28) |
| macemu `0002` glue: a port that does not trap can still compile | `sigsegv_handler()` no longer `#error`s without `HAVE_SIGSEGV_SKIP_INSTRUCTION` |
| macemu `0003` video_blit: the 1-bit expanders ignore the palette | 1-bit screens use `ExpandMap` like the other depths |
| macemu `0004` ppc-cpu: a seam for a port with no thread to spare | `powerpc_check_ticks()` every `ppc_check_ticks_quantum` blocks in the decode-cache loop, instructions in the plain one |
| macemu `0005` rsrc_patches: say whether the idle patch went in | `HasIdleTime()` |
| macemu `0006` disk_generic: let a backend say its medium can be taken out | removable media and file size asked of the backend |
| macemu `0007` memory: name the guest address before the host fault | `DIRECT_ADDRESSING_GUARD` |
| macemu `0008` fpu: give the 68881 a register that can hold it | the C99 core in IEEE binary128, built only with `OKAPIA_FPU=ieee` since 2026-11-15 |
| macemu `0009` uae_cpu_2021: stop paying per instruction for what nothing reads | `M68K_NO_FAULT_PC`; `SPCFLAGS` without a lock |
| macemu `0010` uae_cpu_2021: fetch through pc_p, as uae_cpu did | instruction fetch through `regs.pc_p` |
| macemu `0011` video: let a port offer the sizes it can show | SheepShaver resolutions past `APPLE_ID_MAX` |
| macemu `0012` uae_cpu_2021: a 68k to AArch64 translator | the experimental translator, compiled only with `OKAPIA_JIT_ARM64=1` |
| macemu `0013` fpu: the 68K softfloat from Previous and WinUAE | `fpu/softfloat/`, unchanged in its results; include paths, two undefined behaviours, a 128-bit `mul64To128()`, and the fast path of `softfloat_fast.h` in front of add, sub and mul ([Decisions](../project/decisions.md#fpu-the-68881-in-80-bit-softfloat)) |
| macemu `0014` fpu: a 68881 core on the 68K softfloat | `fpu_softfloat.cpp`, from `fpu_mpfr.cpp`; the default FPU |
| macemu `0015` configure: offer the softfloat FPU core | `--enable-fpe=softfloat` upstream; Okapia's Makefile does not use it |
| macemu `0016` kpx: let a build set the PowerPC switches | `#ifndef` around `sysdeps.h`'s `PPC_*` switches, the decode cache's size as `PPC_DECODE_CACHE_ENTRIES`; defaults unchanged, so `-DPPC_DECODE_CACHE=0` or `-DPPC_FLIGHT_RECORDER=2` now take effect ([PowerPC JIT plan](../notes/research/jit-ppc.md#phase-0--the-reference-and-the-instruments)) |
| macemu `0017` jit-test: the PowerPC core alone, with no ROM | `SheepShaver/jit-test/`: `testppc` on the banked memory model, with and without the decode cache, and translated (`testppc-jit`, AArch64, once `0027` is in); `compare.py`; macemu-jit's 298 vectors and known answers (`vectors/extra.txt`), `KEY&MASK` expectations; run by `make -C tests/host check-ppc` |
| macemu `0018` ppc-execute: mtfsb1 sets its bit | the bit was left to `record_fpscr()`, compiled out: `mtfsb1 30/31` could not select a rounding mode |
| macemu `0019` ppc-execute: fctiw rounds ties to even under RN=0 | `round()` took ties away from zero on hosts without `mathlib_lrint`, AArch64 among them |
| macemu `0020` mathlib: the fused forms round once, through fma() | `fma()`/`fmaf()`; the single forms get ops of their own (the decode table changes, so `ppc-execute-impl.cpp` is made again) |
| macemu `0021` block-cache: a range flush finds every block it touches | blocks containing the range, starting before it, or in skipped buckets were kept stale |
| macemu `0022` ppc-cpu: a flight recorder a port can use | `logging` initialised; `ppc_flight_start(path)`/`ppc_flight_dump()`/`ppc_flight_freeze()`; a dump at the first illegal instruction; level 2 prints the FPRs and FPSCR. Okapia starts it with `OKAPIA_PPC_FLIGHT` |
| macemu `0023` ppc-cpu: start the vector state at zero | VRs, VSCR, VRSAVE and the reservation came uninitialised from `operator new` |
| macemu `0024` spcflags: set and clear atomically | the spinlock is empty on AArch64; a timer thread's flag could be lost (8,000 of 4,000,000 in jit-test's race) |
| macemu `0025` ppc-execute: tw and twi trap only when their condition holds | not decoded before: every `twi 4,r3,0` null check went through `execute_illegal` |
| macemu `0026` glue: let a port sample where the CPU is | `ppc_sample()`: PC, r24, `execute()` depth; read by the PowerPC profile (`OKAPIA_PPC_PROFILE`) |
| macemu `0027` kpx: a PowerPC to AArch64 translator | `PPC_ENABLE_JIT_ARM64`, `cpu/jit_arm64/ppc-jit-arm64.cpp`: sixteen GPRs pinned, CR in a register with one field lazy in NZCV, left unmade at an exit to the block's own words that write it before reading it, one unpinned GPR per block kept in w29 (results included), loads and stores indexing the host base of guest 0 with the EA, their range check beside the access, the common integer, branch and load/store forms emitted, and the FPU's (FPRF lazy, NaNs and infinities through the handler, FPRs cached in d16-d31 within a block), every other form through its kpx handler from inside the block; blocks chained by patched branches and an inline lookup table, a budget bounding the time between returns to the loop; an invalidation marks the blocks whose source it touches, compared with memory before they run again; test modes (`PPC_JIT_PARANOID`, `PPC_JIT_POISON`, `PPC_JIT_IRQ`, `PPC_JIT_FLUSH`, `PPC_JIT_MARK`); desktop `OKAPIA_JIT_PPC=1` and the card's `jitppc` ([PowerPC JIT](../notes/research/jit-ppc.md#phase-2--the-skeleton-in-its-final-shape)). `0053` extends the file it creates on lines of its own, as the series rule asks |
| macemu `0028` jit-test: vectors for the PowerPC translator's own forms | `gen-jit-forms.py` → `vectors/jit-forms.txt`, 33,186 vectors on the forms and conventions of `0027`, a family per group of forms it takes over |
| macemu `0029` jit-test: the FPU on its edge cases, with a PowerPC's answers | `gen-fpu.py` → `vectors/fpu.txt`, 28,162 vectors with the answers computed from the architecture (exact rationals, each rounding mode); `known_` vectors for what kpx leaves out by design (exception bits, FI, FR, OE/UE scaling) |
| macemu `0030` ppc-execute: NaN results and enabled exceptions as a PowerPC gives them | a NaN result is the first NaN operand in the order frA, frB, frC, quiet, sign kept (the host took a signalling NaN first and negated through `-x`); VE=1 with an invalid operation and ZE=1 with a zero divide leave FRT and FPRF; FPRF set under VE=1 |
| macemu `0031` ppc-operations: fnmadd and fnmsub negate the rounded result | `-fma()` compiled into AArch64's FNMADD/FMSUB, which round the negated exact value (RP, RM, signed zero); a volatile keeps the negation apart, in ops of their own; `fnmadds`, `fnmsubs`, `fres` classify as singles |
| macemu `0032` ppc-execute: the FPSCR moves as a PowerPC does them | `mtfsfi`'s immediate reached field 7 only (the others were cleared) and could not write FX; VX and FEX made again after every move in every build; `mtfsb1` sets FX on a 0 to 1 transition |
| macemu `0033` ppc-cpu: a new CPU rounds to nearest, as its FPSCR says | `init_registers()` set FPSCR to 0 and left the host's rounding mode as the last CPU had it, so a restart could round toward zero under RN = 0; it now sets `FE_TONEAREST` (`testppc --restart-rounding`, in `0017`) |
| macemu `0034` uae_cpu_2021: direct addressing that ignores the high byte | `DIRECT_ADDRESSING_24BIT`: every accessor ANDs the guest address with `MEMAddrMask` (`0x00ffffff` in 24-bit mode) before adding `MEMBaseDiff`, through a wrapper of `do_get_real_address()` so that `0007` stays as it is; one AND per access: 29 KB of image, +0.5 % on OkapiaBench on the desktop, within noise ([System 6 in 24-bit](../notes/research/system6-24bit.md)) |
| macemu `0035` main: a 32-bit clean ROM may start in 24-bit mode | the `addressing24` preference, honoured when the port puts at most 8 MB of RAM and the ROM at `$800000`; XPRAM `$8A` reads give the session's mode; `PATCH_BOOT_GLOBS` no longer forces the 32-bit start mode (bit 0 of `sgMMFlags`, commented "No MMU"); the 68k translator says it stays off in 24-bit mode where it is left off (`basilisk_glue.cpp`) |
| macemu `0036` rom_patches: a 24-bit start with no MMU | InitMMUGlobals found by pattern: `MMU32bit` starts false32b and "No MMU" gets a swap that always answers 24-bit; without it System 6's Finder stops on "Finder is older version" |
| macemu `0037` emul_op: ClkNoMem keeps d0 for the old ROMs' XPRAM loop | the SE's and the Mac II's `ReadXPRam`/`WriteXPRam` keep the next byte's command in `d0` across `ClkNoMem`; cleared, every byte after the first went to XPRAM `$01` (identical beeps, volume 0) ([Mac II ROM](../notes/research/macii-rom.md)) |
| macemu `0038` extfs: no Gestalt before System 6.0.4 | asking Gestalt for the FSM is system error 12 before 6.0.4; ExtFS says so and stays off |
| macemu `0039` rom_patches: the Mac II ROM on a core that ignores the high byte | `patch_rom_II()` for `9779D2C4` only: tests skipped, our drivers and traps, video in slot E (`SlotROMToSlot`, `SlotROMHost`), `_SwapMMUMode` as the mask (`EMUL_OP_SWAP_MMU_MODE`, `$0FFFFFFF` in 32-bit mode); the port's block spans 256 MB; a 68020 and its 68881, which Gestalt sees |
| macemu `0040` rsrc_patches: System 6's Mac II patches, on the Mac II ROM | `PTCH` 376's own Time Manager branched over, `ptch` 34's ADB Manager not installed when its header and its first instruction (`movea.l ADBBase,a3`) say it is that one, as in 6.0.5 to 6.0.8, the only Systems with a `ptch` 34; any other left as it is, 32-Bit QuickDraw's among them |
| macemu `0041` rom_patches: the SE ROM on a core that ignores the high byte | `$0276` accepted with the 24-bit mask in the compacts' map (4 MB, ROM at `$400000`); `SETUPTIMEK` with fixed timings |
| macemu `0042` emul_op: restart and switch-off on ROMs with no soft power | `EMUL_OP_WARMSTART` where the cold and warm entries meet (SE `$40`, Mac II `$94`), counted in `OldROMStarts`; `ShutDownTrap()` from `Exception()` for an A-line trap while `WatchShutDownTraps`: `_PowerOff`, `_SysError` 42 and 20001 quit; a warm start with no volume mounted quits unless the last `_ShutDown` asked for a restart, and puts the core back in 24-bit mode |
| macemu `0043` asc: the Mac II's Apple Sound Chip | `asc.cpp`, after Snow: FIFOs, wave tables, interrupt on level 2, VIA1's timer 1 for Sound Manager 1.0; the volume register applied; the window routed to it while `ASCBus` (a flag and an address tested inline, the call only for `$xxF00000`-`$xxF1FFFF`); callers, the PRAM volume kept and the `.Sound` globals compiled with `DIRECT_ADDRESSING_24BIT` only; the ROM's `BootBeep` returns at once, the port plays the chime |
| macemu `0044` asc: the compacts' sound buffer | `sound_compact.cpp`: SoundBase's 370 words read at each tick from word 50, VIA1 port B bit 7 and port A volume; the `.Sound` open done for the SE; `DIRECT_ADDRESSING_24BIT` only, like `asc.cpp`, on lines of its own beside `0043`'s |
| macemu `0045` ppc-execute: AltiVec results built aside when vD is also a source | merge-high, the packs, unpack-high, the pixel packs, `vsldoi`/`vslo`/`vsro` and `vperm` wrote `vD` element by element while still reading a source it may be; each now builds its result in a local register. Mac OS 9.2.2's text smoothing at 32 bpp unpacks its colour with `vmrghb v17,v0,v17`: white text on a highlight came out blended toward black. `jit-test/vectors/altivec.txt`, which check-ppc requires right in every build ([PowerPC engine](../topics/engine-powerpc.md#pitfalls)) |
| macemu `0046` rsrc_patches: the LocalTalk patches for every 'ltlk' | the speed test's zero divide and the SCC writes, tests and waits patched in any `'ltlk'`, not only 0: 8.5 and 9.1's Setup Assistant also loads `'ltlk'` 2 and either quit on an "error of type 4" or froze ([PowerPC engine](../topics/engine-powerpc.md#pitfalls)) |
| macemu `0047` rsrc_patches: a process that has run is charged at least one tick | Mac OS 8.5 to 9.2.2's Process Manager adds the whole Ticks since the last switch to the outgoing process's `processActiveTime`, nothing when no tick passed; Mac OS Install waits for its Installer Engine's to become non-zero, so under the translator "Customized Installation…" never opened. A slice with no tick lifts it from 0 to 1, once: in the 68k 'scod' -16465 as it loads (8.5, 8.6, 9.0; the A5 offset of the last-switch Ticks found, not assumed), in the native code in RAM at the first idle (9.1 to 9.2.2, `PatchProcessMgrActiveTime`) ([PowerPC engine](../topics/engine-powerpc.md#pitfalls)) |
| macemu `0048` sheepshaver_glue: an interrupt the Mac cannot take yet stays pending | `HandleInterrupt()` dropped the edge under a nested interrupt, the nanokernel's stack or a masked EMUL_OP while the source stayed in `InterruptFlags`; it now triggers again, as a level: 8.6 idle 41 → 61 Ticks a second ([PowerPC engine](../topics/engine-powerpc.md#pitfalls)) |
| macemu `0054` ppc-execute: stfiwx, taken from upstream | upstream `40bbf669` (#327) as it stands: `stfiwx` was not decoded and ran `execute_illegal`; the translator calls its handler from inside a block. Tested by `0056` |
| macemu `0055` extfs: Mac OS 9's File Manager calls, taken from upstream | upstream `9107beb2` (#330) as it stands: guest buffers bounded in PBGetVol, PBGetFInfo/PBSetFInfo and fs_get_vol_parms, kFSMOpenDF and kFSMMakeFSSpec, deleted items retired; `errno2oserr()` no longer maps errno 0 to `noErr`, so a short write is `ioErr`, not a success |
| macemu `0056` jit-test: vectors for stfiwx | three known answers in `vectors/extra.txt`: a NaN's low word, rA = 0, `fctiwz` then `stfiwx` (an FPR cached by the translator passed to the handler) |
| macemu `0057` ppc-jit: lvx and stvx inline | `lvx`, `lvxl`, `stvx`, `stvxl` emitted as `dcbz` is: EA & ~15, the 16-byte range check, one `LDP`/`STP` pair with `REV32` between guest memory and `regs.vr[vD]`; outside the block, the handler. Mac OS 9.2.2's own AltiVec code (text blending, QuickDraw) made 695 M handler calls in one OkapiaBench run. Four vectors in `vectors/altivec.txt` ([PowerPC JIT](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08)) |
| macemu `0058` ppc-jit: vperm and vcmpequw on NEON | `vperm` as `AND #0x1f`, `EOR #3` (kpx's byte order within words) and a two-register `TBL`; `vcmpequw` as `CMEQ`, its record form setting cr6 from `UMINV`/`UMAXV` without NZCV; the VRs read from and written to `regs.vr` around each form, v0-v3 as scratch; `PPC_JIT_VEC=0` sends them to their handlers. Ten vectors in `vectors/altivec.txt` ([PowerPC JIT](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08)) |
| macemu `0059` ppc-jit: AltiVec's integer forms on NEON | one decoder (`vlane_decode`) for `cr_effect`, `gpr_use` and the translation: element-wise forms (logic, modular and saturating add and subtract, min, max, average, compares and their record forms, shifts and rotates, `vmladduhm`, `vsel`) as NEON's own; the merges, packs and `vsldoi` as a `TBL` on tables built once; `vsl`, `vsr`, `vslo`, `vsro`, the splats, `lvsl`, `lvsr`; VSCR[SAT] from the saturated result against the wrapped one. `PPC_JIT_STATS_TOP=n` reports the n most interpreted forms. 830 vectors in `vectors/altivec.txt` ([PowerPC JIT](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08)) |
| macemu `0060` ppc: NanoKernel 2's interrupt check reads the clock only when it can matter | on aarch64, `nk2_check_decrementer` (every `rfi` and `mtmsr` with EE on) looks at the time once every 20 us of guest time or at the decrementer's deadline if sooner, gated by the generic counter; a DEC write and the route's reset force the next full look; the interrupt line is looked at every call ([PowerPC JIT](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08)) |
| macemu `0061` ppc-jit: `PPC_JIT_PERFMAP` | a line per translated block in perf's format, host range and `ppc_<guest PC>_<instructions>_<routine>+<offset>`, the routine from the PowerPC traceback table after it; the thunks; `# flush` when the code memory starts over. Read with a sampling profiler ([PowerPC JIT](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08)) |
| macemu `0062` ppc-jit: a short range check when the low bound is 0 | on the NanoKernel 2 route a load's or store's check is `SUB x17, x0, x21; TBZ` (EA in w0) or `MOV w16, EA; SUB; TBZ` (EA a GPR's host register) instead of four words; a stub reached from w0 makes x16 itself; `PPC_JIT_SHORT_CHECK=0` keeps the four ([PowerPC JIT](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08)) |
| macemu `0063` ppc-jit: `poll_now` for the diagnostics on a host that polls by itself | defined with `PPC_DIAGNOSTICS` as well as without `JIT_PPC_OWN_POLL`: a diagnostics build of either host failed to link (`OKAPIA_DIAG_JIT_XLATE` reads it) |
| macemu `0064` ppc-jit: the kernel bank and the zero page in the stubs on SheepShaver's route | the windows 0053 gave the NanoKernel 2 route, moved by `guest_low()` because x16 holds the offset there: Kernel Data (`0x68ffe000`) and the ROM's 68k emulator's state (`0x68fff000`), read at every 68k instruction, and the low-memory globals no longer go through `mem_cold_offset`. Mac OS 8.6 under QEMU, boot and `qd_scroll` ×6: 565 million cold accesses, then 101 million with the bank alone, the zero page's ([PowerPC engine](../topics/engine-powerpc.md#pitfalls)) |
| macemu `0065` ppc-jit: mfspr and mtspr of NanoKernel 2's storage SPRs | on that route the SPRs kpx does not model are an array (`nk2_spr`), and NanoKernel 2 moves SPRG0-3, SRR0 and SRR1 at every exception and return; each went to its handler from translated code, 11 % of 9.2.2's `tb_traps`. Now a load or a store; DEC, VRSAVE, PVR and THRM still go to the handler. M4, 9.2.2: `tb_traps` ×1.75, `tb_memory` ×1.41, QuickDraw ×1.05 to ×1.27, checksums identical |
| macemu `0066` ppc-jit: rfi, mtmsr and mfmsr on the NanoKernel 2 route | NanoKernel 2's exception return and EE moves went to `nk2_illegal` from translated code, with the interrupt check behind them. Translated, with `0060`'s gate copied inline (the generic counter, and the line from `gHeathrowRegs`); a check that is due, and the idle loop's `mtmsr` with MSR[POW], still go to the handler. M4, 9.2.2, against `0065`: `tb_traps` ×1.17, checksums identical |
| macemu `0067` ppc-jit: sc on the NanoKernel 2 route | 9.2.2's 68k emulator enters the kernel by `sc`, which raised the 0xc00 exception through its handler from translated code. Translated: SRR0, SRR1, the MSR, then the ROM's vector, `nk2_rom_base` read at run time; SheepShaver's route keeps its handler. M4, 9.2.2, against `0066`: `tb_traps` ×1.07, checksums identical |
| macemu `0068` ppc: the port's guest space on SheepShaver's route | `vm_guest_space`: a port that gives every guest address its byte at `VMBaseDiff + a` sets it; `vm_do_get_real_address` answers that first, and the translator emits loads and stores with no range check and no stub. Okapia's desktop with `OKAPIA_GUEST_SPACE=1` ([guest space](../notes/research/guest-space.md)); every other case unchanged |
| macemu `0069` ppc: the guest space on the NanoKernel 2 route, by fault | `vm_guest_faults`: a port that aliases that route's RAM, banks and ROM and leaves `vm_guest_holes` unmapped (Heathrow's megabyte, the graft, the InfoRecord pages) sets it; loads and stores lose their check and keep their stub, which a fault reaches through `jit_guest_fault` (a site → stub table) before the site is made a branch to it. Okapia's desktop with `OKAPIA_GUEST_SPACE=1`, the Pi 4 with `guestspace=1` (its own synchronous vector on core 0) |
| macemu `0070` ppc-jit: replicated dispatch | A `b` to at most 12 words ending in `bctr` (a C switch's dispatch, its bounds test included) is followed once per block, so every case ends with its own copy of the indirect branch and the host's predictor keys each on its case (`PPC_JIT_TAIL=0` turns it off). Such a block's source is two ranges: read through `0027`'s `blk_word` and `block_word_pc`, `0053`'s check goes on past the `b`, tails listed for invalidation behind a page filter. Pi 4, best of three: `cpu_interp` 3.33 to 1.43 s (9.2.2), 2.04 to 1.42 s (8.6), all timed tests ×0.996 and ×0.997, `cpu_stream` ×1.06 and ×1.03 in full runs, which boots and layout give either kernel; checksums identical. `vectors/tail.txt` ([PowerPC engine](../topics/engine-powerpc.md)) |
| macemu `0071` ppc-jit: rlwinm inserting a field at its shift as UBFIZ | `rlwinm` with `mb > 0` and `me = 31 - sh` (a packed field, an index scaled by its entry size) is one `UBFIZ`, not `ROR` and `AND` (`PPC_JIT_UBFIZ=0` gives the two). Pi 4, median of 5 against the switch off: `cpu_crc` ×0.88, `app_unzip` ×0.95–0.96; M4 ×0.91–0.93 and ×0.93. Lines of its own, as the next three |
| macemu `0072` ppc-jit: gslot_choose by the bits of the unpinned GPRs read | The scan that picks the block's cached GPR walks the set bits of the word's reads among the unpinned GPRs (`gpr_unpinned`) rather than all 32: same choice, same code, less translation time (`PPC_JIT_GSLOT_BITS=0` gives the old loop). `cpu_codegen` ×0.86 and ×0.84 on the Pi, ×0.89–0.90 on the M4 |
| macemu `0073` ppc-jit: bcctr and bclr right after mtctr or mtlr take rS | A branch through CTR or LR whose previous word in the block is `mtctr` or `mtlr` takes rS's register, not a load of the file the store just wrote (`prev_op`; `PPC_JIT_SPRFWD=0` reads the file). Pi: `cpu_interp` ×0.96 and ×0.92, `tb_traps` ×0.92 (8.6), `tb_memory` ×0.92 (9.2.2); M4 `tb_traps` ×0.96, `qd_mono` ×0.87 (8.6) |
| macemu `0074` ppc-jit: an update form's EA made in rA, the access through it | `lwzu`, `stwu` and the other integer update forms with a displacement make the EA in rA's register and access through it, one `MOV` fewer; not the FP forms nor a store of rA itself (`PPC_JIT_UPDATE_EA=0` gives the form before). Pi: `cpu_stream` ×0.95–0.96, `cpu_calls` ×0.97; M4 `cpu_stream` ×0.82–0.86 |
| circle-stdlib `0001` configure: optimise newlib outside debug builds | newlib at `-O2` (libm was `-O0`) |
| circle-stdlib `0002` libgloss/circle: seek with an off_t | files read past 2 GiB ([Storage](../topics/storage.md#volumes-past-2-gib)) |
| circle-stdlib `0003` circle/fatfs: fast seek, which a file that grows leaves | `FF_USE_FASTSEEK`; a write, seek or truncation that would change a file's clusters drops its link map first ([Storage](../topics/storage.md#fast-seek-a-map-of-the-clusters-not-a-cache)) |
| hfsutils `0001` libhfs: scavenge a boot volume marked inconsistent | `v_mount()` scavenged only without drAtrb bit 8; Mac OS 7.6 and later leave `0900` (bit 11) after a pulled plug, which went to the Mac unscavenged ([Storage](../topics/storage.md#status)) |

## Status

- [x] Toolchain, bootstrap and pinned submodules (2026-08-25)
- [x] Header dependencies tracked in every Makefile (`-MMD -MP`)
- [x] Target switching without rebuilds; target checked by every run script (2026-09-12)
- [x] Merged image with both engines (2026-09-07)
- [x] `patches-check` on every build
- [ ] Continuous integration: build, boot Circle under QEMU, read a file from the FAT — no Apple ROM in public CI
- [ ] Offer the generally useful patches upstream (`0003`, `0005`, `0006`, `0008`–`0011`)
- [ ] `NOTICE.md` listing the origin, authors and copyright of every reused piece

## Pitfalls

- **Circle tracks no headers.** `Rules.mk:271` computes `DEPS` and never includes it, and its `%.o: %.cpp` has no
  `-MMD`. An object built by a rule without them is rebuilt when its `.cpp` changes and never when a header does; the
  link then joins objects built against two layouts of one struct and succeeds. It cost a jump into the font tables
  (instruction abort past `_etext`) and a down arrow arriving as Escape. **Every rule here compiles with `-MMD -MP`
  and reads the `.d` files back; a rule without them is a bug.** After adding the flags, `make okapia-clean` once.
- **`.d` files do not exist on a fresh tree**, so they cannot order a compile after a generated header. A clean
  checkout failed on `kernel.cpp` with `okapia_strings_ids.h: No such file or directory` (2026-11-21). Every object
  rule of `src/kernel/Makefile` and `src/hosts/circle/firmware/Makefile` now waits for `$(STR_IDS)` as an order-only
  prerequisite, and `gen-strings.py`'s two outputs are one grouped target (`&:`), so a parallel build runs it once.
  A new generated header needs the same.
- **Objects do not depend on the Makefile.** Changing a `-D`, a flag or a `#define` in `external/` rebuilds nothing.
  Objects compiled with Basilisk's `D(bug())` tracing flooded the serial port (20 MB per run) and cost 4.8× guest
  speed. After any flag change: `make okapia-clean`. `strings kernel8.img | grep 'EmulOp %04x'` tells in a second
  whether debug tracing is linked in.
- **`ld -r` kills `--wrap`, silently**: a partial link resolves everything inside its set, so a wrap on the final link
  redirects nothing. The wraps go on each engine's partial link (`ENGINE_WRAPS`). `objdump -d engine-68k.o | grep
  __wrap_` says whether a hook is alive.
- **`--wrap` does not survive a blanket prefix**: the prefix goes *inside* `__wrap_`, and `__real_<name>` is never
  defined, so it must be caught among the undefined symbols.
- **The rename renames what the PowerPC half defines**: a name it only references binds to the shared half's
  definition (`MacRamClaim`, `ExecMemArena`); a name both engines define, called from the shared half, binds to the
  68k engine's copy whichever engine runs ([Architecture](../project/architecture.md#what-exists-once-and-what-exists-twice)).
- **Circle invokes `ld` directly**: `--wrap=<mangled name>`, never `-Wl,--wrap`. Only calls crossing a translation unit
  are wrapped.
- **Kernel size**: Circle reserves `KERNEL_MAX_SIZE` (`sysconfig.h:38`) between the load address and the stacks
  (`memorymap64.h:47-49`); `build-libs.sh` passes 16 MB. It is a flag and a library rebuild, not a hardware
  limit, and not a budget: the reservation is taken from the heap whatever the image's size, the firmware reads the
  file only (not `.bss`) at boot, and speed depends on the code that runs, not on the image. Circle's own check is
  on `_end`, `.bss` included, and is a halt before any log exists (`sysinit.cpp:341`); the merge
  (`src/kernel/Makefile`) makes the same check, prints the figures and removes `kernel8.img` when it fails.
- **The JIT build** is `make -C src/kernel OKAPIA_JIT=1`, after `scripts/gen-cpu.sh jit` (the opcode tables and
  the JIT's compile handlers, into `build/generated-jit`) and `okapia-clean` — objects do not know which core they
  were built from. It needs `external/macemu-jit` (`bootstrap.sh` clones it at its pinned commit) and the patches of
  `patches/macemu-jit/`. Without `OKAPIA_JIT` nothing of it is compiled.
- **The translator build** is `make -C src/kernel OKAPIA_JIT_ARM64=1` after `okapia-clean`. It needs nothing
  but `patches/macemu/0012`: same core, same generated tables, no second submodule. It cannot be combined with
  `OKAPIA_JIT=1`.
- **A library patch is in the sources before it is in the libraries.** `apply-patches.sh --check` and the kernel's
  `patches-check` look at `external/`, not at `libcirclenewlib.a`: a target restored from `build/libs/` was built
  before the patch. `build-libs.sh` compares its stamp for that reason, and the kernel's `libs-check` refuses to
  link libraries whose stamp is not the tree's: `scripts/build-libs.sh <target>` rebuilds them. A copy of the tree
  (`cp -c`) carries the libraries it was copied with, a stale `build/libs/<target>/` included; on 2026-12-13 one
  linked a FatFs without fast seek and read every large file on a Pi 4 card as 0 bytes
  ([Storage](../topics/storage.md#pitfalls)). Rewrite the copy's absolute paths before `build-libs.sh` there, or its
  `mrproper` empties the original tree's newlib.
- **`DEPTH` is compiled into `libcircle.a`**: `-DDEPTH=8` in an application Makefile does nothing.
- **`config.h` declares, it never includes**; it comes before everything else.
- **C++ exceptions**: Circle builds with `-fno-exceptions` (`Rules.mk:188`); the core adds `-fexceptions` per file.
- **macOS frictions**, all handled by `install-tools.sh` and the scripts: BSD `getopt` ignores `--long`, Bash 3.2 has no
  `mapfile`, BSD `sed` has no `\b` (and `sed -i` needs `''`), zsh aborts a command when a glob matches nothing.

## Development notes

- **2026-08-25** — Workstation and bootstrap; references cloned on demand only.
- **2026-09-05** — Two kernel images and a chain boot to switch engines.
- **2026-09-07** — One merged image; the `ld -r` / `--wrap` trap found when both hooks linked and were never called.
- **2026-09-12** — `build-libs.sh` target switching and `target.sh`, after a QEMU kernel was put on a Pi card.
- **2026-09-13** — newlib at `-O2`, libhfs's byte-by-byte `memcmp` removed from the link.

## References

- Circle `Rules.mk:188`, `:271`; `include/circle/sysconfig.h:38`; `memorymap.h:47`
- circle-stdlib `configure`
