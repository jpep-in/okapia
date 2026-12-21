# PowerPC engine

> SheepShaver on Circle and desktop. The engine includes a G4 interpreter, AltiVec, an optional AArch64
> translator and two startup paths. Main files: `src/kernel/kernel_ppc.cpp`, `src/common/sheepshaver/`
> (`main_okapia.cpp`, `mac_layout.{h,cpp}`, `platform_bits_okapia.cpp`, `video_okapia.cpp`,
> `cpu_ticks_okapia.cpp`, `config.h`), `patches/macemu/0001`, `0002`, `0004`, `0011`,
> `scripts/gen-ppc-exec.sh`, `scripts/check-engine.sh`.

## Using it

- **ROM**: the startup volume's own "Mac OS ROM" first, on both hosts, as a New World Mac's firmware would load it:
  the file of type `tbxi` in the blessed folder (`HfsReadRomFile`), copied to `trampoline-cache/` and loaded from there
  (`VolumeRomLoad`, `src/kernel/kernel_ppc.cpp`). A file with NanoKernel 1 (1.1 to 1.6) takes SheepShaver's route; one
  with NanoKernel 2 (1.7.1 and later: 9.0.x, 9.1, 9.2.2) the route through Apple's Trampoline, whose stage runs in
  the engine's own process before `InitAll` ([on the Pi](../notes/research/nk2-on-pi.md)). Without one, `romppc`, then
  `rom`. So a volume installed on a New World Mac, 8.5 to 9.2.2, starts with no ROM supplied: Mac OS 8.6 from its own file 1.4,
  and the retail Mac OS 8.5 CD (691-2157-A) from its 1.1.2, reached the Finder that way (2026-12-03). A System
  installed elsewhere has no such file (the retail 8.1 volume staged here has none) and needs `romppc`.
  A PRAM whose Memory Manager byte (`$8A`, 0x25 in a new one) is 0 stops the 8.5 CD on 1.1.2 at once, Ticks never
  counting; 8.6 on 1.4 and 9.x do not mind. The research route's XPRAM reset cleared it with the display mode
  until 2026-12-03 (`xpram_okapia.cpp`), and a card it ran on keeps the 0 until the byte is set back. That reset now
  runs on the NanoKernel 2 route only, and leaves the byte alone.
  HFS+ volumes, the 8.5 installer's default, are read too, bare or behind their HFS wrapper
  ([Storage](storage.md#hfs-volumes)).

  | ROM | Form | Nanokernel at `0x30d064` | Mac OS |
  |---|---|---|---|
  | `powermac9600v1.rom` | 4 MB raw, checksum `960E4BE9` | `Boot TNT 0.1p` (Old World) | **7.5.2 → 9.0.4** |
  | `macosrom16.rom` | `<CHRP-BOOT>`, 1,900 KB, LZSS | `NewWorld v1.0` | **8.1 → 9.0.4** — refuses anything older |

  On the legacy SheepShaver route, `DecodeROM()` copies a raw 4 MB image or decodes a `<CHRP-BOOT>` file.
  `PatchROM()` then checks the NanoKernel prefix at `0x30d064` (TNT, Alchemy, Zanzibar, Gazelle, Gossamer or
  NewWorld), checks that its reserved patch areas are free and requires the ROM patches to apply. The
  stored checksum and version are logged for identification. The Power Macintosh 9500 v1 (`96CD923D`), 9500
  v2 (`9630C68B`), 9600 v1 (`960E4BE9`) and 9600 v2 (`960FC647`) images inspected all have the `Boot TNT 0.1p`
  signature and passed the patch-area check. After decoding, `scripts/check-rom.py` checks the branch and
  version at ConfigInfo’s KernelCodeOffset, as `RomNanoKernel2` does, before trying legacy signatures.
  It flags 2.05 as unsuccessful on all tested volumes. Startup itself checks the patches. ROMs with NanoKernel 2 require the startup volume’s own compatible
  file for the Trampoline stage. See [the implementation and tests](../notes/research/nk2-on-pi.md).
- **Systems**: the legacy route follows the versions upstream patches, 7.5.2 through 9.0.4
  (`SheepShaver/src/rsrc_patches.cpp`, `NEWS`). Okapia’s NanoKernel 2 route reached the Finder on 9.0, 9.1
  and 9.2.2 with matching New World ROM files on desktop and the Pi kernel under QEMU.
  A physical Pi 4 also ran [9.2.2 benchmarks](../notes/research/nk2-on-pi.md#physical-pi-4).
- **Which engine starts a System**: 8.5 and later only SheepShaver; before 7.5.2 only Basilisk; a universal
  System in between, what its `engine` line says — see [Boot menu](boot-menu.md#engines).
- **Restart** can continue in place on the legacy route when the startup is unchanged. NanoKernel 2 restarts through the board reset path — see [Startup and shutdown](startup-and-shutdown.md).

## How it works

### What SheepShaver emulates

Basilisk *replaces* the Toolbox; SheepShaver *runs the real PowerMac ROM* — its nanokernel and the 68k
emulator inside it — and patches it only where it touches hardware. The ROM is the machine's low-level operating
system, not an interchangeable part. Okapia uses the **emulated** mode (`EMULATED_PPC`), in which upstream's
whole signal apparatus (`sigaltstack`, the `SIGUSR2` trampoline, the host instruction decoder of the `SIGSEGV`
handler, `main_unix.cpp:21-79`) is compiled out.

### Code shared with the 68k engine

In `SheepShaver/src/Unix/`, everything that is a symbolic link into `BasiliskII/src/Unix/` is platform code
shared by both engines. Okapia's matching files serve both unchanged: `prefs_okapia.cpp`, `xpram_okapia.cpp`,
`timer_okapia.cpp`, `audio_okapia.cpp`, `input_okapia.cpp`, `extfs_sync_okapia.cpp`, `hfs_volume_okapia.cpp`,
the compositor and the firmware. What is SheepShaver's own is `main`, `video`, `user_strings`, `sysdeps`, the
interrupt flag values (`INTFLAG_*` differ, and SheepShaver needs `TriggerInterrupt()`), and the emul-op hook.

The core compiled for the board **without a single change** (23 core files plus the interpreter): only a
`src/common/sheepshaver/config.h` was needed, close to Basilisk's — adding `EMULATED_PPC`, `HAVE_FENV_H`,
`NATMEM_OFFSET`, removing `VERSION_MAJOR`/`VERSION_MINOR` (SheepShaver's `version.h` declares them as `const
int`). `scripts/check-engine.sh sheepshaver` re-runs that sweep.

### Memory layout

Under a host OS SheepShaver needs fixed addresses (`vm_acquire_fixed`), which is what makes it painful to port.
On bare metal the block is ours to place. `MacLayoutPlan()` (`mac_layout.cpp`) is the arithmetic, kept apart
from any allocation so the host tests can check it:

| Region | Guest address | Size |
|---|---|---|
| Low Memory | `0x00000000` | banked into a static array |
| RAM | `0x10000000` | `ramsize` |
| ROM area | right after RAM, aligned to 1 MB | 5 MB (`PatchROM()` copies the last megabyte to the 4 MB boundary, `rom_patches.cpp:728`) |
| Interrupt stack | after the ROM area | 64 KB |
| SheepMem | after the stack | 512 KB (`thunks.h:122`) |
| Frame buffer | after SheepMem | 16 MB (2560×1440 in millions of colours) |
| Kernel Data | `0x68ffe000` (fixed by the ROM) | banked; the block must **end** below it |

That is 277.6 MB for 256 MB of Mac RAM, inside the shared block (`ramsize` + 24 MB). Upstream leaves 1 GB
between RAM and ROM because a Unix host must request both separately; here the ROM follows the RAM.

`patches/macemu/0001` adds `VM_PORT_PLACES_GUEST` to `vm.hpp`, beside the two host cases upstream already
writes: `VMBaseDiff` becomes a variable, Low Memory and the Kernel Data are banked into static arrays, and
**every access outside the block** is routed to a 4 KB stray page — a read returns what was last written there,
as an undriven register would. `gStrayCount` counts them and `gStrayFirst` remembers the first address; the tick
logs them when they move. On a complete 7.6 boot both stay at zero. Absorbing is upstream's own behaviour on a
trapping host (`ignoresegv` defaults to true). `patches/macemu/0002` lets a port that does not trap at all
compile the glue, which otherwise stops on `#error "you don't have the capability to skip instruction"`.

The interpreter reaches it through `vm_do_get_real_address`, which `0001`, `0049`, `0068` and `0069` grew into a
chain of route checks and banks (zero page, Kernel Data, the NanoKernel 2 route's RAM, devices, graft and
InfoRecord pages). Since `0075` only a **direct window** is inline: `vm_direct` = {low, size, diff}, set by
`VmDirectWindow()` (`main_okapia.cpp`) once the start knows its route, the largest run of addresses that the
routing maps by one offset (the whole space with the guest space; below the holes on the NanoKernel 2 route by
fault; Mac RAM from 0 on that route with its windows; the block, above the zero page and below `0x5fff0000`, on
SheepShaver's). Every other address takes the routing, unchanged and out of line (`preserve_most` under clang,
so callers keep no frame for it). Empty, the state at each start until the route is known, the window routes
everything. The translator's windows (`build_windows()`, below) are the same idea for generated code.

The translator reaches that memory four ways, one per route and guest space. Each is a form of its own, chosen
once per access by `emit_mem_check()` and once per start by `build_windows()` (`ppc-jit-arm64.cpp`), the patch
that brought a way adding its form at their head, so that every way stays readable and testable:

| Route | Guest space | Check per load or store | Outside the direct window | Exercised by |
|---|---|---|---|---|
| SheepShaver's (7.x to 8.6) | off: Pi 3, QEMU, the default | four words, EA − low against the size (`0027`) | the stub: kernel bank and zero page by windows (`0064`), the rest by `vm.hpp` | QEMU's 7.6.1, the desktop |
| SheepShaver's | on (`OKAPIA_GUEST_SPACE=1`, `guestspace=1`) | none, every address mapped (`0068`) | nothing: no stub | 8.6 on the Pi rig and the M4 |
| NanoKernel 2 (9.x) | off | two or three words, the low bound being 0 (`0062`; `PPC_JIT_SHORT_CHECK=0` gives the four) | the stub: the block's second window and the kernel bank (`0053`) | 9.2.2 on the desktop |
| NanoKernel 2 | on | none; a fault in a hole sends the site to its stub once and for all (`0069`) | devices, the graft, the InfoRecord pages | 9.2.2 on the Pi rig and the M4 |

### CPU: `kpx_cpu`, interpreted

- **No AArch64 JIT backend** upstream (`configure.ac:1595-1618` enables dyngen only for PowerPC, x86 and MIPS).
- **No executable heap needed**: the interpreter keeps a **decode cache** (`PPC_DECODE_CACHE`,
  `ppc-cpu.cpp:619-700`) of pre-decoded instructions holding member function pointers — data, not code.
- **A generated file**: `ppc-execute-impl.cpp`, produced by `scripts/gen-ppc-exec.sh` (`c++ -E -DGENEXEC
  ppc-decode.cpp | perl genexec.pl`), preprocessed by the *target* compiler so the list matches the build.
- **Per instruction, faster than `uae_cpu`**, measured on the same host: 895–953 M instructions/s on registers
  and 682 M with memory access, against 486 and 457 M for the 68k core — the decode cache, flattered by a short
  loop. Memory costs the PowerPC 24% against 6% for the 68k. It is not byte reads: `vm.hpp:27` does not declare
  `VM_CAN_ACCESS_UNALIGNED` for AArch64, but GCC 15 and clang already compile the byte-wise accessor
  (`vm.hpp:109-123`) to `LDR`+`REV` and `REV`+`STR` (2026-11-28). The bank checks were the cost, measured on
  2026-12-13: grown past what clang inlines, `vm_do_get_real_address` had become a call on every load and store, a
  quarter of the engine thread on 8.6 under `sample`, and each handler making it saved five register pairs; the
  interpreter ran at 0.6 of upstream SheepShaver's on the same kpx source (Speedometer `CPU` 21.4 against 36.9 on
  the M4). With `0075` the M4 scored 32.80 against 36.90 on the same CPU test
  ([Benchmarks](../contributing/benchmarks.md#mac-os-86-powerpc-engine)).
- **How much 68k Mac OS 8.6 really runs**: its System file carries 5.1 MB of data fork in 70 PEF containers —
  native — against about 1.5 MB of 68k code in the resource fork (`gpch` 627 KB the largest). The ROM also has a
  68k dynamic recompiler, which SheepShaver exposes as `jit68k` — **disabled outright**: the preference is read as
  `PrefsFindBool("jit68k") && 0` (`emul_op.cpp:298-299`), defaults to false (`prefs_items.cpp:108`), and its cache
  allocation is under `#if 0` (`main_unix.cpp:1022-1043`).

### The processor it presents

`PVR` reaches what the Macintosh is told: the ROM's cache table (`rom_patches.cpp:955`), Gestalt `cput` and `ppcf`
(`rom_patches.cpp:2028`, the ROM's Gestalt from `ProcessorInfo`), DriverServicesLib, the Name Registry's `PowerPC,…`
node (`name_registry.cpp:146`) and the NanoKernel 2's `ProcessorInfo`. The decoder executes every instruction whatever
the processor, except on the NanoKernel 2 route, where a processor without AltiVec (all but the 7400) takes an AltiVec
instruction as illegal, as the real one does (`0076`, `ppc-cpu.hpp`'s `nk2_vmx_illegal`). The 750 is revision 2.2,
`0x00080202`, the `cpu-version` the Open Firmware tree already gave (`open_firmware.cpp`). `kernel_ppc.cpp` sets it
before `InitAll`: `cpuppcauto` (default) reads the startup volume's System and presents a 604e (`6049`) below 8.0, a 750
from 8.0, a 7400 from 9.0; otherwise `cpuppc`. Measured on the desktop on 2026-12-20, each System started with each
processor and Apple System Profiler's *Processor info* read:

| System | 601 | 603e | 604 | 604e | 750 | 7400 |
|---|---|---|---|---|---|---|
| 7.5.3, 7.5.5 | starts | starts | starts | starts | starts | starts (no Profiler before 7.6) |
| 8.1 (English) | PowerPC 601 | 603e | 604 | 604e | PowerPC G3 | Unknown type |
| 8.1 (French) | hangs at startup | 603e | 604 | 604e | G3 | Inconnu |
| 8.5 | PowerPC 601 | 603e | 604 | 604e | G3 | Unknown type |
| 8.6 (two retail volumes) | hangs at startup | 603e | 604 | 604e | G3 | Unknown type |
| 9.0.4, 9.1, 9.2.2 | grey screen: a 750 is presented | Finder | Finder | Finder | Finder | PowerPC G4 |

7.6 and 8.0 were not tested (no volume); neither was the 8.6 shipped with the first G4s. Mac OS 9 used to stop on a
black screen after "Into the 68K fire" with anything but a 7400, and Okapia presented a 7400 to a NanoKernel 2 ROM
whatever was asked. The kernel tests for AltiVec at boot by running `lvewx` and `stvewx` (ROM+0x3113dc in Mac OS ROM
9.2.2): kpx ran them on any processor, so the kernel gave the 68k emulator's task a vector save area, while Mac OS,
whose Gestalt `ppcf` said no AltiVec, gave the emulator no page to save vector state in (ROM+0x1162); the first 68k
exception took the emulator's crash call (`twui 15`, ROM+0x46e8fc) and the 68k boot restarted in a loop
([reading](#pitfalls), 2026-12-21). Since `0076`, each processor but the 601 starts 9.0.4, 9.1 and 9.2.2 to the Finder
(the desktop, 2026-12-21; Apple System Profiler not read). The 601 stops on a grey screen, the kernel meeting
instructions it lacks: no New World Macintosh had one, and `kernel_ppc.cpp` presents a 750 instead, with a warning.

### Periodic seam

kpx_cpu never returns while the Mac runs, and upstream always had a thread beside it. `patches/macemu/0004`
adds `powerpc_check_ticks()`, called every `ppc_check_ticks_quantum` decoded *blocks* in the decode-cache loop
(`ppc-cpu.cpp:704-709`) and every quantum of instructions only in the plain interpreter path (`:754-758`), starting at
`PPC_CHECK_TICKS = 50000`; `sheepshaver/cpu_ticks_okapia.cpp` recalibrates the quantum to 1 kHz (~950/s
measured), drains input, polls the PRAM every 64 visits (SheepShaver's ROM has no parameter-RAM opcode to hook),
and every five seconds watches the clock, reports and flushes the log.

### Video

SheepShaver runs the Mac's own native video driver and asks the platform for a `VModes[]` table and a frame buffer
at a Mac address. The shared layer ([Display](display.md)) decides which modes fit; this engine names the sizes
with Apple display-mode identifiers — the ten upstream names keep their numbers, the others are numbered past
`APPLE_CUSTOM`, which `patches/macemu/0011` lets the driver list (up to `0xff`, as Basilisk's driver does), with
`VModes` grown to 128 entries. `video_set_dirty_area()` announces what QuickDraw acceleration changed
(`gfxaccel.cpp`, a per-row `memmove` done by the host), which the compositor redraws without comparing.

`VideoVBL()` must end with `VSLDoInterruptService()`, like every upstream platform
(`video_x.cpp:2192`): the Cursor Device Manager's work is queued behind the driver's VBL service, and without it
the pointer position reached the cursor device and never moved on screen.

### Parameter RAM

`/SheepShaver_XPRAM`, 8,192 bytes, separate from Basilisk's 256-byte file: fields sit at different offsets, and
one file would let each Macintosh silently boot with the other's settings. `xpram_okapia.cpp` reads one byte more
than it wants so a *longer* file is refused rather than accepted as a short read.

### Mouse

This engine hands the Mac an absolute position through `CursorDeviceDispatch` selector 1 (`MoveTo`), which
does not accelerate. Okapia applies the ROM's own acceleration curve itself and reads the Mouse control panel
setting from `SPVolCtl` — see [Input](input.md).

## Status

- [x] Interpreter compiled and verified outside Circle on AArch64 (2026-09-04)
- [x] Core compiled for the board unchanged; `ENGINE` in the Makefile (2026-09-05)
- [x] Memory plan, checked on the host; `SheepMem`, ROM decode, banking and stray page (2026-09-05)
- [x] Mac OS 7.6 to the Finder with the TNT ROM (2026-09-05)
- [x] One image with the 68k engine, switch by call (2026-09-07)
- [x] Compositor shared; video modes, depths and frameskip at the 68k engine's level (2026-09-07)
- [x] Periodic seam paced by the clock; PRAM written; input drained from the emulation thread (2026-09-09)
- [x] Mouse control panel honoured through the ROM's curve (2026-09-09)
- [x] Sound through the shared audio layer; heard on a Pi 4 (2026-09-13)
- [x] Same resolution list as the 68k engine, 16 MB frame buffer (2026-09-14)
- [x] Restart in place (2026-09-14)
- [x] `VM_CAN_ACCESS_UNALIGNED` for AArch64: not needed, the compiler already merges the byte accesses (2026-11-28)
- [x] `testppc`, the core alone with no ROM, in `patches/macemu/0017`: the decode cache against the plain loop on
      every vector, known answers from the architecture, random integer and FP streams whose digests
      `make -C tests/host check-ppc` pins (2026-11-28)
- [x] Interpreter fixes, upstream candidates, each red in `testppc` before it (`patches/macemu/0018`–`0025`): `mtfsb1`
      that never set its bit; `fctiw` rounding ties away from zero; `fmadd` rounded twice through software binary128,
      and the single fused forms through double; range invalidation that kept blocks stale; an uninitialised
      flight recorder and vector state; `spcflags` updates lost between threads; `tw`/`twi` not decoded (2026-11-28)
- [ ] The FP stream's digest equal on the board and the desktop (a PowerPC trace build running it before the
      Macintosh starts)
- [ ] Verify QuickDraw acceleration engages (`gfxaccel.cpp` is linked)
- [ ] **Milestone: Mac OS 8.6 installs from its CD onto an empty volume** (`scripts/run-cd.sh`), then the Mac OS 9 Finder
- [ ] A bottleneck study for `kpx_cpu` on the Pi 4, as done for the 68k engine; `Graf` is at 63% of a
      Power Mac 6100/60, and `Disk` fell from 4.72 to 3.08 between two runs (to reproduce first)
- [ ] Evaluate `jit68k`, the ROM's own 68k recompiler
- [ ] A PowerPC translator of our own, shaped like the 68k one, its harness and instruments first; `macemu-jit`'s
      read, not built ([plan](../notes/research/jit-ppc.md), 2026-11-28)
  - [x] The skeleton (`patches/macemu/0027`, desktop `OKAPIA_JIT_PPC=1`, card `jitppc true`): every form through
        its kpx handler from translated blocks; `testppc-jit` equal to the interpreter on every vector and both
        streams; 7.6.1 to the Finder and OkapiaBench's checks equal to the interpreter's (2026-11-28)
  - [x] First forms emitted (integer, compare with CR lazy in NZCV, branches, D-form loads and stores with the
        flag-free bank check): `testppc-jit` equal on 4,350 vectors and both streams; 7.6.1's OkapiaBench checks
        equal, 1.0–3.4× the interpreter on the processor tests that a 90 s run reaches (2026-11-28)
  - [x] Chaining, an inline lookup table for `bclr`/`bcctr`, a budget and `spcflags` read at backward transfers:
        all 96 OkapiaBench checks on 7.6.1 equal the interpreter's; processor 2.2×, Toolbox 3.1×, QuickDraw 2.4×,
        CoreMark 5.8×, `cpu_codegen` 0.06× (every invalidation forgets every translation) (2026-11-28)
  - [x] Coherence by source compare: an invalidation marks the blocks it touches (their entry patched to leave),
        compared with memory before they run again, retranslated in place when last emitted; `selfmod.txt` five
        cases more; 7.6.1 and 8.6 all checks equal, `cpu_codegen` 0.49× and 0.7× (from 0.07×), bounded by two
        instruction-cache syncs per rewrite on the host (2026-11-28)
  - [x] Test modes: `PPC_JIT_PARANOID`, `PPC_JIT_POISON=flags,scratch,shadow`, `PPC_JIT_IRQ`, `PPC_JIT_FLUSH`,
        `PPC_JIT_MARK`; the harness equal under each, OkapiaBench's checks equal on 7.6.1 under each and on 8.6
        under `IRQ` and `FLUSH`; `PARANOID` saw no code changed unannounced in 7.6.1 (2026-11-28)
  - [x] `jitppc` in the firmware's restart comparison: a change at a PowerPC restart resets the board, as `cpuppc`
        does (2026-11-28)
  - [x] The Circle host (Phase 2b): kernel `OKAPIA_JIT_PPC=1`, `jit_ppc_circle.cpp` (code memory and the 1 kHz
        seam by the clock), the 16 MB code arena shared with the 68k translator (`ExecMemArena()`,
        `execmem_circle.cpp`); the switches and test modes through `OKAPIA_JIT_PPC_ENV`. Under QEMU, 7.6.1 reaches
        the Finder with `jitppc true` and runs OkapiaBench further in the same time than the interpreter; in one
        image with `OKAPIA_JIT_ARM64=1`, a 68k Macintosh with `jit true` restarted into 7.6.1 with `jitppc true`
        hands its arena over, claimed once (2026-11-28)
  - [x] Under QEMU (Phase 2b): `JIT_PPC_SELFTEST` PASS (fresh emission with a chained loop and memory, a marked
        block, re-emission in place; `jit_ppc_circle.cpp`); `run-test.sh` on this engine with `jitppc true`; five
        in-place restarts with the free heap unchanged (604,882 KB each) and Shut Down from translated code, clean
        (2026-11-28)
  - [x] The boot menu's "JIT (PowerPC only)" box (2026-11-28)
  - [ ] Phase 3, coverage, in the order the interpreted-forms counter gives (`PPC_JIT_STATS`): every integer,
        CR, XER and load/store form Mac OS runs often is emitted, handler calls down from over 16 G to 0.12 G over a
        7.6.1 OkapiaBench run, FP arithmetic for the most part, translated since (Phase 4); the 68k emulator's side
        table not done
        ([progress](../notes/research/jit-ppc.md#phase-3--coverage)):
    - [x] The carry forms and every OE form of the add family: 7.6.1 3.71×, 8.6 3.98× the interpreter over
          OkapiaBench (2.78× and 3.57× before) (2026-11-28)
    - [x] Multiply and divide, kpx's answers for a zero divisor and `0x80000000 / −1`: 3.97× and 4.23× (2026-11-28)
    - [x] Shifts with six-bit amounts and `sraw`'s CA: 4.53× and 4.88× (2026-11-28)
    - [x] Indexed loads and stores, byte-reversed included: 5.95× and 6.63× (2026-11-28)
    - [x] The light handler call (only the pinned GPRs a C call clobbers, and the fields): 6.23× and 6.86× (2026-11-28)
    - [x] Sign extension, `cntlzw`, `andc`/`orc`/`eqv`/`nand`/`nor`: 7.28× and 7.76× (2026-11-28)
    - [x] `rlwimi`, `rlwnm`: 7.47× and 7.94× (2026-11-28)
    - [x] The condition register's moves and logic, kpx's nops (`sync`, `eieio`, `dcb*`): 7.71× and 8.03× (2026-11-28)
    - [x] `lmw`, `stmw`, `dcbz`, `lwarx`, `stwcx.`: 8.34× and 8.99× (2026-11-28)
    - [x] FP loads and stores, `lfs`/`stfs` conversions as kpx's: 8.43× and 9.10× (2026-11-28)
    - [x] `mfxer`, `mtxer`: 8.48× and 9.21× (2026-11-28)
  - [ ] Phase 4, the FPU ([progress](../notes/research/jit-ppc.md#phase-4--the-fpu)):
    - [x] FP vectors with the architecture's answers (`vectors/fpu.txt`, 28,102), and kpx's FPU bugs they showed
          fixed: NaN propagation and enabled exceptions (`0030`), `fnmadd`/`fnmsub` rounding (`0031`), the FPSCR moves
          (`0032`); the exception bits, FI and FR stay out by choice (2026-11-29)
    - [x] FPCR set where nothing set it: `0033` puts the host back to round to nearest when a CPU is made (a
          restart rounded in the last one's mode), `hal_circle.cpp` writes FPCR 0 at boot (FZ, DN and RMode are
          UNKNOWN after a reset) and logs what a board held if not 0 (2026-11-29)
    - [x] The arithmetic, `frsp`, `fctiw(z)`, `fcmpu`/`fcmpo`, the moves, `mffs`, `mtfsf`, FPRF lazy: FP 4.65× and
          4.54× the interpreter (2.0× and 1.9× before), all 8.84× and 9.49× (2026-11-29)
    - [x] FPRs cached in `d16`–`d31` within a block, written through: FP 8.46× and 8.46×, all 8.84× and 9.61×
          (2026-11-29)
  - [ ] Code quality, in the order the profile after Phase 4 gives
        ([reading](../notes/research/jit-ppc.md#where-the-time-goes-after-phase-4-2026-11-29)):
    - [x] CR liveness at exits: an exit to the block's own words that write the lazy field before reading it
          leaves the field unmade (`PPC_JIT_CRLIVE=0` makes it always). 102 `crlive_` vectors, each of seven wrong
          rules tried in the scan caught. Medians of four runs against four, 7.6.1 then 8.6: CoreMark +8 % and +9 %,
          Embench +12 % and +5 %, `cpu_sieve` +23 % and +31 %, `app_adpcm` and `app_jpeg_dec` +15 to +19 %;
          all timed tests +6 % and +1 %, no test slower beyond the runs' own spread (2026-11-29)
    - [x] Unpinned GPRs: a block keeps the one it reads most in w29 (x29, saved at entry, kept by C calls),
          loaded at the start of the first form that reads it and forgotten after any write not computed into
          it and after any handler call; a result computed into it stays there as well as in the file
          (`PPC_JIT_GCACHE=0` turns it off). 13 `gslot_` vectors; a write not seen, a missing load or the alias
          rule removed is caught. 8.6 measured alone, A-B-B-A, four runs each: CoreMark +16 % (14,800 to 17,200),
          all timed tests +2 to +3 % (59 of 75 faster); 7.6.1 beside 8.6: CoreMark +16 %, all +4 % (2026-11-29)
    - [x] The address check off the critical path: an access indexes the host base of guest 0 with the EA itself
          (`[x20, wEA, UXTW]`, rA directly when there is no displacement), the range check beside it on a predicted
          branch, the cold path running the access again on the routed offset. Seven wrong variants each caught by
          the memory vectors. Best of four runs against four, one System at a time on a shared machine: all timed
          tests +2 % and +3 %, CoreMark +13 % and +24 % (2026-11-30)
    - [x] CA liveness: a carry form whose CA the code after it writes before reading leaves XER.CA alone
          (`PPC_JIT_CALIVE=0` writes it always); 8 `calive_` vectors. On the M4, best of three against the build
          before, 9.2.2: `cpu_muldiv` and `app_adpcm` ×1.09, `app_jpeg_dec` ×1.07, all timed tests ×1.003, CoreMark
          within its spread ([designs, §6](../notes/research/ppc-jit-designs.md#6-second-reading-code-that-changes-and-what-else-to-take), 2026-12-12)
    - [x] A return stack: `bl` and `bctrl` push {host return address, guest PC} and call with `BL`/`BLR`, a `blr`
          that returns compares and returns with `RET`, so the host's return predictor works (`PPC_JIT_RSTACK=0`
          turns it off); 10 `rstack_` vectors. On the M4, best of three against CA liveness alone, 9.2.2: all timed
          tests 43.90 to 42.62 s (×1.03, 33 faster beyond the spread, none slower), `qd_windows` ×1.13, `qd_text`
          ×1.07 to ×1.11; 8.6: 43.85 to 42.57 s (×1.03, 34 faster, none slower), `qd_windows` ×1.12 (2026-12-12)
    - [x] Replicated dispatch (`0070`): a block that ends with `b` to a short block ending in `bctr` (a C switch's
          dispatch, its bounds test included) goes on with that block's words, so every case has its own copy of
          the indirect branch, as a threaded interpreter has (`PPC_JIT_TAIL=0` turns it off). One shared `BR` was
          predicted well or badly by where the blocks lay: `cpu_interp` took 3.31, 3.45 or 3.77 s by boot on the
          Pi 4, 13 % or 80 % mispredicted, and moved with block alignment alone. Pi 4, best of three:
          `cpu_interp` 3.33 to 1.43 s on 9.2.2, 2.04 to 1.42 s on 8.6, all timed tests ×0.996 and ×0.997,
          `cpu_stream` ×1.06 and ×1.03 in full runs, by boot and layout rather than the patch (its best runs
          equal), checksums identical; M4 within its spread. 3 `tail_` vectors,
          the one that rewrites the dispatch failing without the tails' invalidation
          ([reading](../notes/research/jit-ppc.md#cpu_interp-on-the-a72-placement-then-replicated-dispatch-2026-12-12), 2026-12-12)
    - [x] Four small forms (`0071`-`0074`), each behind a switch that gives the form before at `=0`: `rlwinm`
          inserting a field at its shift as `UBFIZ` (`PPC_JIT_UBFIZ`); the cached-GPR scan by the set bits of the
          unpinned GPRs read, same code in less translation time (`PPC_JIT_GSLOT_BITS`); `bcctr`/`bclr` right
          after `mtctr`/`mtlr` taking rS rather than reloading the file (`PPC_JIT_SPRFWD`); an integer update
          form's EA made in rA and the access through it (`PPC_JIT_UPDATE_EA`). Each mistake tried in them (a
          field one bit wide, rA for rS, an EA off by four, a store of rA itself) fails existing vectors. Pi 4,
          median of 5 rounds against all four off, 9.2.2 then 8.6: the four together, `cpu` tests ×0.97 and
          ×0.97, all tests ×0.98 and ×0.97; `cpu_codegen` ×0.86 and ×0.84 (gslot), `cpu_crc` ×0.88 (ubfiz),
          `cpu_interp` ×0.96 and ×0.92 (sprfwd), `cpu_stream` ×0.95 and ×0.96 (update EA); checksums equal. M4,
          median of 10: `cpu` tests ×0.97 and ×0.98, `cpu_stream` ×0.85 and ×0.82. A sixth tried with them, NanoKernel
          2's `sc` as a call and its `rfi` as the return, moved nothing on either host and was left out (2026-12-13)
    - [ ] CTR, LR and XER.CA in registers across a loop: no gain on the M3 (a `bdnz` loop runs as fast as one
          counted in a pinned GPR, 0.60 ns an iteration; CA costs only in carry chains, which the workloads do not
          have); to measure on a Pi 4 first ([reading](../notes/research/jit-ppc.md#where-the-time-goes-after-phase-4-2026-11-29)).
          CA in the host's C flag would share NZCV with the lazy CR
  - [x] The `cpuppc` pair translated (V2): 750 and 7400 run the same checks as the interpreter, with no time
        difference beyond the run order on 7.6.1 or 8.6. Neither System has Gestalt `ppcf`, so nothing takes a
        vector path, and the default stays a 7400
        ([reading](../notes/research/jit-ppc.md#phase-5--altivec-when-the-counter-shows-vector-forms-in-the-workloads-that-matter),
        2026-11-29)
  - [x] `lvx`, `lvxl`, `stvx`, `stvxl` inline (`0057`): Mac OS 9.2.2 runs its own AltiVec code, 695 M handler calls
        in one OkapiaBench run; on the M4, best of five, 74.6 to 71.5 s of tests, `qd_text` ×1.17 over five depths
        ([reading](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08), 2026-12-08)
  - [x] `vperm`, `vcmpequw`, `vcmpequw.` on NEON (`0058`): on the M4, best of five against `0057`, 70.4 to 69.7 s
        of tests, `qd_textedit` ×1.46 ([reading](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08), 2026-12-09)
  - [x] AltiVec's other integer forms on NEON (`0059`): 9.2.2 interpreted none of the forms it runs most;
        on the M4, best of five against `0058`, 69.9 to 69.3 s of tests, `qd_textedit` ×1.53
        ([reading](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08), 2026-12-09)
  - [ ] VRs kept in NEON registers within a block: the round trip through `regs.vr` costs about 2.2 ns a
        chained form
  - [x] NanoKernel 2's interrupt check gated by the generic counter (`0060`): it was a tenth of a 9.2.2 run,
        sampled; on the M4, best of five against `0059`, 67.9 to 66.6 s of tests, `tb_traps` ×1.56
        ([reading](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08), 2026-12-09)
  - [x] `PPC_JIT_PERFMAP` (`0061`): translated blocks named for a sampling profiler, by guest PC and by the
        routine's traceback name; 0057 to 0060 together, direct on the M4: 70.4 to 67.2 s of tests (×1.048)
        ([reading](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08), 2026-12-09)
  - [x] The range check of a load or store in two or three words when the low bound is 0 (`0062`): on the
        M4, best of five against `0061`, 65.8 to 65.3 s of tests, each run 2 s shorter, `qd_copybits` ×1.08
        ([reading](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08), 2026-12-10)
  - [ ] No range check at all: the direct window reserved with guard pages, a fault taken as the cold path
        (Blue's "fastmem"); the largest lever left in the executed path, and the Pi's too; planned as [the guest space](../notes/research/guest-space.md), SheepShaver's route first, with no fault
  - [ ] On a Pi 4: 7.6.1 and 8.6 to the Finder, OkapiaBench and Speedometer against the interpreter, the cache
        maintenance on real caches (`JIT_PPC_SELFTEST` there), free heap through restarts and the engine switch
  - [ ] The lockstep
- [x] A `cpuppc` preference, the guest's processor a 750 or a 7400 (default 7400): 7.6.1 boots with a 750 and
      OkapiaBench reads `cput 00000108`, its checks those of the 7400
      ([plan](../notes/research/jit-ppc.md#the-guests-processor-cpuppc), 2026-11-28)
- [x] The processor by System: `cpuppcauto` (default) presents a 604e, a G3 or a G4, the boot menu's **PowerPC
      CPU** chooses; every System from 7.5.3 to 9.2.2 starts on Auto
      ([matrix](#the-processor-it-presents), 2026-12-20)
- [x] Mac OS 9 on the NanoKernel 2 route with a 750: 9.0.4, 9.1 and 9.2.2 to the Finder, interpreted and
      translated; AltiVec illegal there without AltiVec (`0076`), and the 7400 no longer forced
      ([matrix](#the-processor-it-presents), 2026-12-21). OkapiaBench on 9.2.2, interpreted, one run each on the
      desktop: 604e, 750 and 7400 within 1 % of each other on every family (processor 43.9, 43.7,
      44.0 s), as expected of one interpreter; Gestalt `cput` 109, 108, 10c and `ppcf` 3, 3, 3b. The 7400's
      checksums differ from the two others' on `cqd_convert` and `qd_text@32`, where Mac OS takes its AltiVec
      paths ([to confirm](../project/known-issues.md))
- [x] Boot-finished signal: `Macintosh idle` from the ROM's `SynchIdleTime` patch, `IdlePatchReport()` saying
      whether it went in (2026-11-28)
- [x] A boot from a New World ROM file, nothing supplied: Mac OS 8.6 from its own `Mac OS ROM` 1.4, the 8.5 CD from
      its 1.1.2 (2026-12-03)
- [x] The same from an HFS+ volume: a Mac OS 8.5 install yields its 1.1.2 and the engine takes it (desktop host,
      2026-12-03)
- [x] The retail CDs of 8.5, 8.6, 9.0, 9.1 and 9.2.2 install onto a blank volume, scripted and headless, JIT on; each
      installer puts its CD's ROM file (9.2.2's update: 8.7), and each installed disk starts on it to the Setup
      Assistant. A matrix of 46 ROM files against 12 volumes: every volume starts on its own file, and Mac OS refuses
      most foreign pairs itself; kernel 2.05 (1.7.1, 1.8.1) starts nothing (desktop host, 2026-12-06,
      [matrix](../notes/research/macos9-nanokernel2.md#the-rom-and-system-matrix-the-retail-installers-probe-2026-12-05-to-06))
- [ ] A second entry into the engine without a board reset (see [Startup and shutdown](startup-and-shutdown.md))
- [x] Mac OS 9.0 to 9.2.2 on their own ROM file: Apple's NanoKernel 2 run as is behind its Trampoline and a fake
      Open Firmware ([study](../notes/research/macos9-nanokernel2.md)); the stage in the engine's own process, one
      path on both hosts, to the Finder on the desktop and under QEMU `raspi3b` (2026-12-07,
      [on the Pi](../notes/research/nk2-on-pi.md))
- [x] Mac OS 8.6 and 9.2.2 completed [Speedometer on Pi 4](../contributing/benchmarks.md#results) with
      interpreter and JIT (2026-12-14).
- [ ] Check NanoKernel 2 sound, Restart and input on Pi 4, test 9.0 and 9.1 on that board and validate Pi 5.

## Pitfalls

- **A processor the Macintosh is told about must behave as that processor where the system probes it.** NanoKernel 2
  learns AltiVec by executing it and Mac OS by asking Gestalt; when the two disagree, the kernel keeps vector state
  for a task the 68k emulator has no page for, and Mac OS 9 loops in its boot on a black screen. Found with
  watchpoints on the guest's loads (the kernel's `ProcessorInfo` copy at KDP+0xf20, Gestalt's `ppcf`, the
  emulator's context at EDP+0x4d8) and lies to one reader at a time: the reader whose lie fixes the boot is the
  culprit. Still unlike a real one: SPR 0 (the 601's MQ) answers on every processor, so the kernel's flags say MQ on
  a G3 and a G4 too; harmless so far.
- **`vm_do_get_real_address` stays one window, inline.** A bank, device or route added to the routing goes into
  `vm_do_get_real_address_routed` (`vm.hpp`, `0075`), never into the inline function, and `VmDirectWindow()`
  (`main_okapia.cpp`) must leave it outside the window: an address the window covers never reaches the routing, so a
  bank placed inside it is silently bypassed. Check the inlining after such a change (`lldb` → `disassemble` of a
  `lwz` handler, `execute_loadstore<…, true, 4, true, false>`: no `bl`, one `stp` of FP and LR): the routing out of
  line on every access cost the interpreter 40 % of its speed on 8.6 before anyone looked (2026-12-13).
  Or count, without running anything: `objdump -dr` of `cpu_ppc-execute.o` has no `BRANCH26` to
  `vm_do_get_real_address` (`0048`: none; `0049`: 82; calls to `_routed` are the cold path). The translator does not
  show it (its loads and stores have their own windows): measure with `jitppc false`, OkapiaBench's `cpu_` tests
  against a kept run and SheepShaver upstream ([Benchmarks](../contributing/benchmarks.md#okapiabench-on-the-powerpc-accessor-before-and-after-0075-the-m3-2026-12-13)).
  `jit-test`'s `testppc` sets the window as a port does; `PPC_TEST_ROUTED=1 make -C tests/host check-ppc` runs the
  vectors through the routing instead.
- **The interpreter's loop runs its per-block hooks at every block**: `usb_shim_hook_at` as a call that returned at
  once was 4 % of 8.6's interpreted time and 7 % of 9.2.2's; `0075` makes its route and range tests at the call.
  Anything added beside it (`ppc-cpu.cpp`, the `pdi_execute` loop) wants its tests inline too.
- **NanoKernel 2's interrupt check runs a million times a second** in 9.2.2's system code: every `rfi` and `mtmsr`
  that leaves EE on calls `nk2_check_decrementer`. Anything added to it costs at that rate; three clock reads were
  a tenth of the run. Its gate (`0060`) must open at the decrementer's deadline, not only every 20 us: a gate that
  ignored it stretched every short Time Manager wait, and the boot reached the Finder at Ticks 539 instead of 372
  while the tests did not move. Judge a change there by each run's wall time as well as the tests' (2026-12-09).
  The translator copies that gate for `rfi` and `mtmsr` (`0066`): a change to the gate in `nk2_check_decrementer`
  is a change to `emit_nk2_gate` too.
- **jit-test never runs the NanoKernel 2 route's memory path.** Its RAM sits at `0x10000000`, a low bound, and
  `nk2_version` is 0 outside one test: a change to what `guest_low() == 0` emits passes every vector without
  being run. Prove it with a 9.2.2 boot and a mutant that must break it (`0062`, 2026-12-10). The harness's stubs
  (`nk2_stubs.cpp`) also need every symbol `ppc-execute.cpp` gains, or the three test builds fail to link and a
  vector loop over missing binaries reports no failure.
- **In kpx's decode loop, `entry` is `execute()`'s argument, not the block's start** (`bi->pc` is). Taking one for
  the other made every block after a run's entry inverted for range invalidation, and 7.6.1 ran stale code at once
  (`patches/macemu/0021`, 2026-11-28). A change to the decode cache is judged by `testppc` and by a desktop boot
  running OkapiaBench, never by `testppc` alone.
- **The Time global reads `0xffffffff` early in 7.6.1's boot** until the host's next one-second write: a Macintosh
  fast enough (the translator) starts OkapiaBench inside that window and its header says `2040-02-06 06:28:15`.
  Not a translation fault; the checks are unaffected (2026-11-28).
- **A New World ROM file is not a key to every System of its range.** Retail Mac OS 8.1 (January 1998) predates the
  iMac; with file 1.1, the iMac's own, it stops at Ticks 9 on an illegal instruction, before any disk is read, and with
  1.6 at "Welcome to Mac OS" — while 8.6 starts on 1.1 (2026-12-03). Upstream's own note says as much
  (`emul_op.cpp`, `7cc1bbc7`: "original iMac had a NewWorld ROM compatible system"). The pair that works is the one a
  real Mac shipped: a System and the file in its own System Folder.
- **The identity chooses the sound driver.** The Sound Manager opens the `sdev` component of the machine it is told
  it runs on, not the first one registered. Upstream renames the System's `sing` to `awgc` because its 9500 identity
  expects AWACS on Grand Central; under the iMac identity (`newworld_is_imac()`, a New World "Mac OS ROM" with its boxFlag
  `0x190` kept) 8.5 registers that `awgc` and never opens it, but opens `awac`, the Heathrow AWACS singer. Patch
  0052 then sends `awac`'s code to SheepShaver's dispatch too, and 8.5 on ROM 1.1.2 has sound (2026-12-03). Two
  traps on the way: the NanoKernel 2 route's list of unpatched resources (`nk2_unpatched_rsrc`, patch 0052; it undoes `thng`/`sift -16497`, upstream's sound
  patch) silenced 8.5 until it was limited to that route; and the same identity is what makes the 8.5 installer put a
  "Mac OS ROM" on the disk, which the 9500 identity never does.
- **One identity per ROM kind, not one for all.** Upstream tells every ROM it accepts that it is a Power Macintosh
  9500 (UniversalInfo and boxFlag `0x3d`, device tree "Power Macintosh"). Okapia keeps that for the Power Macintosh
  ROM file only; a New World "Mac OS ROM" on SheepShaver's route (NanoKernel 1, 8.5 to 9.0.4) gets the iMac it was
  made for (`newworld_is_imac()` in `main_okapia.cpp`), and the NanoKernel 2
  route keeps its own. Before it was the default, an 8.6 install from a CD under the 9500 identity left no "Mac OS
  ROM" on the disk, which then started on the 9500's ROM file (2026-12-03). 8.5 on 1.1.2 and 8.6 on its CD's file
  reach the Finder under it (4 s and 8 s, desktop host).
- **An HFS+ System is invisible to libhfs.** On a volume the 8.5+ installer wrote, libhfs mounts the HFS wrapper and
  finds its stub System Folder, with no `tbxi`: without the HFS+ reader the engine falls back to `rom` with "no Mac
  OS ROM in its System Folder", which reads like a volume installed on an older Mac.
- **The ROM is loaded after the volumes are prepared**, because the startup volume may be where it comes from
  (`kernel_ppc.cpp`). Nothing before `CardPrepareVolumes()` may assume a ROM is in place.

- **`SheepMem::Init()` before loading the ROM and before `InitAll()`.** `ThunksInit()` inside `InitAll()` allocates
  in that area; with `base` left at zero the native thunks the ROM calls went into Low Memory silently, and the
  nanokernel lost itself three instructions later. Upstream calls it three lines before loading the ROM
  (`main_unix.cpp:1142`).
- **An interpreter's decode cache goes stale exactly like an icache.** `MakeExecutable()` looked like nothing to
  do; kpx_cpu keys decoded instructions by address, so code loaded over addresses decoded before runs as its
  predecessor. Upstream flushes (`main_unix.cpp:1473`), ROM excepted. Symptom, read backwards: the Mac idles
  forever on the question-mark floppy (no code loaded) and falls apart fifteen seconds into starting a System
  (nothing but code loading).
- **Globals set in the same breath as `VMBaseDiff`**: `Mac2HostAddr()` consults the bounds, so between the two a
  guest address translates to the stray page — setting them a few lines later put `ROMBaseHost` inside a 4 KB
  array and `DecodeROM` wrote 4 MB into it.
- **FPCR belongs to the core, not to the CPU object.** kpx's interpreter and translator compute in the host's
  FPCR; kpx writes its rounding mode only when an FPSCR move changes RN, and nothing wrote FZ or DN at all. A
  restart's new `powerpc_cpu` set FPSCR to 0 and kept the old mode (`0033`, `testppc --restart-rounding`), and on
  a board FZ set by chance would flush every denormal to zero (`hal_circle.cpp` now writes FPCR at boot). The
  translator's FPR cache in `d16`–`d31` also relies on Circle saving q0–q31 on IRQ, which `sysconfig.h` turns on
  for GCC 12 and later (2026-11-29).
- **kpx's AltiVec routines wrote `vD` while still reading it as a source.** `execute_vector_merge`
  (`ppc-execute.cpp:1642` before the patch), the packs, unpack-high, `vsldoi`/`vslo`/`vsro` and `vperm` (`:1906`) took `vD` by
  reference and filled it element by element, so `vmrghb v17,v0,v17` read element 1 after writing it. Mac OS 9.2.2
  unpacks its text colour that way in its anti-aliased text blender (AltiVec code in RAM, 32 bpp only,
  `0x37de54` in a 2026-12-02 boot): every partly covered pixel of white text on a highlight came out blended toward black, as
  if the colour were black; full-coverage pixels, stored with `stw`, stayed white. Black text on grey hid it. 7.6.1
  and 8.6 never take a vector path (no Gestalt `ppcf`), which is why nothing showed it before 9.x. The
  translator sends AltiVec to the interpreter, so it had the bug too. Fixed by `0045` (each result built in a
  local register); `jit-test/vectors/altivec.txt` (2026-12-03).
- **SheepShaver's LocalTalk patches covered `'ltlk'` 0 alone.** The Mac OS Setup Assistant of 8.5 and 9.1 stopped at
  "looking for network devices": its search also loads `'ltlk'` 2, the same driver for the other serial port, whose
  speed test divides by the time it measures for `4 × TimeDBRA` DBRAs (`mulu #4000` then `divu d5`, an "error of type 4"
  as `TimeDBRA` is upstream's fake 100, or 0 on the NK2 route), and which, given a `TimeDBRA` large enough to measure,
  waits for ever for the SCC SheepShaver does not have (`tst.b $3a6(a2); bne.s`, the Mac frozen, the processor
  either in that loop or idle). `0046` sends every `'ltlk'` through the patterns, which pick the code; `'ltlk'` 10 and
  11 match none. Found with the zero-divide trap and the stall sampler
  ([Testing](../contributing/testing-and-debugging.md#the-powerpc-diagnostics-stall-sampler-zero-divide-trap-and-the-nanokernel-2-route), 2026-12-03).
- **`ExitAll()` hangs after `exit_emul_ppc()`** — see [Startup and shutdown](startup-and-shutdown.md).
- **A symbol the PowerPC half references cannot be defined in the shared half** — see
  [Architecture](../project/architecture.md#what-exists-once-and-what-exists-twice).
- **The Basilisk ROM check does not apply**: the `0x067C` word and the leading checksum are 68k properties;
  PowerPC ROMs are identified by the nanokernel string (`rom_patches.cpp:682-694`), six accepted.
- **A New World file is called usable before the engine sees it.** `src/common/okapia_rom.cpp:60-72` and
  `scripts/check-rom.py` identify New World files without verifying the ROM and System pair. The legacy
  `PatchROM()` path rejects NanoKernel 2. Okapia can instead run Apple’s Trampoline when the matching file
  is on the startup volume. The [installer matrix](../notes/research/macos9-nanokernel2.md#the-rom-and-system-matrix-the-retail-installers-probe-2026-12-05-to-06)
  documents the tested pairs and failures.
- **`set -o pipefail` with `strings f | grep -q pattern`** answers "no" when the pattern is there: `grep -q` exits
  early, `strings` dies of SIGPIPE, and that is the pipeline's status. Use `grep -qa` on the file.
- **A process whose every slice ends inside a tick is charged no time** (Mac OS 8.5 to 9.2.2). The Process Manager
  adds the whole Ticks since the last switch to the outgoing process's `processActiveTime`, and Mac OS
  Install loops on `EventAvail` and `GetProcessInformation` until its Installer Engine's is non-zero before sending it
  `odoc` and the work. Under the translator, with a disk that answers 4 MB in about a millisecond, every slice of the
  Engine ended inside a tick: millions of polls, and "Customized Installation…" never opened. Ticks keep pace with
  `Microseconds` through I/O (no interrupt is lost); the work is simply shorter than a tick. `patches/macemu/0047`
  charges such a slice one tick, once (2026-12-04: 4/4 opened, the control stalled 1 in 2). A loaded host slows the
  translator and hides the race: judge a fix and its control in the same run, side by side.
  The code differs by release: 68k `'scod'` -16465 with the last-switch Ticks at A5-$4A8 (8.5, 8.6) or A5-$57E
  (9.0), then native PowerPC loaded by the Code Fragment Manager from the System's data fork (9.1) or the ROM file
  (9.2.2), which no resource load shows: that one is found in RAM at the first idle.
- **SheepShaver's route went through the translator's slow path for the 68k emulator's own state** (to 2026-12-11).
  The ROM's 68k emulator reads its registers and dispatch state at `0x68fff000` (`LA_EmulatorData`), beside Kernel
  Data at `0x68ffe000`, at every 68k instruction; `vm.hpp` serves both from `gKernelBank`, and the low-memory globals
  from `gZeroPage`, on every route. The translator's stubs had windows for them on the NanoKernel 2 route only: on
  SheepShaver's (7.5.2 to 9.0.4) each such load or store called `mem_cold_offset` and `vm_do_get_real_address`, 7.4 %
  of a Pi 4 under 8.6's `qd_scroll`. `patches/macemu/0064`. Counted with the kernel's `OKAPIA_PPC_DIAGNOSTICS=1` under
  QEMU ([Testing](../contributing/testing-and-debugging.md)): counts, unlike times, are the board's there.
- **An interrupt SheepShaver cannot take yet was lost.** `TriggerInterrupt()` is an edge; `HandleInterrupt()` returned
  without a trace under a nested interrupt (`XLM_IRQ_NEST`), with native code on the nanokernel's stack, or in an
  EMUL_OP under a raised 68k mask, while the source stayed in `InterruptFlags` and merged with the next one. Mac OS 8.6
  at idle counted 41 Ticks a second; a 3.5 s pause lasted 4.66 s. `patches/macemu/0048` asks again in those three
  paths while a flag is pending, as Basilisk II's 68k core does when the mask falls (`MakeFromSR`): 61 Ticks a second.
  Measure Ticks with the `perfreport true` preference, never with a stopwatch on a loaded host.
- **The NanoKernel 2 route's sound DMA moved at the VBL only** (9.0 to 9.2.2 on their own ROM, emulated Burgundy and
  DBDMA in `burgundy.cpp`, patch 0051). Its poll let one call in 64 through, a filter written for a
  call per instruction; it is called from the interrupt check, about 1 kHz, so the DMA ran in bursts of 12 to 17 ms.
  9.0's ring is 24 ms in two halves: a burst passed both half-ring interrupts, they coalesced, and the DMA met an
  unflipped STOP — 9.0 sounded chopped, 9.1 and 9.2.2 lost 22 ms every other buffer of a synchronous sound. The
  filter is gone (2026-12-05: tones whole on 9.0, 9.1, 9.2.2). Two older measures stay because they still measure:
  `snd_prime`'s 90 ms lead (CoreAudio holes per 75 s session: 45 with none, 1–2 at 30 ms, 0 at 90) and
  the DMA interrupt held until the driver's clear (without it sounds are cut). SheepShaver's own
  route (8.x, any ROM file) plays through its sound component, not this chip, and needs neither. `OKAPIA_DIAG_SND_TRACE=<n>`
  prints the DMA's timeline (a diagnostics build). 9.0's ROM loads its PIH level table through `r5`, not `r25`: a Heathrow graft that
  matched only `r25` booted 9.0 to the Finder with no sound after the chime.
- **kpx never raised FP-unavailable, and NanoKernel 2 switches the FPU lazily.** At a task switch the kernel saves the
  outgoing task's FPRs only if its MSR[FP] is set, clears the bit, and restores the incoming task's FPRs in its 0x800
  handler, at that task's first FPU instruction. Without the exception a task computed with another task's FPRs:
  OkapiaBench's `fp_matrix`, `fp_whet`, `fp_fft` and `app_raytrace` gave a different check from run to run on 9.0 to
  9.2.2, interpreted or translated, and stable ones on 8.x (SheepShaver's route has no such kernel). Patch
  0049 raises it (2026-12-06): the interpreter runs a decoded block that holds an FPU instruction by single steps
  while MSR[FP] is clear; the translator ends a block before its first FPU instruction, so that one opens a block and
  is tested at its entry. Two wrong forms cost dearly: testing a whole translated block slowed everything tenfold
  (its FPU code past a branch never ran, so MSR[FP] never came on), and a split before every FPU instruction rather
  than the first made the FPU tests three times slower. Apple's Trampoline uses the FPU without setting MSR[FP]: Open
  Firmware starts a client with it set, and the synthetic one (`open_firmware.cpp`, patch 0050) does too. `make -C tests/host check-ppc` holds the
  exception to each build (`testppc --fp-unavailable`).
- **The translator's table is a build constant.** `PPC_JIT_BLOCK_BITS` sizes it: 2^16 translations by default, which
  the Pi keeps because its 16 MB code arena is shared with the 68k translator, and 2^18 on the desktop
  (`src/hosts/desktop/Makefile`), because the NanoKernel 2 route makes about 118,000 on the way to the Finder. The code
  arena grows with the table (`PPC_JIT_CODE_SIZE`, patch 0027).
- **The block table's hash must scatter neighbours.** It probes linearly, and `(pc >> 2) ^ (pc >> 18)` put
  consecutive PCs in consecutive slots: translations ran together in long clusters, and a lookup of a PC with no
  block walked to the end of one. An invalidation looks up every word from 63 before its range to its end (71 for
  an `icbi`'s 32 bytes), so `cpu_codegen` (write four instructions, `MakeDataExecutable`, call, 300,000 times) spent
  its time in `block_find`, the more the fuller the table since the last flush: on 9.2.2, ×2.4 between runs of the
  same binary (4.75 to 11.46 s at `SCALE=30`), with 92,000 translations live. A Fibonacci hash (patch 0027,
  2026-12-11) holds it at 4.7 to 4.9 s, and on the M4's 9.2.2 bench takes back what step 4 of the guest space
  seemed to cost (0.169 to 0.155 s, 0.156 before it): where the test's buffer fell against the clusters, not the
  guest space.
- **A mark writes code only when an exit is linked to the block** (patch 0027, 2026-12-11). A block's code is
  reached by the loop, which tests `marked`, by the lookup table, and by exits linked to it; `linked_in` records
  the last, once per generation. With none, a mark takes the lookup table's entry away and writes nothing: no write
  window, no instruction-cache clean. Patching the entry each time cost `cpu_codegen` three host cache syncs a round
  (the mark, the translation, the entry put back) and six W^X switches: on the M4, 517 ns a round against Blue's
  150. The invalidation's lookup also passes 64-byte stretches `code_bits` lacks (16 lookups at most for an `icbi`
  where no other code lies near, from 71), and `logic_imm32` is constant time (7% of the test went to its search).
  On the M4, 9.2.2 at `SCALE=30`, best of five alternated: 4.49 to 2.62 s (×1.71, about 290 ns a round), the
  checksum unchanged; in the whole bench, three runs each, 0.153 to 0.092 s (9.2.2) and 0.142 to 0.086 s (8.6),
  no other test past the spread, every checksum equal: from ×0.30 of Blue's speed to ×0.5. What is left is the
  host's: a translation's instruction-cache sync and the first run of the code it made cost about 150 ns on the M4
  however it is done (`sys_icache_invalidate` or `dc cvau`/`ic ivau` inline, measured apart), Blue's whole round.
  Blue's documentation says rewritten code runs 16 times again before it is translated; we have no such
  count, and it would pay only here: the 68k OkapiaBench (the 68k emulator generating PowerPC code) retranslates 338
  changed blocks on 9.2.2 and 6 on 8.6, against 160,000-170,000 marks that find the source equal
  ([designs, §6](../notes/research/ppc-jit-designs.md#6-second-reading-code-that-changes-and-what-else-to-take)). A new `selfmod.txt` case returns through the table into a block
  rewritten every other call. **Keep it true**: anything new that keeps a host pointer into a block's code (an
  inline cache, a return predictor) must set `linked_in` or be cleared by `mark_block`, or it runs stale code.
  The return stack keeps such pointers and holds the rule another way: each points at the word after a call, a static
  exit to the next PC whose target a mark patches like any linked exit, and nothing is translated again or flushed but
  from the loop, after every exit has emptied the stack (`rs_to_frame`).
- **The return stack guesses, and each wrong guess costs time, not correctness** (2026-12-12). Its first version
  made `cpu_codegen` ×0.89 and `tb_events` ×0.92 slower on 8.6. What fixed it, each to keep:
  - A miss leaves out of line, through the shared `return_miss`: inline, it doubled every block ending in `blr`,
    and `cpu_codegen` translates one 300,000 times.
  - `blrl` does not push: the ROM jumps with `mtlr; blrl` (`0x20300c20` on 9.2.2), and the pair it left made the
    next return miss.
  - A `blr` whose LR was computed or loaded from a table before it (`lr_computed`: the 68k emulator's `rlwimi;
    mtlr; blr` dispatch) is a jump through the lookup table; as a return it missed 395 million times a run. Its scan
    reads the block and 16 words before it, never past pc's page, and only when the block has an `mtlr`: a wider
    one cost `cpu_codegen` 10 %.
  - The exit to the loop is `BR x30`, not `RET`: translated `BL`s leave predictor entries no `RET` pops.
  `PPC_JIT_STATS` counts returns, misses, pushes, full windows and misses on an empty stack (`rstack=` in its line).
- **A ROM patch site not found stops SheepShaver's route, not the NanoKernel 2 route.** `PatchROM` tries every site;
  one it misses writes to `ROM_PATCH_SCRATCH` and is logged (`ROM patch site missed at rom_patches.cpp:<line>`). On
  NanoKernel 1 (8.x, any ROM file) a single miss then fails the start, as upstream's early returns did. The
  NanoKernel 2 route expects some: 13 on 9.0, 14 on 9.1, 15 on 9.2.2 (2026-12-06), sites of code the ROM 6.x/7.x/8.x
  file no longer has. The whole-image search that finds a moved site stays on every route: the 8.5 CD's ROM 1.1.2
  needs it for two (patch 0052).

## Development notes

- **2026-09-04** — Integration study. The fixed-address obstacle dissolves on bare metal; the interpreter is the
  only real risk. `test-powerpc.cpp` cannot be used as-is: it compares against a results file produced on a real
  PowerPC, behind a dead wiki link, and does not compile interpreter-only.
- **2026-09-05** — Third parties already measured this configuration (kanjitalk755 fork, interpreted, Mac OS
  9.0.4, Speedometer 4, Quadra 605 = 1.00): Pi 4 overall 4.32, Pi 5 8.86, against 14.3 for an x86 desktop with
  JIT. The "gate" of Phase 19 became a confirmation. Reported by others under Linux: cite, never present as ours.
- **2026-09-05** — The boot stopped with the timebase read counter at 3: a stop, not slowness — `SheepMem::Init()`
  missing. Then the 7.6 boot fell apart on a `bctr` with `CTR = 0` in CFM glue: the stale decode cache.
- **2026-09-07** — Chain boot replaced by the merged image.
- **2026-09-13** — Pi 4 Speedometer after the first performance changes: benchmark average 5.17 → 11.08, CPU
  1.24 → 2.96 (95% of a Power Mac 6100/60).
- **2026-11-30** — Study of Mac OS 9.1 to 9.2.2. The 44 New World files were compared with `rom_patches.cpp`, and
  five of them booted. Classic and Blue show that the barrier is the NanoKernel 2 interface, not an MMU
  ([Mac OS 9.1 to 9.2.2](../notes/research/macos9-nanokernel2.md)).
- **2026-12-01** — 9.1's CD stops on MPLibrary, a bare façade on NanoKernel 2's `sc` calls. A probe outside the tree
  ran Apple's NanoKernel 2.21 from ROM 6.1 under kpx with no MMU, as far as 9.1's `boot` 3; the Trampoline's parcels
  are the next blocker ([probe](../notes/research/macos9-nanokernel2.md#apples-nanokernel-221-under-kpx-the-probe)).
- **2026-12-01** — Apple's Trampoline ran behind a fake Open Firmware (a dozen client services); its device tree and
  tables, grafted at their own logical addresses, and a Heathrow interrupt model let every ROM-start library of 9.1
  initialise ([hybrid](../notes/research/macos9-nanokernel2.md#apples-trampoline-behind-a-fake-open-firmware-probe-2026-12-01)).
- **2026-12-01** — On that hybrid, 9.1's CD reaches the Finder, after three fixes: SheepShaver's fake SCSI Manager now
  reports its result in the parameter block, a placeholder fills the null hook ROM 6.1's USB shims chain onto, and
  `NQDMisc` refuses a null TVECT. The screen still goes through Apple's offscreen driver
  ([Finder](../notes/research/macos9-nanokernel2.md#91-at-the-finder-probe-2026-12-01)).
- **2026-12-02** — 9.1's screen goes through SheepShaver's own video driver, in 1280×800. The blocker was
  "Patch driver install routine", which on ROM 6.1 replaces the ROM's own driver installer; the probe runs both. Every
  SheepShaver patch on that route was inventoried: 13 ROM patch sites and 3 resource patches are enough to reach the
  Finder ([video and inventory](../notes/research/macos9-nanokernel2.md#the-video-and-sheepshavers-patches-probe-2026-12-02)).
- **2026-12-02** — 9.1 in use on the probe's route, installed from its CD onto a disk and booted from it: input
  through a 60 Hz VBL task doing `OP_IRQ`'s work, Shut Down and Restart through Cuda's power commands, the shared
  folder, sound through 9.1's own driver on a modelled Burgundy, and no startup-disk wait (PRAM patch back, boot
  nodes StartLib recognises). As experiments, the jit-ppc translator and a boot-time fast clock bring the installed
  disk to the Finder in 9 s ([in use](../notes/research/macos9-nanokernel2.md#91-in-use-input-power-sound-startup-disk-probe-2026-12-02),
  [speed](../notes/research/macos9-nanokernel2.md#speed-the-jit-and-a-fast-start-experiments-2026-12-02)).
- **2026-12-07** — The Trampoline stage moved from a child process into the engine's own process, before `InitAll`, on
  a CPU of its own, with everything it touched put back after it (patch 0050): one path on both hosts, and the
  NanoKernel 2 route on the Pi. The volume's own ROM comes first on the Pi too. The state the Mac's first instruction
  meets is the same after a stage and from the cache, checked by hash on the desktop and under QEMU
  ([on the Pi](../notes/research/nk2-on-pi.md)).
- **2026-12-13** — Why the interpreter trailed upstream SheepShaver's on 8.6 (Speedometer `CPU` 21.4 against 36.9 on
  the M4): `sample` of both on the same card put a quarter of Okapia's engine thread in an out-of-line
  `vm_do_get_real_address` that upstream inlines as one add, and the disassembly of `lwz` showed the call and its
  frames. Not the flags, the CPU model or the FPU patches. `0075`'s direct window: `CPU` 17.1 → 27.8 on the M3,
  upstream 28.7 ([Benchmarks](../contributing/benchmarks.md#mac-os-86-powerpc-engine)). OkapiaBench's `cpu_` agrees:
  66.7 s → 46.2 s, upstream 44.0 s, 45.8 s on 2026-11-28 before `0049` took the accessor out of line; the
  translator, 22.6 s either way. Missed for a week because every OkapiaBench PowerPC run since `0049` was translated
  and none had an upstream row.

## References

- `SheepShaver/src/rom_patches.cpp:148-199`, `:674-694`, `:728`; `emul_op.cpp:286`, `:426-434`;
  `kpx_cpu/src/cpu/vm.hpp:27`, `:192-218`; `kpx_cpu/src/cpu/ppc/ppc-cpu.cpp:619-700`;
  `Unix/main_unix.cpp:183-189`, `:1011-1140`, `:1473`; `Unix/configure.ac:1580-1618`
- [infinite-mac study](../notes/research/infinite-mac.md), [PowerPC mouse note](../notes/dev/2026-09-09-powerpc-mouse.md),
  [Mac OS 9.1 to 9.2.2](../notes/research/macos9-nanokernel2.md)
