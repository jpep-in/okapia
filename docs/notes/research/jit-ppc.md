# A PowerPC JIT for Okapia

> Study and plan of 2026-11-28, revised the same day after a review against the code. Question: is there a
> PowerPC → AArch64 JIT for SheepShaver or elsewhere worth taking, or should Okapia do for the PowerPC what it did
> for the 68k? Sources: `kpx_cpu` in `external/macemu` (Okapia's patches applied), `rcarmo/macemu-jit` in
> `external/macemu-jit` (pinned `ba4a541`) and its published pages, the 68k study ([68k JIT](jit-68k.md)), the 68k
> translator (`patches/macemu/0012`) and the harness beside it in the macemu clone `MACEMU_CLONE` names
> (`scripts/build-native-basilisk.sh:23`; branch `jit-aarch64`, `BasiliskII/jit-test/`: "the clone" below),
> OkapiaBench's runs of 2026-11-27
> ([Benchmarks](../../contributing/benchmarks.md#okapiabench-2-on-the-macbook-pro-m4-both-engines-2026-11-27)).
> Below, `kpx_cpu/` is `external/macemu/SheepShaver/src/kpx_cpu/` and `SS/` is `external/macemu/SheepShaver/src/`.
> Status boxes for this work live on the [PowerPC engine](../../topics/engine-powerpc.md#status) page.

## Verdict

- **Two PowerPC → AArch64 JITs exist for SheepShaver.** This survey found one, and missed the second until
  2026-12-06:
  - **`macemu-jit`'s does not pay.** Its only figure is 1.889× *slower* than the interpreter, on a loop of five
    integer instructions and a `bdnz` run outside Mac OS
    ([result of 2026-08-02](https://github.com/rcarmo/macemu-jit/blob/master/SheepShaver/docs/AARCH64_JIT_BENCHMARK_RESULT_20260802.md)).
    That is its ordinary speed, not an instrumented mode: the back edge returns to C and the register cache is off
    in a block that holds a `bc`. It boots the Old World desktop and was never timed on work inside the guest.
  - **PocketShaver's pays, on macOS.** It is an AArch64 target for kpx's own dyngen frame, since 2026-07-03, built
    for Mac Catalyst only ([PocketShaver's translator](#pocketshavers-translator-read-2026-12-06)). ShapeShiftShaver
    measures it 1.4× (FP) to 4.8× (`BlockMoveData`) faster than its interpreter. It does not change the plan below: its gain comes from chaining and
    inline memory, and its register model is the one our own profile measured as the cost.
- **No other one can be grafted**: the PowerPC → AArch64 translators in production serve game consoles (Dolphin's
  for the GameCube and Wii) or a whole machine (QEMU's TCG); they are to be read, not taken.
- **Route A is read, not built.** `macemu-jit`'s translator uses a guest address as a host address
  (`ppc-jit.cpp:49-50`, `:744`). Okapia banks Low Memory, Kernel Data and strays (`kpx_cpu/src/cpu/vm.hpp:207-232`),
  so building it on our tree means rewriting its memory paths, dispatch and seam: the parts that decide speed. A
  timing would measure our rewrite, not its design. Its limits are in its code:
  - backward branches never chained (`ppc-jit.cpp:966-970`);
  - the register cache refused in any block with a `bc` (`:3909`) and flushed before every guest-memory instruction
    (`:789`, `ra_flush_all`).
  The 68k route A gave parity for the same reasons
  ([68k JIT](jit-68k.md#after-the-escalation-fix-2026-11-14-parity-not-a-gain)); route G skipped its step 0 and paid
  ([Emu68](emu68.md#route-g-an-emu68-shaped-jit-for-okapia)).
- **The route that paid for the 68k is the plan**: a translator of our own beside the interpreter, shaped like
  `patches/macemu/0012` — registers pinned across blocks, the host's flags for one lazy CR field, blocks chained
  directly, a return table and a budget, coherence by epoch and source compare, loads and stores inline through
  Okapia's banked memory, and every form it does not know run by the interpreter's handler on the same register
  file. `kpx_cpu`'s `PPC_ENABLE_JIT` frame is not that frame: it is typed for dyngen, its block cache allocates and
  its loop calls no seam. The translator gets a loop and tables of its own, as 0012 has.
- **The 68k translator was carried by its instruments as much as by its design**: a harness with no ROM, test
  modes, counters that named what to translate next, A/B boots with checks, and the Pi the day the skeleton worked.
  They are built first here, and kept ([Toolkit](#toolkit-and-verification)).

## Why it is worth it

- **The interpreted PowerPC engine is the slowest thing Okapia runs.** On the MacBook Pro M4 (2026-11-27), the
  same System 7.6.1: CoreMark 16,174 iterations a second on the 68k engine translated, 1,483 interpreted, 1,465
  on the PowerPC engine; Embench 9,032, 585 and 744. On a Pi 4, Speedometer's CPU score is 2.96 for the PowerPC
  engine (rev2, relative to a Power Mac 6100/60) and 6.84 for the interpreted 68k one (rev2, relative to a Quadra
  650): not one scale. The 68k translator scored 35.01 against 6.53 interpreted on the same board, 5.4×
  ([Benchmarks](../../contributing/benchmarks.md#summary)).
- **A PowerPC translator also speeds up the 68k code of Mac OS**: the ROM's 68k emulator is PowerPC code, an
  interpreter entered through a table of 8-byte entries once per 68k instruction (`SS/rom_patches.cpp:748`,
  `kpx_cpu/sheepshaver_glue.cpp:589-592`). OkapiaBench's `tb_traps` takes 7.7 s on the PowerPC engine against 0.2 s
  translated, and the 68k build of OkapiaBench under Mac OS 8.6 runs CoreMark ten times slower than its PowerPC
  build (147 against 1,461).
- **The PowerPC translates more simply than the 68k**: fixed 32-bit instructions, a load/store architecture, flags
  set only by compares and record forms, and a FPU in IEEE double — host instructions plus FPRF, single narrowing
  and a few conversion quirks, where the 68881 needed softfloat (the 68k translator's FPU gain is 1.7×).
- **It teaches how Apple made its transition**: the ROM's 68k emulator, Mixed Mode and the DR emulator are read on
  the way (Phase 1), and every design choice is written with the reading or the count that justified it.

## What exists

| Project | Translates | Licence | For Okapia |
|---|---|---|---|
| `kpx_cpu` (kanjitalk755 SheepShaver) | PowerPC → host, through dyngen | GPL-2.0-or-later | dyngen for PowerPC, x86 and MIPS hosts only (`SS/Unix/configure.ac:1595-1618`, [PowerPC engine](../../topics/engine-powerpc.md)). Its `PPC_ENABLE_JIT` frame is typed for dyngen (below); `ppc-translate.cpp` (1,618 lines) is a checklist of forms and of a block's shape |
| [`rcarmo/macemu-jit`](https://github.com/rcarmo/macemu-jit) | PowerPC → AArch64, direct emission (`SheepShaver/src/kpx_cpu/src/cpu/jit/aarch64/`, 4,637 lines, `ppc-jit.cpp` 4,215 of them) | the tree's `SheepShaver/COPYING` is GPLv2; the JIT files carry no notice (`ppc-jit.cpp:1-8`) | hooked into the decode-cache loop with a cache of its own, not into kpx's JIT frame; guest addresses used as host addresses (`ppc-jit.cpp:49-50`); forward chaining on by default (`:136-143`), backward branches back to C (`:966-970`); register cache refused in any block with a `bc` (`:3909`); `fmul`, the `fmadd` family and single-precision arithmetic declined (`:3466-3479`, `:3525-3566`); boots the Old World desktop; 303 equivalence cases; one timing, 1.889× slower than the interpreter. Last SheepShaver commit seen: 2026-08-03 |
| [`carbjo/PocketShaver`](https://github.com/carbjo/PocketShaver) | PowerPC → AArch64, an AArch64 target for kpx's dyngen frame (`SheepShaver/src/kpx_cpu/src/cpu/jit/arm64/`, 1,674 lines; the op bodies written by `gen-arm64-ops.py`, 816 of them) | GPL-2.0-or-later in each new file's header (`dyngen-target-exec.h`, `test-jit-lockstep.cpp:10-13`) | read at `b2482f2` (2026-12-02), [below](#pocketshavers-translator-read-2026-12-06). Mac Catalyst only. ShapeShiftShaver 0.1.9 took it, with exact FP and AltiVec float routines in place of its helpers |
| Dolphin `JitArm64` | Gekko/Broadway (GameCube, Wii) → AArch64 | GPL-2.0-or-later (`COPYING`, `Jit.cpp:2`) | in production for the GameCube and Wii, with fastmem through host faults ([issue 13444](https://bugs.dolphin-emu.org/issues/13444)); tied to its console's processor and memory model. A source of design, not of code: read in Phase 1 |
| Emu68 (`src/PPC_*.cpp`) | PowerPC → AArch64, bare metal on a Pi (8,256 lines, last changed 2026-11-10) | MPL-2.0 (`LICENSE`) | the same author's design as its 68k translator, on a PowerPC guest: `LRUCache`, `ReturnStack`, pinned `GPR`/`FPR` (`PPC_Translator.cpp:10-16`). The closest in host and constraints; read in Phase 1 |
| PearPC (`src/cpu/cpu_jitc_aarch64/`) | PowerPC → AArch64 (18,700 lines, 2026-07), beside its x86 ones | GPL-2.0 only for the AArch64 translator (`jitc.h:8-10`), so ideas and never code; GPL-2.0-or-later elsewhere | a translator built for Mac OS workloads, with a flag liveness analysis (`ppc_liveness.h`); read in Phase 1 |
| Cemu (`src/Cafe/HW/Espresso/Recompiler/`) | Espresso (a 750 descendant) → IML → x86-64 and AArch64 | MPL-2.0 | an intermediate form and a register allocator between PowerPC and the host; read in Phase 1 |
| DingusPPC | a PowerPC interpreter in a Power Macintosh emulator | GPL-3.0 | a second reading of FPU and FPSCR semantics and of what the Mac ROMs expect, for the known answers |
| QEMU TCG (`qemu-system-ppc`) | the whole machine → any host | not checked | what UTM runs Mac OS 9 with on Apple silicon ([The Register](https://www.theregister.com/2023/09/29/utm_apple_hypervisor_foss_fest/)); a whole-machine emulator, far beyond a lean kernel |
| MAME's PowerPC recompiler | 6xx through its UML → backends | — | MAME has an ARM64 backend (`drcbearm64.cpp`); whether its PowerPC cores use it in production was not established |
| RPCS3's PPU recompiler | the PS3's PowerPC, through LLVM | not checked | on arm64 since 2024 ([blog](https://rpcs3.net/blog/?p=2011)); another PowerPC (the Cell's), and LLVM |
| Cemu's recompiler | Espresso (Wii U) | not checked | x86-64; an AArch64 backend was envisaged in 2023 ([PR 641](https://www.github.com/cemu-project/Cemu/pull/641)), none found |

### PocketShaver's translator (read 2026-12-06)

- **Source**: `carbjo/PocketShaver` at `b2482f2`, under `SheepShaver/src/kpx_cpu/`. Below, `gen` is
  `src/cpu/jit/arm64/gen-arm64-ops.py` and `tr` is `src/cpu/ppc/ppc-translate.cpp`.
- **Shape**: route A, kept whole. It uses kpx's `PPC_ENABLE_JIT` frame, dyngen's op vocabulary (`gen_op_*`) and
  dyngen's translator. Each op body is an AArch64 emitter, where dyngen would cut it out of compiled code:
  - `gen` reads the x86-64 declarations (`SS/Unix/dyngen_precompiled`) and writes one header per op set.
  - An op with no AArch64 body traps at translate time (`kpx_jit_unimplemented_op`).
  - A default-deny mnemonic whitelist keeps the translator from reaching such an op (`tr:174-237`, `:320`). Every
    other form is the generic call to the interpreter.
- **Registers**: `x19` holds the CPU, `x20`–`x22` dyngen's T0–T2, `x23` the guest base, `x24` the vector
  destination (`dyngen-target-exec.h:38-48`, `gen:75-99`).

| | PocketShaver | Okapia (`0027`) |
|---|---|---|
| GPRs | in the CPU structure: every op loads its operands into T0–T2 and stores its result (`gen:117-155`) | 16 pinned (the System profile), the rest from the file |
| CR | made at every compare: two `csel`, the XER.SO byte, an `orr`, then stored (`gen:285-303`) | the host's flags, one lazy field |
| Memory | `EA >> 19 >= 0xbff` goes to the helper, else `[x23, EA, UXTW]` and `rev` (`gen:400-416`) | the same base-register access since 2026-11-30, its check run beside it ([below](#where-the-time-goes-after-phase-4-2026-11-29), item 3) |
| FP arithmetic | a C helper per operation, the interpreter's `execute_fp_arith` with FPRF (`gen:541-569`) | host instructions under the FPCR, FPRF lazy, NaN and infinite results through the handler |
| `stfs` | always the helper: out of range it denormalises, which `FCVT` does not (`gen:599-601`) | inline: the bits outside exponents 874–896, `FCVT` inside |
| AltiVec | NEON for element-wise arithmetic, compares, `vsel`, `vperm`, splats, `lvx`/`stvx` (`gen:604-704`) | the interpreter's handlers |
| Chaining | direct, across pages; invalidation unchains a target's incoming links (`tr:63-75`) | direct |
| Constant jumps | followed into the block, at most 128 per block (`tr:45-49`) | not followed, so that a block stays one range and invalidation stays exact |
| SheepShaver opcodes | the block goes on after an `EMUL_OP` or `EXEC_NATIVE` that resumes at pc+4, behind a guard on pc and spcflags; at most 32 per block (`tr:77-91`) | the block ends |
| Range flush | the whole active list, every time (`block-cache.hpp:125-137`) | `0021`: the bucket walk from the longest block back, the list only when it would alias |
| Verification | interpreter and JIT in lockstep on synthetic programs (`src/test/test-jit-lockstep.cpp`, 1,537 lines) | jit-test vectors, streams and mutants |
| Executable memory | `pthread_jit_write_with_callback_np` and a writable shadow (`jit-cache.cpp:81`) | Circle: PXN cleared on one arena |

**Measured by others, not by us.**
- **PocketShaver's README** gives MacBench 5.0 Processor and Floating-Point scores past 6× a G3/300 on Mac
  Catalyst, with no interpreter figure beside them.
- **ShapeShiftShaver** times the same backend on an M4 against a real G4, as time ratios (lower is faster), its 0.1.8
  interpreter against its 0.1.9 JIT (`docs/roadmap.txt`):

  | | Integer | FPU | Memory | `BlockMoveData` |
  |---|---|---|---|---|
  | Interpreter | 1.42 | 0.69 | 1.77 | 3.71 |
  | JIT | 0.64 | 0.48 | 0.56 | 0.77 |

  The FPU column uses its own exact FP routines, not PocketShaver's helpers.
- Neither figure compares with OkapiaBench.

**Where its cost is.**
- **Its register model is our profile's cost.** GPRs in memory and a CR made at every compare fall in the first two
  rows of the profile after Phase 4, on 7.6.1: the register file other than GPRs at 38 % (the XER.SO load for the CR
  field 17 % of it alone), the unpinned GPRs at 17 %. Its speed comes from chaining and the inline memory path.
- **Its range flush walks every block.** ShapeShiftShaver measured that walk at up to 65 % of the time in flush storms
  on the M4 (0.1.10), and then kept each block within two pages.
- **A chaining bug.** ShapeShiftShaver also found a conditional branch in a page's last word chained to the next
  page's code after only that page was rewritten (`test_smc` case 5; SheepShaver's own bug too; fixed in 0.1.12).

**Worth taking (ideas; its code is GPL-2.0-or-later and could be taken too):**
1. **Blocks that go on through a SheepShaver opcode** resuming at pc+4, behind a guard on pc and spcflags. Measure
   first how many of our block ends are SheepShaver opcodes.
2. **AltiVec on NEON**: `powerpc_vr.w[i]` holds guest word i in host order, so element-wise ops need no shuffle; byte
   and halfword element numbers map with `^3` and `^1`. The float estimates and Java-mode denormals stay exact
   routines, as ShapeShiftShaver keeps them.
3. **Cases to replay on ours**: ShapeShiftShaver's `test_smc` (case 5), and ShapeShift Probe's FP and AltiVec cases
   with a real G4's answers (`tools/probe/results/` in `alollini/ShapeShiftShaver`).

**Not worth taking**: the dyngen frame itself, for the reasons in the verdict (typed for dyngen, a block cache that
allocates, a loop with no seam). PocketShaver has none of our three constraints: it runs on a desktop thread with a
heap.

#### Its three leads, measured on ours (2026-12-08)

- **Setup**: desktop headless on the M3, `OKAPIA_JIT_PPC=1`, `jitppc true`, `PPC_JIT_STATS` (handler calls by form).
  - **Volumes**: the PowerMac workspace's Mac HD 8.6 and Mac OS 9.2.2 (ROM 8.7), on APFS clones. Both are HFS+ in an
    HFS wrapper, which hfsutils cannot write and `hdiutil attach` refuses. OkapiaBench (`0e655fad…`) went into
    Startup Items through `hdiutil attach -nomount -section <embedded volume>` and `mount_hfs`.
  - **Workload**: one run each, 74 s of tests on 8.6, 92 s on 9.2.2.
  - **Per form**: costs through the handler from `testppc-jit` loops (67 M iterations of four copies, best of three,
    minus the empty loop): `vor`, `vaddubm` and `vcmpequw` 1.5 ns, `vperm` 6.1 ns, `lvx` 14.3 ns, `stvx` 18 ns or
    more (the loop hit the harness's limit).
- **AltiVec: the one lead that pays, on Mac OS 9.**
  - **Calls**: 9.2.2 makes 1.34 G vector handler calls in the run: `lvx` 361 M, `stvx` 334 M, `vperm` 122 M, then
    `vcmpequw`, `vor`, `vaddubm`, `vsrb`, `vmladduhm` and the merges.
  - **Where they fall**: in the QuickDraw and text tests, with none in the processor, Embench and CoreMark families.
    These are the tests where 9.2.2 is slower than 8.6: `qd_text` at each depth by 1.2 to 3.3 s, `qd_textedit` by
    1.7 s, `qd_windows` by 1.2 s.
  - **Cost**: at the costs above, about 12.7 s of the 92 s, 11 s of it in `lvx`/`stvx` alone. That is most of
    9.2.2's lead over 8.6 in text (`qd_text` +10 s over five depths), which [Benchmarks](../../contributing/benchmarks.md)
    put down to font smoothing without checking. It is the System's own AltiVec code (the anti-aliased text
    blender, `0045`).
  - **Order of work**:
    1. **Done, `0057`**: `lvx`, `lvxl`, `stvx`, `stvxl` inline, as `dcbz` is: EA & ~15, the 16-byte range check,
       one `LDP`/`STP` pair with `REV32` between guest memory and `regs.vr[vD]`, the handler outside the block.
       - **Per form**: `lvx` 14.3 to 0.1 ns, `stvx` 18 or more to 0.2 ns.
       - **9.2.2 on the M4** (desktop headless, best of five per test, the two binaries alternated on fresh clones
         of one card, each run started once other processes used under 50 % of a core, the user held active by
         `caffeinate -u`): 74.6 to 71.5 s of tests (×1.044), checksums identical; a first series of three, with
         Spotlight holding a core, gave the same 74.6 to 71.4 s. `qd_text` 23.6 to 20.1 s over five depths (×1.17),
         every round of one binary within 1 % of the others; `tb_memory` ×1.51, `tb_textwidth` ×1.12, `qd_textedit`
         ×1.08. `tb_events` takes 0.15 or 0.25 s, nothing between, in both binaries (before: 5 rounds of 8 low;
         `0057`: 0 of 8): a quantum of the event loop's timing whose phase the faster earlier tests move, not a cost
         of the translated forms. The M3 shows 0.36 and 0.33 s.
       - **8.6 on the M4**, best of two, same method: 61.7 and 61.8 s, `qd_text` 15.61 s both, checksums identical.
         8.6 has no AltiVec code of its own in these tests; no regression.
       - **9.2.2 on the M3**, one run each: 92.5 to 85.1 s. A single run moves by ±10 % per test, which is why this
         gain is larger than the M4's. The 11 s estimated above came from loop timings, and is well above both.
       - **What is left**: `vcmpequw` and `vperm` now lead the handler calls, with the NK2 `invalid` and `mfspr`/`mtspr`
         of the SPRGs.
    2. Then the lane-wise forms on NEON, VRs still in memory: `vperm` (`TBL` with `^3`), logic, modular adds,
       compares.
       - **`vperm` and `vcmpequw` done, `0058`** (2026-12-09): each form reads its VRs from `regs.vr` into v0-v3
         and writes vD back. Independent forms in a `testppc-jit` loop: `vperm` 7.0 to 0.1 ns, `vcmpequw` 1.7 ns to
         nothing measurable, `vcmpequw.` 2.0 to 0.25 ns. A chain, each form reading the last one's result, pays
         the round trip through `regs.vr`, about 2.2 ns a form: the case for keeping VRs in NEON registers within
         a block, which the FPR cache's d16-d31 (the low halves of v16-v31) would have to share.
       - **9.2.2 on the M4**, best of five against `0057`, alternated, someone at the machine (median spread 4 %):
         70.4 to 69.7 s of tests (×1.010), checksums identical. `qd_textedit` 1.79 to 1.23 s (×1.46, every round
         within 2 %), `qd_text` 19.8 to 18.7 s over five depths. The Embench tests move by 6 to 20 % between
         rounds in both binaries; they have no AltiVec.
       - **The other integer forms done, `0059`** (2026-12-09). After `0058`, `PPC_JIT_STATS_TOP` counted 330 M
         AltiVec forms a 9.2.2 run still interpreted: `vor` 37 M, `vaddubm` 36, `vsrb` 36, `vmladduhm` 30, `vand`
         24, `vmrghb` 20, `vsldoi` 20, then splats, `vsubshs`, merges, shifts, `lvsl`, `vsr`, `vsro`, `vsel`. All of
         them are now NEON, each from `regs.vr` to `regs.vr` as in `0058`. Independent forms in a `testppc-jit` loop:
         `vsldoi` 6.3 to 0.1 ns, `vsubshs` 5.3 to 0.2 ns, `lvsl` 2.2 to 0.1 ns, `vor`, `vaddubm`, `vsrb`,
         `vmladduhm`, `vmrghb`, `vspltw` 1.5 ns to nothing measurable.
       - **9.2.2 on the M4**, best of five against `0058`, alternated, nobody at the machine (median spread 2.2 %):
         69.9 to 69.3 s of tests (×1.010), checksums identical. `qd_textedit` 1.23 to 0.81 s (×1.53, every round
         within 1 %), `qd_text` 18.7 to 17.8 s over five depths; `qd_copybits`, `qd_windows`, `cqd_gworld` unmoved.
         With the AltiVec forms gone from the interpreted list, what is left on top is not vector code: `mfspr` and
         `mtspr` of SPRG0-3 (about 357 M, NanoKernel 2's), invalid forms (115 M) and `sc` (52 M).
       - **Sampled, not counted** (2026-12-09): the count of interpreted forms gives calls, not their cost.
         macOS's `sample` on the M4, in 10 s slices over a whole 9.2.2 run of `0059`, on the emulation thread:
         translated code 84.8 %, `nk2_check_decrementer` about 10 % (`mach_absolute_time` alone 8.5 %), `NQD_bitblt`'s
         `memmove` 1.1 %, SPRG `mfspr`/`mtspr` 1.1 %, the rest under 3 %. The "invalid forms" are mostly NanoKernel 2's
         `rfi` and `mtmsr`: emulating them is 0.3 %, but each calls the interrupt check, which read the clock three
         times through `GuestClockUsec`. That cost sits in the boot (a third of its first 10 s), `qd_text` (20 %),
         `qd_rects` (8 to 13 %), and nowhere in CoreMark or Embench. Translating `rfi` and `mtmsr` would not remove it.
       - **The check gated, `0060`**: the generic counter decides whether a full look is due (every 20 us of guest
         time, or the decrementer's deadline). On the M4, best of five against `0059`, alternated, nobody at the
         machine (median spread 3.4 %): 67.9 to 66.6 s of tests (×1.020), checksums identical, each run 90 s to
         85-87 s; `tb_traps` ×1.56, `tb_memory` ×1.33, `qd_rects` ×1.12 to ×1.23, `tb_packbits` ×1.13. Sampled
         again: the check 2.4 %, translated code 89 %. `tb_events` stays bimodal (0.15 or 0.25 s) in every binary.
       - **`0057` to `0060` together**, direct on the M4, best of five, alternated: 70.4 to 67.2 s of tests
         (×1.048), checksums identical, each run 90-93 s to 87 s. `qd_textedit` ×2.32, `tb_traps` ×1.54, `tb_memory`
         ×1.29, `qd_text` 19.9 to 17.2 s over its depths, `qd_rects` ×1.11 to ×1.21, `qd_windows` ×1.13.
       - **Where translated code spends it, `0061`** (2026-12-09): `PPC_JIT_PERFMAP` names each block by guest PC
         and by the traceback name of its routine (Apple's code and Retro68's carry one). On the M4, a whole 9.2.2
         run sampled in 10 s slices: OkapiaBench's own code (RAM `0e…`) 37 % of the emulation thread, CoreMark's
         `core_bench_list` alone 7.5 %; Mac OS's code in low RAM (`0025…` to `003c…`, no names) 26 %; the ROM
         10 %; the thunks 1.7 %. The map's own writes cost a little: translated code reads 74 % there, 89 %
         without it. `cpu_codegen` makes the same four-instruction block 300,000 times, as it is meant to.
       - **What a hot block costs**: a block's bytes are mostly cold paths, a slow-path stub per access, so
         host bytes per guest instruction (40 to 100) say little. The executed path of `core_bench_list`'s list
         walk (`lwz`, `lwz`, `lhz`, `extsh`, `cmpw`, `bne`) is about 30 host instructions for 9 guest ones: per
         access, 4 for the range check (`MOV #low`, `SUB`, `SUB` against `x21`, `TBZ`) besides the load and
         its `REV`; at the backward branch, about 5 to leave the block (the budget, the interrupt flag, the
         linked branch); where a block ends on a compare, 9 to make the CR field. On the NanoKernel 2 route the
         low bound is 0, so two of the check's four instructions do nothing. Read with `PPC_JIT_DUMP` and
         `llvm-objdump`, the guest side with Retro68's `powerpc-apple-macos-objdump` on `OkapiaBench.xcoff`.
       - **The check in two words, `0062`** (2026-12-10): with the low bound 0, `SUB x17, x0, x21; TBZ` when the EA
         is in w0, three words from a GPR's host register. On the M4, best of five against `0061`, alternated
         (median spread 3.5 %): 65.8 to 65.3 s of tests (×1.007), checksums identical, each run 87-88 s to 85 s,
         `qd_copybits` ×1.08 at every depth, `cqd_modes` ×1.08. In a `testppc-jit` loop of independent loads
         the check costs nothing measurable before or after: the M4 runs it beside the work, so the gain is in
         dense code. A narrower core (the Pi's Cortex-A72) should feel it more; not measured.
       - **Blue as a yardstick** (2026-12-11): Blue (`reference/Blue` at `22d8ef1`, its own NanoKernels in C, a
         G3 at 800×600) ran OkapiaBench on copies of the M4's 8.6 and 9.2.2 volumes. Seconds, smaller faster:
         `tb_traps` Okapia 8.6 0.388, Okapia 9.2.2 0.934, Blue 8.6 0.578, Blue 9.2.2 0.301; `tb_events` 0.068,
         0.234, (Blue 8.6 41.7, its own anomaly), 0.076. Okapia's 9.2.2 is 2.4 to 3.4 times its own 8.6 on traps
         and events, Blue's is not: the cost is how this route runs Apple's kernel, not 9.2.2. On computation
         Okapia is ahead (CoreMark 18.2 against 23.2 s); `cpu_codegen` is 3 times faster on Blue on both systems.
       - **Where 9.2.2's traps go** (2026-12-11, `sample` on Apple silicon, `tb_traps` alone ×30 with the perf
         map): handlers called from translated code 24 % (`mfspr` 7.2, `mtspr` 3.4, `nk2_illegal`'s `rfi` and
         `mtmsr` 4.7, `nk2_check_decrementer` 4.7, `mach_absolute_time` 2.1, `sc`), thunks 13.9 %, NanoKernel 2's
         own code (`0x200e…`, its vectors at ROM + 0x300000) 13 %, the 68k emulator and the Toolbox the rest.
       - **The storage SPRs translated, `0065`**: a load or a store at `&nk2_spr[spr]`. `tb_traps` ×30 33-40 s to
         21.6-22.2 s; the whole bench on the M4, best of three alternated: `tb_traps` ×1.75, `tb_memory` ×1.41,
         QuickDraw ×1.05 to ×1.27, 64.1 to 62.7 s of tests, checksums identical. Left on top of `tb_traps`:
         `nk2_check_decrementer` 8.5 % and the clock it reads 4.4 % (its full look and `burgundy_poll`),
         `nk2_illegal` 8 % (`rfi`, `mtmsr`), the cold memory path 4.5 %, NanoKernel 2's code 20 %.
       - **`rfi`, `mtmsr`, `mfmsr` translated, `0066`**, with `0060`'s gate inline (`CNTVCT_EL0` against the next
         full look, the line from `gHeathrowRegs`' EVENTS words): invalid forms in `tb_traps` ×30 850 to 442 million;
         `rfi` takes the handler a million times, `mtmsr` 400 million, all of them NanoKernel 2's idle loop (MSR
         `0x49072` written over itself, EE and POW on, `GuestClockIdle`): waiting, which stays the handler's. M4,
         best of three against `0065`: `tb_traps` 0.545 to 0.466 s, the rest within the noise. On top now: the
         kernel's own code (`0x200ed000` 13 %), the 68k emulator (`0x20314000` 9 %), and `sc` (389 million, the
         handler each time).
       - **`sc` translated, `0067`**: the five stores of `nk2_raise_exception(0xc00)` and an exit to the vector. M4,
         best of three against `0066`: `tb_traps` 0.468 to 0.436 s. From `0064` to `0067`, 9.2.2 on the M4:
         `tb_traps` 0.933 to 0.436 s, `tb_memory` ×1.6, QuickDraw ×1.05 to ×1.3, the whole bench 64.6 to 62.6 s.
       - **The same on the Pi 4** (2026-12-11, through the rig: 9.2.2, three rounds alternated, kernels built
         through `0064` and through `0067`): `tb_traps` 8.77 to 4.34 s (×2.02), `tb_memory` ×1.49, QuickDraw ×1.05
         to ×1.11, `qd_text` at every depth 261.7 to 252.8 s, the whole bench 649 to 624 s (×1.04); `cpu_codegen`
         0.86 to 0.94 s, its translation a little longer; checksums identical. Unlike `0064`, what the M4 gained
         the Pi gains. On 8.6 (same kernels, three rounds) it barely shows: 647.0 to 643.7 s (×1.005), CoreMark
         2,859 to 2,942 it/s, Embench 1,147 both ways, no test past the spread, `tb_traps` included: the
         gain is the NanoKernel 2 route's.
       - **Why `0064` costs the Pi**: the profiler on 8.6, the same bench without and with it (743.7 against
         738.4 s on core 0): thunks −21.6 s and `mem_cold_offset` −6.9 s, but translated code +32.4 s. The stub's two
         window compares and its two taken branches cost the A72 what the C path cost it; the M4's wide core does
         not pay them. What would help both: the kernel bank inside the direct window, a memory layout change.
  - **Vector FP**: AltiVec rounds to nearest whatever FPSCR[RN] says, and our FPCR follows RN inside blocks. Vector FP
    on NEON therefore needs its own rounding (`FADD` under a fixed FPCR or an explicit mode).
- **A New World ROM announces AltiVec to 8.6 too.** 8.6 starts from its own volume's "Mac OS ROM" 1.4 (SheepShaver's
  route; the card's `romppc`, an Old World ROM, is only the fallback), and with `cpuppc 7400` it reports a Power Mac
  G4 PCI (Gestalt `machine 406`) and `ppcf 0000003b`: vector instructions (bit 4), `stfiwx` (bit 1), `dcba`, data
  streams. The `ppcf none` above (Phase 5) was read with the Beige G3's Old World ROM. With its own ROM, applications
  can take their vector paths on 8.6, and their `stfiwx` paths. kpx did not decode `stfiwx` before `0054`, and its handler
  skipped it as illegal.
- **SheepShaver opcodes: not worth it.**
  - **8.6**: 4.1 M `EMUL_OP`/`EXEC_NATIVE` calls in the whole run, about 50,000 a second. Ending a block there costs
    an exit through the lookup table, tens of nanoseconds, so well under 0.5 % of the run.
  - **9.2.2**: on the NanoKernel 2 route, none appear among the thirty most frequent forms.
  - **Instead, on 9.x, the NanoKernel 2 route's own forms**: SPRG moves (`mfspr`/`mtspr` 272–275) 551 M, `sc`
    80 M, and the invalid-form handler 146 M. The SPRG moves are a load or a store into the register file and can
    be emitted as one.
- **The address check: already caught up (2026-11-30).**
  - **Ours**: the access is `[x20, wEA, UXTW]`, with the check (`mov`, `sub`, `sub`, `tbz`) beside it and its branch
    taken only outside the block ([after Phase 4](#where-the-time-goes-after-phase-4-2026-11-29), item 3).
  - **PocketShaver's**: three instructions, also beside the access, on one flat window.
  - **The difference**: the `mov` of the window's base, which needs a free register. Removing the check altogether
    would mean fastmem through host faults, as Dolphin does: a bigger change, and on the Pi a fault handler in
    Circle.

## What `kpx_cpu` provides

Okapia builds it interpreted with `SS/Unix/sysdeps.h`: `PPC_REENTRANT_JIT`, `PPC_CHECK_INTERRUPTS`,
`PPC_DECODE_CACHE` and `PPC_FLIGHT_RECORDER` at 1, `KPX_MAX_CPUS` 1, no dyngen. These are set without `#ifndef`
guards (`SS/Unix/sysdeps.h:114-121`), so a `-D` cannot override them.

- **A JIT path in the execute loop, typed for dyngen.** `PPC_ENABLE_JIT` is `ENABLE_DYNGEN` (`ppc-config.hpp:92-94`):
  find or `compile_block(pc())`, `codegen.execute()`, `check_spcflags()`, `SPCFLAG_JIT_EXEC_RETURN` after an
  invalidation (`ppc-cpu.cpp:587-620`). `powerpc_jit` derives from dyngen, `codegen_context_t` holds a
  `powerpc_dyngen&`, and `compile1` and the `EMUL_OP` trampolines emit dyngen operations (`ppc-cpu.hpp:312-338`,
  `kpx_cpu/sheepshaver_glue.cpp:283-465`, `:906-930`). 0004's seam is not in this loop. A translator of our own takes
  a switch and a branch of its own in `execute()`, as 0012 sits beside `uae_cpu_2021`'s loop.
- **The interpreter beside it**, with its decode cache (`ppc-cpu.cpp:622-726`). A handler is a plain function
  `pf(cpu, opcode)` on the GNU ABI (`kpx_cpu/include/nvmemfun.hpp:43`, `:61-70`); handlers read and advance pc
  themselves (`ppc-execute.cpp:57-60`, `:309-336`).
- **A block cache that allocates and misses invalidations.** `lazy_allocator` does `new pool` while the guest runs
  (`kpx_cpu/include/block-alloc.hpp:85-100`). A block's bounds are its last instruction and `execute()`'s argument
  (`ppc-cpu.cpp:575`, `:677-679`), `intersect()` tests those two points (`ppc-blockinfo.hpp:78-82`), and `clear_range`
  walks only the hash buckets of the range, whose hash wraps at 128 KB (`block-cache.hpp:30-49`, `:119-156`). The
  whole cache is thrown away when 32,768 decoded instructions fill it (`ppc-cpu.cpp:668-674`).
- **Nested runs in the slowest loop**: at `execute_depth > 1` the interpreter decodes every instruction, with no
  cache (`ppc-cpu.cpp:585-587`, `:732-762`). Nested runs are `Execute68k` from an `EMUL_OP`, the nanokernel's
  interrupt routine and `execute_macos_code` (`sheepshaver_glue.cpp:468-718`).
- **Cache coherence**: `icbi` accumulates 32-byte lines into a range, flushed at a non-contiguous line, and `isync`
  flushes it (`ppc-execute.cpp:1251-1283`); `FlushCodeCache` calls `invalidate_cache_range`
  (`sheepshaver_glue.cpp:728-732`); Mac OS's `MakeExecutable` is patched to a native op (`SS/emul_op.cpp:261-266`),
  and Okapia's flushes everything but the ROM (`src/common/sheepshaver/platform_bits_okapia.cpp:196-204`). A stale
  decode cache already cost a boot once ([PowerPC engine](../../topics/engine-powerpc.md#pitfalls)).
- **SheepShaver's own opcodes**, primary opcode 6, end a block (`CFLOW_JUMP|CFLOW_TRAP`): selector 0 `EMUL_RETURN`
  (`QuitEmulator`), 1 `EXEC_RETURN`, 2 `EXEC_NATIVE` (pc = LR when FN is set), 3 and up `EMUL_OP`
  (`sheepshaver_glue.cpp:194-211`, `:253-280`). `EMUL_OP` maps r8–r22 and r1 to the 68k registers and restores CR
  masked (`:228-250`).
- **The register file** (`ppc-registers.hpp:229-248`), in order: `gpr[32]`; `fpr[32]`; `vr[32]` (16 bytes each);
  `cr` (packed `u32`); `xer` (four bytes: `so`, `ov`, `ca`, `byte_count`); `vscr`; `vrsave`; `fpscr`; `lr`; `ctr`;
  `pc`; `spcflags`; `reserve_valid`; `reserve_addr`. `regs` is located at run time (`regs_ptr()`, `ppc-cpu.hpp:44-58`);
  translated code takes offsets from `offsetof`, all within one `LDR`/`STR` immediate.
- **Interrupts arrive between blocks, through the register file.** The tick calls `TriggerInterrupt()` from an IRQ
  (`src/common/tick_okapia.cpp:185-191`). `check_spcflags` copies gpr, fpr, cr, fpscr, xer, lr, ctr and pc into
  `HandleInterrupt`'s struct and back (`ppc-cpu.cpp:485-506`, `:515-523`). In `MODE_68K`, `HandleInterrupt` ORs a
  Kernel Data word into CR, the bit the ROM's emulator polls; in `MODE_NATIVE` it runs the nanokernel nested
  (`sheepshaver_glue.cpp:961-1046`). `spcflags`' `set()`/`clear()` are unlocked read-modify-writes in this build
  (`kpx_cpu/src/cpu/spcflags.hpp:58-66`; `spin_lock` is empty without `HAVE_PTHREADS`, `SS/Unix/sysdeps.h:380-399`,
  `src/common/sheepshaver/config.h:42-43`).
- **No guest exception model**: no program, DSI, alignment or FP exception is raised (Phase 2).
- **The seam** of `patches/macemu/0004`: `powerpc_check_ticks()` every `ppc_check_ticks_quantum` *blocks* in the
  decode-cache loop (`ppc-cpu.cpp:704-709`), instructions only in the plain interpreter path (`:754-758`), the
  quantum recalibrated to 1 kHz (`src/common/sheepshaver/cpu_ticks_okapia.cpp:88-113`). Translated code reaches it by
  the clock.
- **The time base**: `mftb` is `muldiv64(GetTicks_usec(), 25,000,000, 1e6)` (`ppc-execute.cpp:1219-1229`,
  `src/common/sheepshaver/main_okapia.cpp:70`), the board's clock. No decrementer; unknown SPRs read 0
  (`ppc-execute.cpp:1152-1195`).
- **The FPU**: host doubles; single forms computed in double then narrowed; FPRF classified after every arithmetic
  form while VE = 0 (`ppc-execute.cpp:488-535`); no sticky or exception bits (`PPC_ENABLE_FPU_EXCEPTIONS` 0,
  `ppc-config.hpp:47-49`); RN put into the host's FPCR by `fesetround` (`ppc-execute.cpp:1067`, `:1095`, `:1124`).
- **The processor it reports**: `PVR = 0x000c0000`, a 7400 with AltiVec (`main_okapia.cpp:68`; OkapiaBench reads
  `cput 0000010c`), fixed: no preference changes it, here or upstream. The vector forms decode whatever PVR says
  ([`cpuppc`](#the-guests-processor-cpuppc)).
- **Tools already in the tree**: `test-powerpc.cpp` (2,242 lines), per-form generators
  (`src/test/test-powerpc.cpp:1367-1851`),
  a results file and `--jit` (`:2193-2227`), unusable as it is
  ([PowerPC engine](../../topics/engine-powerpc.md#development-notes), 2026-09-04); `PPC_PROFILE_REGS_USE`
  (`ppc-config.hpp:160-168`); a flight recorder (`SS/Unix/sysdeps.h:118`, `ppc-cpu.cpp:152-178`), unreliable as it is:
  `logging` is never initialised (`ppc-cpu.cpp:144-150`), so whether `record_step` runs depends on what
  `new sheepshaver_cpu()` (`sheepshaver_glue.cpp:854`) found in memory; `start_log()` sits under `#if 0`, and `dump_log`
  is reached only from a SIGSEGV
  handler Okapia never installs ([Phase 0](#phase-0--the-reference-and-the-instruments)).

## What the 68k translator leaves to reuse

From [the translator](../../topics/engine-68k.md#the-translator-okapia_jit_arm641-experimental), its patch and its
history ([68k JIT](jit-68k.md), [Emu68](emu68.md#route-g-an-emu68-shaped-jit-for-okapia)).

**Design**

- **Four rules from its first form** (`0012:641-659`): registers pinned while translated code runs (D0–D7 in
  `w19`–`w26`, A0–A7 in `w8`–`w15`, loaded at entry and stored at exit, never around a block); the host's NZCV as
  the condition codes; the interpreter's handler called on the same register file; direct branches between blocks.
- **The loop around them**: a return table of 65,536 entries hashed with the address's upper half folded in
  (`0012:944-953`); a budget spent on backward transfers and table jumps (`:1094-1113`); blocks of at most 64
  instructions (`:2754`); exits patched into direct branches once their target exists.
- **Coherence by epoch**: a flush raises an epoch, and a block of an older epoch is compared byte for byte with its
  source before it runs again. Nothing is rewritten in translated code.
- **FPU instructions as calls** through `call_thunk`, which keeps the pinned registers and the flags (`0012:898-917`).
- **Its emitter**, `codegen_arm64.h` (502 lines, UAE4ARM's through `macemu-jit`). Its FP encoders stop at `FCVTAS`,
  `FCVTZS X` and `FMSUB` (`codegen_arm64.h:472-490`).
- **Its host interface**: two functions with hosted defaults (`JIT_ARM64_OWN_MEMORY`, `JIT_ARM64_OWN_POLL`; `MAP_JIT`,
  `pthread_jit_write_protect_np` and `sys_icache_invalidate` around every emission and patched word,
  `0012:727-741`, `:2711-2719`, `:3058-3086`), overridden on Circle by `jit_arm64_circle.cpp`.

**Tools**

- **A harness with no ROM** (`jit-test/README.md:20-31` on the clone): the core alone (`testcpu`), 756 vectors
  through interpreter and translator, self-modifying cases with and without a flush, hand-written extras, a fuzzer
  comparing registers, flags, memory and stack, timing kernels.
- **Test modes**: `B2_JIT_POISON` enters every block said to ignore incoming flags with them inverted; `B2_JIT_IRQ=n`
  raises an interrupt every n returns to the loop (`0012:3188-3194`); `JIT_ARM64_CODE_SIZE` shrinks the code buffer
  (`:697-702`), with which OkapiaBench confirmed the fix of an overflow found in review eleven days after landing
  ([68k engine](../../topics/engine-68k.md#status)).
- **Counters**: exits by kind, loop entries by reason, the 30 most interpreted opcodes (`B2_JIT_STATS`,
  `B2_JIT_HISTOGRAM`, `0012:3184-3187`, `:3255-3270`); in the trace build, each declined form once
  (`JIT_ARM64_REPORT_DECLINES`, `src/kernel/Makefile:78-81`). The decline report is what showed ~250,000 interpreted
  FPU instructions a second on the Pi ([68k engine](../../topics/engine-68k.md#development-notes), 2026-11-16).
- **A/B boots**: `run.py` compares builds and settings with repeats, checks and medians
  ([Benchmarks](../../contributing/benchmarks.md#okapiabench)); `run-test.sh` with `OKAPIA_EXTRA_PREFS='jit true'`.

**Process**

- Written in upstream Basilisk II on macOS, harness and benchmark first, before any Mac booted (`0012:48-52`).
- On Circle the same day (`d7772c0`, 2026-11-15): a 93-line glue file, 17 Makefile lines, a QEMU boot,
  `run-test.sh`, a Pi session ended with Shut Down.
- Then the Pi's numbers chose the work: the FPU at 1.3× against 5.4× on CPU set off the softfloat work, and the
  decline report chose `FMOVEM` and the immediates ([68k engine](../../topics/engine-68k.md#development-notes)).
- Its Pitfalls: declined forms keyed by decoded form, never by a field two forms share; trace the guest before
  bisecting the translator; QEMU overstates exits; a translator makes cache-clean code a requirement
  ([68k engine](../../topics/engine-68k.md#pitfalls)).

**Debts not to repeat**

- It allocates while the Macintosh runs (`malloc` per block, `std::unordered_map`, `std::vector`) and claims its
  tables at the first start ([68k engine](../../topics/engine-68k.md#pitfalls), `0012:3184-3205`).
- Its counters and modes are read from the environment in hosted builds; no Circle file sets them for it (only route
  A's `jit_circle.cpp:278-283` does), so they never ran on the board.
- Its harness and its configure switch never left the clone: they are not in `patches/macemu/`, and the clone's
  `jit_arm64.cpp` (2,288 lines, last commit 2026-11-15) already lags 0012's (2,646).
- Its harness never checked a translated FPU form: the clone's translator predates them (no `fpu_jit` in its
  `jit_arm64.cpp`), so 0012's FPU forms were judged by OkapiaBench and Speedometer alone, and its fuzzer has no FPU
  family. A copy of its `testcpu` still passes on an M3 (2026-11-28): 756 of 756 vectors, and 1,943 fuzz cases
  identical, none different, 57 skipped. `testppc` covers the FPU from its first FP form.
- It is not the default until System 7.1, five restarts and `run-test.sh` on the Pi's card pass
  ([Decisions](../../project/decisions.md#no-jit-by-default-two-experimental-ones)).

**Executable memory is the 68k engine's today**: `execmem_circle.cpp` (shared half) only clears PXN for a range
(`:43-70`). The 16 MB arena is claimed by `jit_arm64_host_alloc_code` in `jit_arm64_circle.cpp` (`:47-71`), which
only the 68k half compiles (`src/kernel/Makefile:200-202`, under `#ifdef JIT_ARM64`). Moving it to the shared half is
the first board step (Phase 2b).

## The plan

### How the work is steered

- **No phase gates the next.** The instruments are built before what they judge: the harness and the profile before
  the first translated form, the counters with it, the A/B driver (`run.py`'s PowerPC boot mode) before the first V2,
  earlier desktop comparisons (Phase 0's fix timings, `cpuppc`'s pair) being hand-started runs read with `run.py report`
  ([The tools, in order](#the-tools-in-order)), because every phase uses them. The [verdict points](#verdict-points)
  read them, and a reading redirects the work: what to
  translate next, what to fix. The Pi's FPU 1.3× did that for the 68k
  ([68k engine](../../topics/engine-68k.md#development-notes), 2026-11-15). The Pi 4 reading, against
  [Decisions](../../project/decisions.md#no-jit-by-default-two-experimental-ones), decides whether the translator can
  leave "experimental". A reading below the interpreter is a finding to explain in the code, as route A's parity
  was, not an automatic stop.
- **Correctness lands a change; speed is recorded** at every landing ([Acceptance](#acceptance)).
- **Order of the work** (the commits themselves: [The tools, in order](#the-tools-in-order)):
  1. The guards, then `testppc` with the interpreter alone, then `tests/host`, the `ENGINE_WRAPS` split, the PowerPC
     trace build and `PPCEXTRA`, beside Phase 0: the fork's vectors, `test-powerpc`'s forms and a random stream, the
     integer stream
     (`check_ppc_core`) pinned as `check_fpu_core` pins the 68881 (`tests/host/check_fpu_core.cpp:1-24`). The
     interpreter fixes land after them, each with its test; the FP stream (`check_ppc_fpu`) is pinned after the last
     FP fix.
  2. The skeleton (Phase 2), every form through its handler, passing (1) unchanged.
  3. Forms, one commit per family, each with its vectors and a fuzz family (Phase 3).
  4. Desktop boots and OkapiaBench through `run.py`.
  5. Circle glue, `JIT_PPC_SELFTEST`, QEMU, `run-test.sh`.
  6. The Pi 4; then forms again, in the order the counters give.

### Decisions of 2026-11-28

Taken by the owner after Phase 0 landed; each overrides what this page says elsewhere until it is rewritten.

- **One commit per coherent change**, the patch with its `build.md` row: a regression is then found by bisecting
  commits, as `0021`'s was found by bisecting patches.
- **kpx changes that alter behaviour are developed in a worktree of their own** (`../okapia-ppc`, its submodules
  bootstrapped), exported, then applied here: other sessions compile this checkout's `external/macemu`.
- **`0001` and `0004` are rewritten in place**, in that worktree, in one step each: the recorder's freeze at the
  first stray needs a line among `0001`'s, and 0004's wording counts blocks.
- **The translator is ours, after reading emu68's and PearPC's** (and Cemu's allocator): route G's conventions, the
  banked memory, the seam, the harness. Code is borrowed where its licence allows it (GPL-2.0-or-later, GPL-3.0, MPL-2.0; not PearPC's AArch64 translator, GPL-2.0 only), named in the file's header and in the patch; ideas freely. A memory management unit is not in
  kpx or SheepShaver; Mac OS 9.1 and later and Mac OS X need one, and PearPC's MMU path is the reference for that
  later step, which this translator does not preclude (its memory path stays one function).
- **Phase 1 is a targeted reading**, the skeleton's four or five decisions first (pinning, CR, chaining, memory),
  the references reopened whenever a form or a mechanism could be reused rather than written again.
- **The pinning map comes from the profile of Mac OS 8.6** (`OKAPIA_PPC_PROFILE`), not from a fixed list.
- **The M3 is the reference host** for every compared desktop reading; the M4's figures stay dated references.
- **OkapiaBench's canonical binary is built here** (Retro68 with GCC 16.1, `-DFAMILY`, `-DSHUTDOWN`, `ppcf`), its
  sha256 recorded in [Benchmarks](../../contributing/benchmarks.md); the interpreted reference is made with it.
- **The kernel keeps the flight recorder at level 1**: it costs nothing until started (the test is at decode).
- **The board's FP digest waits for Phase 2b**; **`cpuppc` stays 7400**; **the series goes upstream with the
  translator**, not before.

### Where it is written

1. **Sources** in `external/macemu`'s working tree, `SheepShaver/src/kpx_cpu/src/cpu/jit_arm64/`, behind
   `PPC_ENABLE_JIT_ARM64`, exported to `patches/macemu/` at each milestone (the FPU series' workflow,
   `0013`–`0015`). Its files take basenames found nowhere else on the kernel's `VPATH` (`ppc-jit-arm64.cpp`, not
   `jit_arm64.cpp`; `src/kernel/Makefile:324-325`, `:489`).
2. **First host: desktop Okapia, headless, on one Apple Silicon Mac**, named in every reading; every desktop reading
   that is compared comes from that machine; Pi readings are compared on one Pi, one kernel, one card (V3). It has the
   board's `kpx_cpu`, memory model and seam
   ([Desktop](../../topics/desktop.md)). Checked on an
   M3 (2026-11-28): the desktop builds in 15 s, and 7.6.1 with a Power Macintosh 9500 ROM reaches the Finder headless
   less than 18 s after the engine starts, the seam at 1000 Hz. Its PowerPC objects build with `-std=gnu++14 -w`
   under clang (`src/hosts/desktop/Makefile:173`), the kernel's with GCC, so the translator compiles under both, with
   warnings on for its own files.
3. **The core alone, no ROM needed** (`--rom` is optional and runs outside `tests/host`): the harness, first on macOS,
   written in `external/macemu` beside the patched kpx and
   exported. Not in the clone: it needs 0001's `VM_PORT_PLACES_GUEST`, and the clone is shallow, predates 0012 and
   carries none of Okapia's SheepShaver patches.
4. **Upstream SheepShaver second**, before the series is offered. The memory emitter has two forms from the start:
   - flat: a constant `VMBaseDiff`, which is REAL addressing, or DIRECT with `NATMEM_OFFSET`
     (`SS/MacOSX/config/config-macosx-aarch64.h:409`);
   - banked: `VM_PORT_PLACES_GUEST`, one unsigned compare against `gGuestLow`/`gGuestSize` and the cold path
     otherwise, which covers the zero page, Kernel Data and strays.
   A `scripts/build-native-sheepshaver.sh` gives a native SheepShaver for the homogeneous comparison
   ([Benchmarks](../../contributing/benchmarks.md#status)). Whether the Xcode project or `src/Unix`'s configure builds
   on arm64 macOS is not established; `scripts/build-native-basilisk.sh:34` excludes SheepShaver.
5. **Circle third**, as soon as the desktop boots (Phase 2b).
6. **Behaviour-changing patches in a worktree of their own.** Other sessions build in this checkout. The guards and
   `jit-test/` change nothing they compile; the interpreter fixes and a changed 0004 do. Those are developed in a
   separate worktree (`git worktree add ../okapia-ppc-fixes`), whose `scripts/bootstrap.sh` fetches and patches its own
   submodules; each fix is exported to that worktree's `patches/macemu/`, committed, and reaches this checkout's
   `external/macemu` through `scripts/apply-patches.sh`.

### Upstream form

A series from the first export, `patches/macemu/0016` onward:

1. The guards on kpx's switches (`0016`).
2. The harness (`0017`), with `test-powerpc.cpp`'s record mode for non-PowerPC hosts
   ([The harness](#the-harness-testppc)) in the same patch.
3. The interpreter fixes (Phase 0), one patch each.
4. The translator, behind `PPC_ENABLE_JIT_ARM64`, with a host interface of two functions and hosted defaults, as
   0012: memory (`MAP_JIT` and `pthread_jit_write_protect_np`, compiled and patched on the engine thread) and the
   poll. `codegen_arm64.h` is shared with BasiliskII by a symbolic link, as `SS/Unix` already shares files.
5. `--enable-jit-arm64` in `SS/Unix/configure.ac`.

New patches are numbered in landing order, since `apply-patches.sh` applies them in glob order. Only `0016` and `0017`
are fixed here; the fixes take `0018` onward as they land, and the translator, `--enable-jit-arm64`, and the 68k's
configure switch and `jit-test` each take the next free number when they land. A renumbering updates Phase 0, this
section, The tools, in order, the Deliverables and build.md's patch table in the same change. 0004's rewrite replaces it
in place (Phase 0).

`patches/macemu/` is the source of truth. The clone's branch (`jit-ppc`) is rebuilt from it before anything is
offered upstream; the 68k's configure switch and `jit-test` are exported to `patches/macemu/` the same way. Upstream
reads its own `jit` key (`sheepshaver_glue.cpp:184-191`). `macemu-jit`'s translator is a reference, not a source.

### Phase 0 — the reference and the instruments

**Progress (2026-11-28).** Landed in this checkout, uncommitted: `0016` (guards), `0017` (`testppc`, `compare.py`,
macemu-jit's 298 vectors, `extra.txt`, `selfmod.txt`, the random streams, `--spcflags-race`), `0018`–`0025`
(the fixes below, plus three this work found: the vector state left uninitialised, `spcflags` updates lost between
threads, `tw`/`twi` not decoded), `make -C tests/host check-ppc` with both digests pinned, the regeneration of
`ppc-execute-impl.cpp` from both Makefiles, the recorder started and dumped from Okapia (`OKAPIA_PPC_FLIGHT`),
`PPCEXTRA`, `ENGINE68K_WRAPS` with `scripts/check-wraps.sh`, `cpuppc`, and run.py's desktop-Okapia mode with
`-DFAMILY`, `-DSHUTDOWN`, `ppcf` in OkapiaBench's header and `MISSING`. Each fix was red in `testppc` before it, and
was developed in place rather than in a worktree: every one landed within minutes of being written. Findings on
the way:
- the kernel's `ppc-execute.o` made 16 soft-quad calls for the fused forms; it makes none after `0020`;
- every `twi 4,r3,0` that OkapiaBench's PowerPC code executes went through `execute_illegal` (the flight recorder,
  dumped at the first one, showed it is a null check after a cross-fragment call);
- macemu-jit's `vec_*` vectors read vector registers kpx never wrote (their `vspltisw` words are not decoded), so
  their results depended on what `operator new` returned until `0023`;
- `--spcflags-race` lost about 8,000 of 4,000,000 updates on an M3 before `0024`;
- `OKAPIA_TRACE=1` did bind the PowerPC half's `Sys_read`/`Sys_write` to the 68k's wrapper: `check-wraps.sh` refuses
  that link now;
- Mac OS 7.6.1 has no Gestalt `ppcf` (OkapiaBench prints `ppcf none`): on that System no software chooses a vector path
  through it, whatever the PVR ([`cpuppc`](#the-guests-processor-cpuppc)). With `cpuppc 750` it boots, reads
  `cput 00000108`, and OkapiaBench's checks are the 7400's;
- a first version of `0021` took the decode loop's `entry`, which is `execute()`'s argument, for the block's start:
  every block after the run's entry came out inverted and was never invalidated, and 7.6.1 ran into stale code at
  once (the CPU at `0x7c`, tens of millions of illegal instructions). `testppc` passed, its entry being its first
  word; the flight recorder hid it (twice the decoded entries, more whole flushes); bisecting the series on pristine
  copies, then on variants of the patch, found it. `selfmod.txt` now has a block before `execute()`'s entry
  (`ENTRY=`), and a desktop boot with OkapiaBench belongs to every change of the decode cache.

Then, on the M3 at rest with the canonical OkapiaBench (`0e655fad…`, Retro68 GCC 16.1, `-DSHUTDOWN`; results in
[Benchmarks](../../contributing/benchmarks.md)): 7.6.1 runs its 96 tests in 279.4 s, 8.6 in 458.7 s at 1280×800, each
ending with a Shut Down; **8.6 has no Gestalt `ppcf` either**, so on the Systems the Old World ROM boots, nothing
chooses AltiVec through it. The profile of 8.6 (`OKAPIA_PPC_PROFILE`, a sample at each visit of the seam) answers
where the time goes: at boot 93 % in the ROM's 68k emulator (64 % its code, 29 % its dispatch table); under
OkapiaBench 80 to 100 % native code in RAM, the ROM returning to 5–20 % in the Toolbox and QuickDraw phases. Both are
the translator's targets: an application's native code first, the emulator's dispatch for the System. Which GPRs
each class uses (the pinning map) needs `PPC_PROFILE_REGS_USE` per run mode, not written yet. Phase 1's reading is in
[PowerPC JIT designs](ppc-jit-designs.md).

Rewritten in place in the worktree `../okapia-ppc` (branch `ppc-kpx`), then landed here in one step: `0004`'s
wording (blocks in the decode-cache loop, instructions in the plain one), and the recorder frozen at the first stray
(`0001`'s `VM_FIRST_STRAY_HOOK` calls the port's `vm_first_stray`, which freezes the ring through `0022`'s
`ppc_flight_freeze`; the seam writes it). `testppc` checks the freeze: a dump after a stray ends on the access, the
instructions after it run but are not recorded. A 7.6.1 boot makes no stray at all. The first version of the hook,
inlined in every guest access, grew the kernel by 47 KB; `0001` now keeps the stray path out of line
(`vm_stray_access`, noinline and cold), and the kernel is 3,262 KB, 13 KB below its size before the hook.

**The pinning map, measured** (8.6 under OkapiaBench, `PPCEXTRA="-DOKAPIA_PPC_PROFILE -DPPC_PROFILE_REGS_USE=1"`,
`0026`'s `ppc_regs_use`, a share of GPR operands per five-second window): while the ROM's 68k emulator runs, r29 (the
dispatch entry), r24 (the 68k PC) and r27 (the next extension word) lead with 14–18 % each, then r3, r4, r6, r0, r1,
r5, r8; the 68k data and address registers r8–r22 stay under 2 % each. In native code, r0–r12 lead (stack, TOC,
arguments, temporaries), then r28–r31. **r0–r12, r24, r27 and r29**, sixteen registers, cover 87 to 100 % of the GPR
operands in every window; that is the skeleton's pinned set, which replaces the first choice of [Registers](#registers)
(`execute_68k`'s r8–r22). r31 and r30 come next if a seventeenth host register is free.

Still open in this phase: the board's FP digest (Phase 2b, decided) and the desktop fault handler.

- **`VM_CAN_ACCESS_UNALIGNED` dropped.** GCC 15 already compiles the byte-wise 32-bit accessor (`vm.hpp:109-123`) to
  `LDR`+`REV` in the `lwz` handler and `REV`+`STR` in the `stw` one (objdump of `ppc-execute.o`; clang's `lwz` the
  same; reproduced with a two-line C file at `-O2 -mcpu=cortex-a72`); the halfword forms are checked too. The 24 %
  memory cost of 2026-09-04 is therefore not byte reads; the bank checks (`vm.hpp:207-232`) are the candidate, to be
  measured by the profile. The [PowerPC engine](../../topics/engine-powerpc.md#cpu-kpx_cpu-interpreted) page is
  corrected in the same change.
- **`0016`, the guards**: `#ifndef` guards on the `PPC_*` switches (`SS/Unix/sysdeps.h:115-121`, `:124`) and on the
  decode cache's size (`DECODE_CACHE_MAX_ENTRIES`, a `static const`, `ppc-cpu.hpp:360`): today
  `-DPPC_FLIGHT_RECORDER=2` or `-DPPC_DECODE_CACHE=0` is overridden: with a `redefined` warning in the kernel's GCC
  build, silently on the desktop, whose `PPCFLAGS` carry `-w` (`src/hosts/desktop/Makefile:173`). Then `0017`, the
  harness
  ([The tools, in order](#the-tools-in-order)).
- **Interpreter fixes, `patches/macemu/0018…`** (after `0016` and `0017`), upstream candidates, one patch each, each
  with its test and each timed apart (three interpreted OkapiaBench runs before and three after, desktop Okapia headless
  on the first host, read with `run.py report`, one column per file, until its PowerPC boot mode gives `--repeat 3`,
  `tools/okapiabench/run.py:21`), all before the FP stream is pinned:
  - `mathlib_fmadd`/`fmsub` through `fma()`. Today they compute `((long double)x*y)+z`
    (`kpx_cpu/src/mathlib/mathlib.hpp:93-117`) with `SIZEOF_LONG_DOUBLE` 16 for both hosts
    (`src/common/sheepshaver/config.h:27`): software binary128 rounded twice on the Pi, 16 calls (8 `__multf3`,
    4 `__addtf3`, 4 `__subtf3`) in the kernel's `ppc-execute.o`. Apple clang's `long double` is 8 bytes on
    arm64 and it compiles the expression to one `fmadd` (10 fused instructions in the desktop's
    `cpu_ppc-execute.o`): the desktop already rounds once. So two known answers in `check_ppc_fpu` decide it: one where
    rounding x·y to double first differs from the fused result (red on the host, whose copy of mathlib `tests/host`
    compiles `-ffp-contract=off`), and one whose exact x·y+z lies within 2⁻¹¹³ of a midpoint between two doubles (red on
    the board, GCC's binary128 path); both run in `tests/host` and in the PowerPC trace build. A random stream almost
    never reaches a binary128 double rounding, so the digest is not the fix's test. `fma()` is the PowerPC's single
    rounding for `fmadd`/`fmsub`/`fnmadd`/`fnmsub`, the same on both hosts, and removes the soft-quad calls from every
    interpreted `fmadd` on the Pi. The single forms compute in double and round to float (`ppc-decode.cpp:413-414`,
    `ppc-operations.hpp:142-143`), twice even with `fma()`: they take `fmaf` on their single operands, with a known
    answer where the two roundings differ.
  - `fctiw` with RN = 0 rounds ties away from zero on AArch64 hosts (`op_frin` = `round()`,
    `ppc-operations.hpp:147`, used at `ppc-execute.cpp:858-863`) because `mathlib_lrint` is defined for x86 hosts only.
    Round half to even, as the architecture specifies.
  - `mtfsb1` never sets its bit: `execute_mtfsb` clears it and leaves setting it to `record_fpscr`
    (`ppc-execute.cpp:1107-1131`), whose body is compiled out (`:446-472`). `mtfsb1 30`/`31` cannot select a directed
    rounding mode. Set the bit directly; how often Mac OS executes it is not established.
  - Decode-cache invalidation that finds every block intersecting [start, end): blocks entered before the range,
    blocks spanning it, blocks hashed in skipped buckets.
  - `logging` initialised to false in `init_flight_recorder` (assigned only in `start_log`/`stop_log`,
    `ppc-cpu.cpp:183`, `:189`; `ppc-cpu.hpp:220`), upstream. In the same patch, a way to use it. Nothing starts it (the
    only
    `start_log()` is under `#if 0`, `sheepshaver_glue.cpp:938-940`), nothing Okapia installs dumps it (`dump_log` is
    called from a SIGSEGV handler Okapia never sets, `:835`), `ppc_cpu` and the glue's `dump_log` are file-static
    (`:726`, `:741`), and at level 2 `dump_log` prints GPRs, LR, CTR, CR and XER but not the FPRs and FPSCR it
    records (`ppc-cpu.cpp:211-221`, `:163-170`). The patch exports a start and a dump-to-path entry point, prints the
    FPRs in hex and FPSCR, and has `execute_illegal` dump once, at its first report, before the `ignoreillegal` test
    (`ppc-execute.cpp:59-66`; `ignoreillegal` defaults to true, `SS/prefs_items.cpp:100`, so `abort()` is not reached on
    Okapia).
  - `spcflags`' `set()`/`clear()` with `__atomic_fetch_or`/`__atomic_fetch_and` ([Risks](#risks)).
- **Okapia's side of the recorder**, an Okapia commit after the `logging` patch. The kernel keeps level 1 (decided
  2026-11-28: the test is at decode, so the recorder costs nothing until started; level 0 would save 512 KB of heap,
  `ppc-cpu.hpp:145-159`); the desktop keeps level 1 and takes level 2 through `PPCEXTRA` (about 13 MB for 32,768
  steps). Hosted, `OKAPIA_PPC_FLIGHT=1` starts it in `src/kernel/kernel_ppc.cpp` between `init_emul_ppc ()` and
  `emul_ppc ()` (`:191-192`; the desktop compiles that file), so the boot is covered (`start_log()` flushes the decode
  cache itself, `ppc-cpu.cpp:181-185`, and blocks decode again with `record_step`, `:651-656`). It dumps to
  `ppc-flight.log` in the folder desktop Okapia runs on (the `--work-dir` copy when given, beside
  `okapia-desktop.log`):
  - from `QuitEmulator` before `exit_emul_ppc` (`src/common/sheepshaver/main_okapia.cpp:347`, `:365`) and from
    `kernel_ppc.cpp` before its own `exit_emul_ppc ()` (`:194`);
  - at the first stray: the cold branch of `vm.hpp` (`:224-227`) sets a flag that `do_record_step`
    (`ppc-cpu.cpp:152`) tests, so the ring freezes on the 32,768 instructions up to the stray, and
    `powerpc_check_ticks` (`src/common/sheepshaver/cpu_ticks_okapia.cpp:129`) dumps it; dumping there without the
    freeze would lose the stray, since an interpreter past 33 MIPS overwrites the ring within a millisecond;
  - from a `sigaction` handler for SIGSEGV, SIGBUS, SIGILL and SIGTRAP that `src/hosts/desktop/main_desktop.cpp`
    installs when `OKAPIA_PPC_FLIGHT` is set or `jitppc` is on. `dump_log` uses `fopen`/`fprintf`, which are not
    async-signal-safe (`ppc-cpu.cpp:193-236`), so the handler writes through a descriptor opened when the recorder
    starts, formats into a static buffer, uses `write(2)` only, then restores `SIG_DFL` and raises again, so macOS's
    crash report still follows. Under the translator it also writes the loop-return ring, the current block and the
    pinned registers to the same file.

  With the recorder off, the decode-cache loop pays nothing (the test happens at decode); the plain loop, which runs
  every nested `execute()` (`ppc-cpu.cpp:587`), pays a load and a branch per instruction (`:740-742`).
- **Outside the series: 0004 rewritten in place.** It says instructions where the decode-cache loop counts blocks, in
  its message, its `ppc-config.hpp` hunk and its `ppc-cpu.hpp` hunk
  (`patches/macemu/0004-ppc-cpu-a-seam-for-a-port-with-no-thread-to-spare.patch:15-21`, `:43`, `:114-120`); the
  PowerPC engine page is corrected with it. A changed hunk makes `apply-patches.sh` refuse a tree that has the old one
  applied. The new 0004 is developed in the worktree above; once exported, it replaces the old one in this
  checkout's `external/macemu` in one step (`git -C external/macemu apply -R` with the old file, then
  `scripts/apply-patches.sh`), and that commit's message gives those two commands and
  `make -C src/kernel okapia-clean` for every other checkout.
- **No separate baseline campaign.** An interpreted OkapiaBench on the Pi takes an hour or more
  ([Benchmarks](../../contributing/benchmarks.md#okapiabench-2-on-the-macbook-pro-m4-both-engines-2026-11-27)) and goes
  stale with the kernel. Every Pi reading compares the preference off and on, one kernel, one card. Checked once: a
  translator build with the preference off equals a default build within noise.
- **The PowerPC profile** ([Instruments](#instruments)) is this phase's one measurement, and it stays.
- **The PVR 750/7400 experiment** becomes a preference in Phase 2 ([`cpuppc`](#the-guests-processor-cpuppc)), named
  in every reading after it.
- **Teaches**: where Mac OS 8.6 spends its time (native code, the ROM's 68k emulator, SheepShaver's opcodes, nested
  runs), how often it flushes code and over what ranges, and what the interpreter gets wrong.

### Phase 1 — readings

- **Route A, read (2026-11-28).** Kept as data:
  - its decline list and reasons, as a checklist of traps (`ppc-jit.cpp:3466-3479`, `:3525-3566`);
  - its 303 vectors, as seeds, with expected values recomputed by our interpreter;
  - the semantics it debugged: XER as four bytes, `bclrl` reading LR before writing it, `EXEC_NATIVE` setting pc
    after the op;
  - its `rom-harness`: real ROM blocks, registers seeded, all GPRs, CR, XER, LR, CTR and PC compared against a
    subset interpreter, blocks with memory accesses skipped; five bugs found, CR logical forms as no-ops among them
    (`external/macemu-jit/SheepShaver/rom-harness/README.md:1-14`, `:76-82`). The model for `testppc --rom`
    ([Fixed cases](#fixed-cases)).
  Its code is a reference, not a source: it is built around a memory model and a register cache we do not take.
- **PowerPC JIT designs, read, not built**, one page in the form of [Emu68](emu68.md),
  `docs/notes/research/ppc-jit-designs.md`, before Phase 2:
  - Dolphin `JitArm64`: register cache, CR representation, FPRF and FPSCR, block linking, invalidation on `icbi`,
    fast memory;
    - Emu68's `src/PPC_*.cpp`: a PowerPC guest on the Pi, bare metal, built from the 68k translator's parts (its block
    cache, return stack, pinned registers); the same questions, and what it borrowed from its 68k side;
  - PearPC's `cpu_jitc_aarch64`: the only one built for Mac OS workloads; its register mapping, CR/XER, flag
    liveness, MMU path and AltiVec;
  - Cemu's IML: whether an intermediate form and an allocator pay for themselves against direct emission;
  - dyngen's `ppc-translate.cpp`, in tree: block shape (spcflags at entry, `ppc-dyngen.cpp:57-67`; constant jumps
    followed, `ppc-translate.cpp:45`, `:565-590`; PC sync, `:179-183`) and what it leaves to handlers.
    All five are in `reference/` (`scripts/fetch-reference.sh`, cloned 2026-11-28: `emu68`, `dolphin`, `pearpc`,
  `cemu`, `dingusppc`), read and never copied without checking each file's licence. Output: the four or five decisions
  the skeleton takes, each with the reading behind it.
- **Apple's 68k emulators**, `docs/notes/research/apple-68k-emulators.md`, before Phase 3:
  - the ROM's 68k emulator as SheepShaver sees it: code at `ROMBase+0x460000`, dispatch table at `ROMBase+0x480000`
    with 8 bytes per opcode (`SS/rom_patches.cpp:747-749`), "Emulator start" at `0x36f900` (`:1067`), the ROM's last
    megabyte copied to `ROMBase+0x400000` (`:728`); its registers: r8–r22 = D0–A6, r1 = A7, r24 = 68k PC, r25 = SR's
    high byte, r27 = the next extension word, r29 = the dispatch entry, r30 = the emulator's address, r31 =
    EmulatorData (`sheepshaver_glue.cpp:232-246`, `:570-592`); which 68k it emulates, from the public documentation,
    not assumed;
  - how an instruction is dispatched, read from the profile and a trace of dispatch entries;
  - Mixed Mode, and the interrupt path (`HandleInterrupt`, `sheepshaver_glue.cpp:961-1046`);
  - the DR emulator (`jit68k`, Apple's 68k → PowerPC recompiler): upstream disabled it outright
    (`PrefsFindBool("jit68k") && 0`, `SS/emul_op.cpp:298-299`), and why; what enabling it would take on Okapia
    (remove `&& 0`; place `DR_EMULATOR_BASE` and `DR_CACHE_BASE`, `SS/include/cpu_emulation.h:32-35`, as banks;
    check whether its generated code is announced); whether it compounds with a PowerPC translator.
  Sources: public documentation first (Inside Macintosh: PowerPC System Software, on the 68k emulator and Mixed Mode),
  then `reference/supermario`, read and never copied. SuperMario is a 1994 source, so a behaviour seen there is a
  hypothesis for the Old World ROMs until a trace confirms it.
- **Teaches**: how others represent CR, link blocks and reach memory for a PowerPC guest; how Apple ran 68k code on
  the PowerPC.

### Phase 2 — the skeleton, in its final shape

**Phase 2 progress (2026-11-28).** Written in the worktree `../okapia-ppc` (branch `ppc-kpx`), `patches/macemu/0027`
on: `SheepShaver/src/kpx_cpu/src/cpu/jit_arm64/ppc-jit-arm64.cpp`, entered from `execute()` at depth 1 in place of
the decode-cache loop (`enable_jit_arm64`, from SheepShaver's `jit`, which `kernel_ppc.cpp` copies from the card's
`jitppc`; desktop `OKAPIA_JIT_PPC=1`; "PowerPC translator running" in the log). The skeleton: every form a call to
its handler from inside the block, r0–r12, r24, r27, r29 in `w5`–`w15`, `w24`–`w28`, stored and reloaded around
each call, CR in `w22`, the PC stored before each call, the block left when a handler leaves `spcflags` non-empty.
Coherence is the simplest form of the plan's: a bit per 64 bytes (`code_bits`), and an invalidation over one forgets
every translation at the next return to the loop; no epoch, no source compare yet. The poll is the clock-paced one,
hosted (`mach_absolute_time`), calling `powerpc_check_ticks` once a millisecond; `Recalibrate` is not split.
`testppc-jit` (built in `0017`'s `Makefile` when the translator's file exists) equals the plain loop on all 322
vectors and both streams (`a9d5c9fb92f6f474`, `d85a9beb6a5bdff1`), also with `PPC_JIT_BLOCK=1` and `PPC_JIT_PIN=0`.
Desktop 7.6.1 reaches the Finder and OkapiaBench's 15 checks that a 90 s run reaches equal the interpreter's (M3,
headless, two runs side by side): at 0.4–0.5× the interpreter's speed, `cpu_codegen` 0.08× (every
`MakeDataExecutable` over translated code forgets everything).
Then the first forms (still `0027`, rewritten as it grows like `0012`, since a later patch over a file an earlier one
creates defeats `apply-patches.sh --check`): `addi`, `addis`, `add`, `subf`, `and`, `or`, `xor`, the immediate logical
forms, `rlwinm`, the four compares, `b`, `bc` (a side exit), `bclr`, `bcctr`, `mfspr`/`mtspr` of LR and CTR, and the
D-form loads and stores with update. One CR field lazy in NZCV with its kind, materialised (`CSET`×3, `ORR`×3, `LDRB`
of XER.SO, `BFI`) before a handler, an exit, another field's compare or a branch on SO; record forms are `CMP wD, #0`.
LR, CTR and CA stay in the register file: sixteen pinned GPRs and five fixed roles (`x19` regs, `x20` the block's
host base, `x21` its size, `w22` CR, `w23` the budget) leave `x0`–`x4`, `x16`, `x17` as temporaries. The memory path is
the plan's (`ADD`, `MOVZ`, `SUB`, `SUB`, `TBZ`, `LDR [x20, x16]`, `REV`); the cold stub calls `vm.hpp`'s own routing in
C, saving `x0`–`x15` and NZCV, rather than routing in assembly. `vectors/jit-forms.txt` (`0028`, 4,028 vectors from
`gen-jit-forms.py`) covers these forms and conventions; a translator reading an unsigned compare as signed fails 134.
7.6.1: every OkapiaBench check of a 90 s run equal, `cpu_recurse` 3.4×, `cpu_calls` 2.7×, `cpu_sort` 2.1×, the
Toolbox tests 1.0–1.9×, `cpu_chase_*` 1.0×, `cpu_codegen` still 0.07×.
Then chaining: a static exit is a `B` to the next word until the loop patches it into a direct branch to the target's
translation (no waiting lists: the exit hands its site to the loop, which links it if no flush came between); `bclr`,
`bcctr` and handler branches look up a 65,536-entry table inline (`EOR`, `UBFX`, `ADD`, `LDR`, `EOR`, `CBNZ`, `LDR`,
`BR`); the budget (4,096, `w23`) is spent by backward transfers and lookups, which also read `spcflags` and leave
when one is set. Harness: `testppc-jit` equal on all 4,350 vectors and both streams under every switch
(`PPC_JIT_BLOCK=1`, `PIN=0`, `CHAIN=0`, `LUT=0`, `LUT_BITS=0`, a 256 KB arena, `BUDGET=1`, `HELPERS=1`, `MEM=0`);
its three timing loops (register, load/store, `bl`/`blr`) run 13×, 9× and 7.5× faster than `testppc`. A finding on the
way, not the translator's: OkapiaBench's header read `2040-02-06 06:28:15` in some translated runs. The Time global
(`0x20c`) holds `0xffffffff` for a while early in 7.6.1's boot until the host's next one-second write
(`board_desktop.cpp:288`), and a fast enough Macintosh starts OkapiaBench inside that window; bisecting chaining by
kind, range and budget pointed at the 68k emulator's backward links, which only make it faster, and a run with the
same switches came out right the next time. The checks are unaffected.
Then coherence (still `0027`): a block keeps its source words (a bump arena of 512 K words), and an invalidation
over it marks it rather than forgetting everything. A mark is a patched word: the entry's first instruction becomes a
branch to the block's own exit, so the loop, a chained branch and the lookup table all reach the loop instead, which
compares the source with memory: equal, the word goes back (`kept`); different, the block is translated again, in
place when it is the last code emitted (`cpu_codegen`'s case), otherwise after the rest with its old entry branching
on to the new one, and an entry translated 256 times so makes the loop forget everything. It is 0012's epoch and
compare marked per block: a range invalidation looks up the blocks that can touch it (a start at most 63 words
before it) and costs nothing elsewhere, and no instruction is added at a block's head. `selfmod.txt` (`0017`) gains
five cases: a linked call into a rewritten body, a return into rewritten code, a range 168 bytes into its block,
`cpu_codegen`'s pattern 5,000 times and two blocks rewritten in turn. OkapiaBench, every check equal on 7.6.1
and 8.6: `cpu_codegen` 0.49× and 0.69–0.76× the interpreter (0.07× and 0.09× before), 300,000 rewrites of which 299,998
retranslated in place. What is left there is the host's: each rewrite costs two instruction-cache syncs (the mark,
the new code), about 90 ns each on the M3 whatever their size (`sys_icache_invalidate` or `DC CVAU`/`IC IVAU` and
barriers by hand), against 210 ns for the interpreter's whole iteration; a head check in data instead of a patched
word would save one sync and cost every block entry two instructions, which the measured workloads do not justify.
Then the test modes (`0027`, beside the bisect switches; listed in `jit-test/README.md`): `PPC_JIT_PARANOID=1`
compares every block the loop enters with its source, marked or not, and logs code changed with no invalidation;
`PPC_JIT_POISON=flags,scratch,shadow` fills NZCV, `x1`–`x4`, `x16`, `x17` (and `x0` after a handler), or the register
file's copies of the pinned GPRs with `0xdeadbeef` at every block entry and handler return (no block ignores
incoming flags here, CR being whole at every entry, so `flags` poisons them everywhere they are dead);
`PPC_JIT_IRQ=n` triggers an interrupt every n returns to the loop, SheepShaver's glue raising `INTFLAG_VIA` first
(`ppc_jit_arm64_irq_hook`), as the tick does; `PPC_JIT_FLUSH=n` forgets every translation and `PPC_JIT_MARK=n`
marks them all every n returns. The harness is equal under each (and under `BLOCK=1`, `PIN=0`, `CHAIN=0`,
`LUT_BITS=0`, a 256 KB arena, `BUDGET=1`, `HELPERS=1`, `MEM=0`). OkapiaBench, every check equal: 7.6.1 with
`IRQ=500`, with `FLUSH=20000` (282 flushes), with `PARANOID=1` (no unannounced change in the whole run: the decode
cache's contract holds for 7.6.1 as far as the loop sees), with `MARK=5000` and every poison at once (2.4 M marks,
2.1 M kept); 8.6 with `IRQ=500` and `FLUSH=20000` together. Under `IRQ` the guest's clock runs fast, so its times
are not speeds. A quiet run of both afterwards, every check equal: by geometric mean over the 95 timed tests 2.85×
the interpreter on 7.6.1 and 3.62× on 8.6 (2.81× and 3.51× before coherence), processor 2.9× and 3.0×, Embench
4.6× (by `gsf`), `cpu_codegen` 0.49× and 0.69×.

Its first commit carries the conventions every later form obeys. 0012 had its four rules from its first form
(`0012:641-659`); changing the register map, CR or the exits after the harness and a boot have passed would rewrite
every emitter, thunk and exit stub. The first commit holds:

- the register map and four thunks: enter, exit to the loop, interpreter handler, C call (0012's shape,
  `0012:802-917`);
- CR held in `wCR` and materialised at every exit;
- the flag-free memory path and its cold stub;
- side exits, direct chaining, the inline `bclr`/`bcctr` lookup and the budget;
- a loop of its own with the clock-paced poll;
- epoch coherence and the per-instruction code-buffer bound;
- tables and arena claimed at start;
- exit, decline and interpreted-form counters, the test modes, the bisect switches with `PPC_JIT_LOCKSTEP`,
  `PPC_JIT_PARANOID`, and on hosted builds the loop-return ring and the translator's part of the fault report
  ([The tools, in order](#the-tools-in-order), item 6).

Instruction set: `addi`, `add`, `rlwinm`, `cmp`, `b`, `bc`, `lwz`, `stw` and one SheepShaver opcode — enough for the
harness's timing kernels (V1). Every other form goes through its handler from day one.

#### Registers

- **Pinned across blocks**: loaded once at entry, stored once at the exit to the loop and around interpreter
  handlers, never around a block (0012's rule 1). `macemu-jit`'s cache is block-local and gives up on any block that
  holds a `bc` (`ppc-jit.cpp:3905-3909`); Emu68 and 0012 pin ([Emu68](emu68.md#the-four-decisions)).
- **Host budget**: `x0`–`x17` and `x19`–`x28`, 28 registers. `x18` is never used (Apple's platform register; one map
  serves both hosts); `x29`/`x30` are the frame and the link. Fixed roles: `regs`, the memory base, the block bound,
  the budget, CR (packed), CA, LR and CTR — eight, against the 68k's five (`0012:716-726`). With about five
  temporaries, 14 to 16 guest GPRs remain, depending on whether CA shares CR's register and whether the block's low
  bound is a `MOVZ` constant. Pinned registers are written only as W registers.
- **Which ones is decided by a count.** `PPC_PROFILE_REGS_USE` counts every `gpr()` access (`ppc-cpu.hpp:60-74`); it
  is extended to count per `XLM_RUN_MODE` and to count `fpr()` (`:111-114`), and printed in the five-second report
  instead of the destructor (`ppc-cpu.cpp:428-440`). First choice: the registers `execute_68k` hands the ROM's
  emulator (r1, r8–r22, r24, r25, r27, r29, r31, with r0, r23, r26, r28 and r30 set too,
  `sheepshaver_glue.cpp:563-591`), revised by the count; compiled code by the PowerPC ABI wants r1, r2, r3–r12 and the
  callee-saved registers from r31 down. If one map cannot serve both, the next step is a second map for the
  emulator's code (`ROMBase+0x460000` onward) with a store/load stub on edges between the two regions.
- **C calls**: guest registers in `x19`–`x28` survive. Those in `x5`–`x17` are saved with NZCV by one call thunk, as
  0012's `call_thunk` saves A0–A7 (`0012:898-917`). A handler reads the register file from memory, so every dirty
  pinned register is stored before it and reloaded after.
- **FPRs**: a pinned subset in V registers, the rest in `regs`. `v8`–`v15` keep their low 64 bits across C calls
  (AAPCS64); the call thunk saves the others that hold FPRs. On the board, Circle saves `q0`–`q31` on IRQ when built
  with GCC 12 or later (`sysconfig.h:465-478`, `exceptionstub64.S:105-121`). AltiVec registers stay in memory.

#### Condition register and XER

- **CR in one host register**, `wCR`, in kpx's packed layout (`ppc-registers.hpp:30-104`). A `bc` on a bit that is
  not lazy is one `TBZ`/`TBNZ` on bit 31−BI; `crand`/`cror`/`crxor`/`creqv` are `UBFX`/`EOR`/`BFI` on `wCR`; `crclr`
  and `crset` one `BFC`/`ORR`; `mtcrf` is `AND`/`BIC`/`ORR` with `field2mask` (`ppc-cpu.cpp:284-295`), through a
  temporary when the mask is not a logical immediate.
- **One lazy field in NZCV**: the last field written by `cmp`/`cmpl`/`cmpi`/`cmpli`, `fcmpu`/`fcmpo` or a record
  form, whatever its crfD (`ppc-execute.cpp:345-353`). Its kind is kept with it:
  - signed compare: LT, GT, EQ;
  - unsigned compare: LO, HI, EQ;
  - FP compare: MI, GT, EQ, and VS for unordered, which kpx puts in the SO position (`:796-805`).
  Record forms compute with the plain instruction, then `TST wD, wD`. `record_cr0` copies XER.SO at record time
  (`ppc-cpu.hpp:121-124`), so materialisation reads the SO byte; an OE form or `mtxer` between record and use
  materialises first.
- **NZCV discipline**: while a field is lazy, nothing the translator emits for itself sets flags. The CTR decrement is
  `SUB` + `CBZ`/`CBNZ`, never `SUBS` (kpx decrements CTR whatever the condition, `ppc-execute.cpp:315-326`); the memory
  check is flag-free; carry forms take their 64-bit flag-free form; divide fix-ups use `CBZ`; the call thunk saves
  NZCV.
- **Materialised into `wCR`** at every exit, side exit, handler call and return to the loop, so a chained successor
  always enters with CR complete. `regs.cr` is reloaded after `check_spcflags`, because `HandleInterrupt` ORs the 68k
  interrupt bit into it (`sheepshaver_glue.cpp:978-983`, copied back at `ppc-cpu.cpp:515-523`), and after an
  `EMUL_OP`, which restores CR masked (`sheepshaver_glue.cpp:240-243`).
- **Liveness across exits** comes only when the exit counters show the cost, with a POISON mode that tests it.
- **XER**: four bytes, and `set_ov` also sets SO (`ppc-registers.hpp:108-146`). CA lives in a host register as 0 or
  1; SO, OV and the byte count stay in `regs`. OE forms go through the handler until the counter says otherwise.
  `lswx`/`stswx`, `mtxer`, `mfxer` and `mcrxr` store CA before the call and reload it after.

#### Loads and stores

- **Okapia's routing is kept**: below `0x3000` to the zero page, the two Kernel Data windows to their array, anything
  outside [`gGuestLow`, `gGuestLow + gGuestSize`) to a counted 4 KB stray page, the block otherwise
  (`vm.hpp:207-232`). Dropping it would let a stray guest store reach host memory, the code arena included
  (`jit_arm64_circle.cpp:40-45`); on a complete 7.6 boot the stray count stays at zero
  ([PowerPC engine](../../topics/engine-powerpc.md#memory-layout)).
- **Fast path, flag-free**: `ADD w0, wRA, #d` (or `wRB`) · `MOVZ w1, #0x1000, LSL #16` (`gGuestLow` is fixed at
  `0x10000000`, `src/common/sheepshaver/mac_layout.cpp:22`; hoisted per block) · `SUB w1, w0, w1` ·
  `SUB x2, x1, xSize` (negative iff the offset is below `gGuestSize`) · `TBZ x2, #63, cold` · `LDR wD, [xBase, x1]` ·
  `REV wD, wD`. One bound is enough because the block starts above `0x3000` and ends below both Kernel Data windows;
  `mac_layout.cpp:56-62` checks only `0x68ffe000`, so an init assertion adds `0x5fffe000`
  (`SS/include/cpu_emulation.h:38`). Like `vm.hpp`, the check tests only the first byte's address.
- **Cold path**: a stub emitted once, reached by `BL`, taking `w0` = EA and resuming the access at the host address
  `vm.hpp` would give, in its order: zero page, the two Kernel Data windows, stray (count and first address). It uses
  only `x16`/`x17`, keeps NZCV and calls no C, so no pinned register is spilled. Its hits are counted by bank. How hot
  the zero page is under the 68k emulator is not established (the `XLM_*` words at `0x2800`–`0x285c`,
  `SS/include/xlowmem.h:29-56`, are read by absolute `lwz` in ROM patches, `rom_patches.cpp:1121-1125`); if the counter
  shows it hot, it becomes a second inline test, as the interpreter tests it first.
- **The guest frame buffer lies inside the block** (`mac_layout.cpp:45`), in Normal memory: unaligned `LDR`/`STR` are
  safe for every guest access. Only the output frame buffer is Device memory ([Display](../../topics/display.md)).
- **Forms**: `lwbrx`/`lhbrx`/`stwbrx`/`sthbrx` are plain accesses without `REV`; `lha` = `LDRH`, `REV16`, `SXTH`;
  `lfd` = `LDR X`, `REV X`, `FMOV D`; `lfs` = `LDR W`, `REV`, `FMOV S`, `FCVT D,S`; `stfd` = `FMOV X`, `REV X`, `STR`;
  `stfs` extracts bits (Phase 4). `lmw`/`stmw` do one check over [ea, ea+4n), then one access per register into
  pinned host registers; the handler runs if the check fails.

#### Blocks and chaining

- **A block** runs up to 64 instructions (`0012:2754`) and ends at an unconditional transfer: `b`; `bclr`/`bcctr`
  with no condition; a SheepShaver opcode; `isync`, or an `icbi` that starts a new range and so may flush
  (`ppc-execute.cpp:1262-1281`). A `bc` is a side exit, as 0012 translates `Bcc` (`0012:1767-1797`): taken, it goes to
  a stub patched into a direct branch once the target exists; otherwise the block goes on. Block ends do not come from
  kpx's cflow, which marks every branch as an end (`ppc-decode.cpp:188-206`). A branch to the block's own head is an
  internal loop edge that spends the budget (`0012:655-659`).
- **An unconditional `b` ends the block and chains** with one host `B`. Following it, as dyngen's
  `FOLLOW_CONST_JUMPS` does (`ppc-translate.cpp:45`, `:565-590`), copies the target into every predecessor; not
  following keeps each block one contiguous [start, end), which keeps invalidation exact.
- **`bc` semantics**: CTR is decremented whatever the condition (`ppc-execute.cpp:315-326`); the `bclr`/`bcctr`
  target is the register & ~3, read before LK writes LR, so `bclrl` jumps to the old LR (`:328-333`). An
  `EXEC_NATIVE` with FN set continues at LR (`sheepshaver_glue.cpp:268-273`) and takes the same lookup.
- **Indirect lookup** emitted inline at each site, like 0012's `emit_lut_jump` (`0012:1094-1113`), so the host's
  predictor sees one `BR` per guest site; hashed on pc >> 2, with the high half folded in. The ROM's 68k emulator is
  the indirect branch to serve first (Phase 3).
- **The budget** is spent on backward transfers and table jumps, as in 0012; it bounds the time between two returns
  to the loop, where interrupts and the seam are seen.
- **Code-buffer bound per instruction**: room for the largest form and every exit still to come before each
  instruction, as 0012 since 2026-11-26 (`0012:2881-2897`). The worst PowerPC cases are `lmw`/`stmw` from r0
  (32 accesses) and `lswi` of 32 bytes.

#### Calling the interpreter

- **A handler** is called as `pf(cpu, opcode)`: kpx keeps word 0 of the member pointer on the GNU ABI
  (`nvmemfun.hpp:43`, `:61-70`), and dyngen calls `ii->execute.ptr()` the same way (`ppc-translate.cpp:1512-1522`).
  Before the call: pc stored (branch, sheep and illegal handlers read it), CR and FPRF materialised, CA, the dirty
  pinned GPRs, LR, CTR and any FPR held in a V register stored. After: reloaded.
- **After a handler, the block goes on** when the form is `CFLOW_NORMAL` and cannot flush, nest or set spcflags, as
  dyngen does (`ppc-translate.cpp:1534-1555`); spcflags are tested after the call. It ends after `icbi` and `isync`,
  which may invalidate the running block, after a SheepShaver opcode, which may nest or quit
  (`sheepshaver_glue.cpp:253-280`), and after any handler that leaves spcflags non-empty. 0012 ends the block after
  every handler (rule 3, `0012:651-654`); with every form a handler in the skeleton, that rule would make every block
  one instruction. `PPC_JIT_BLOCK=1` keeps it reachable for bisection.
- **A block that ends at a handler** (above) leaves the next instructions to the interpreter while they would end a
  block too, keyed by the decoded `instr_info` entry (primary opcode plus XO), never by a field two forms share:
  0012's FMOVEM pitfall. A `CFLOW_NORMAL` form left to the interpreter, vector forms included, is a handler call
  inside the block, not a run in the interpreter.
- **No guest exception model.** kpx raises no program, DSI, alignment or FP exception:
  - `sc` is `execute_illegal` (`ppc-execute.cpp:985-993`);
  - `tw`/`twi`, `mtmsr`, `isel`, `stfiwx` and `fsqrt` are not decoded and run `execute_illegal`, which prints and
    skips while `ignoreillegal` is set (`:57-66`; default true, `SS/prefs_items.cpp:100`). `tw`/`twi` are decoded since
    `0025`, `stfiwx` since `0054` (upstream's, 2026-12-08);
  - `mfmsr` returns `0xf072` (`ppc-execute.cpp:1146-1150`); unknown SPRs read 0 and ignore writes (`:1152-1195`).
  The translator calls `execute_illegal` for the same opcodes and needs no precise state beyond a handler call's.
- **Nesting**: at `execute_depth > 1` the interpreter runs, until the profile says nesting matters.

#### The seam, interrupts and `spcflags`

- **A loop of its own** at depth 1: lookup, call, spcflags test, poll. kpx's JIT loop calls no seam
  (`ppc-cpu.cpp:587-620`); 0004 added it to the two interpreter loops only.
- **The poll by the clock**: `jit_ppc_host_poll` at every return runs the seam's work (input, Ethernet, clock, PRAM
  watchdog, the five-second line) only when a millisecond of guest time has passed: the AArch64 generic counter
  (`CNTVCT_EL0`) against its frequency (`CNTFRQ_EL0`) divided by 1,000 and by `GuestClockSpeed()`, compared in
  counter ticks. After the seam it sets `jit_polled`: on the NanoKernel 2 route the loop serves the decrementer only
  then, and without it 9.x waited for its decrementer forever
  ([NK2 on the Pi](nk2-on-pi.md#the-translator-on-the-pi-kernel)). One function on both hosts
  ([Host side](#host-side)). `powerpc_check_ticks` is split into `Recalibrate` and the work
  (`cpu_ticks_okapia.cpp:88-113`, `:129-167`). With the translator on, the counted calls of the decode-cache loop and
  `do_interpret` (`ppc-cpu.cpp:704-709`, `:754-758`) also go through the clock-gated poll and `Recalibrate` is
  skipped: one clock for both drivers, and nested runs under an `EMUL_OP` are still served. Interpreter mode is
  unchanged. Under the translator, the quantum in the five-second line is not a speed, as the 68k's `k opcodes` are
  not.
- **Everything on the emulation thread**, between blocks, never from the tick IRQ. Before any `check_spcflags`, every
  guest register is in `regs`, and all are reloaded after (`interrupt_copy`, `ppc-cpu.cpp:485-506`).
- **`spcflags` is reloaded from memory at every test**, never kept in a register across blocks: the tick sets it from
  an IRQ on Circle and from another thread on the desktop (`tick_okapia.cpp:185-191`,
  `src/hosts/desktop/board_desktop.cpp:240-256`).

#### Coherence

- **The contract is the decode cache's**: code changed without `icbi`/`isync`, `FlushCodeCache` or `MakeExecutable`
  runs stale, as on hardware. The translator adds no requirement; that it adds none is inferred from 7.6 and 8.6
  booting with the decode cache, not proven. `PPC_JIT_PARANOID` measures it ([Code that changes](#code-that-changes)).
- **Epoch and source compare**, as 0012: a flush over translated code raises the epoch, and a block of an older epoch
  is compared with its source before it runs again. `code_bits` (one bit per 64 bytes) keeps flushes over memory with
  no translation free, which CFM's loads into fresh memory are.
- **Fed by kpx's own hook**: `FlushCodeCache` already reaches `invalidate_cache_range` (`sheepshaver_glue.cpp:728-732`),
  so no Okapia glue is needed, unlike the 68k's hook in `src/common/main_okapia.cpp:365-386`. Translated `icbi`/`isync`
  keep the interpreter's decode cache coherent too, since declined blocks run from it.
- **Every `OP_RESET` after the first** forgets all translations and raises the epoch; `OP_RESET` flushes nothing today
  (`SS/emul_op.cpp:286-296`).
- **ROM**: `MakeExecutable` skips it (`platform_bits_okapia.cpp:196-204`) and it is writable in direct addressing
  (`SS/Unix/sysdeps.h:107-109`). Whether translations there are checked like RAM's or kept is decided in this phase
  and written down with its vector.

#### Tables and memory

- **No allocation in the loop, from the first commit.** The translator's tables are claimed with the arena at its
  first start. kpx's `block_cache` stays the interpreter's, since its `lazy_allocator` calls `new pool` as blocks are
  made; preallocating its pools at `init_emul_ppc` is an upstream candidate.
- **Sized before any code**:
  - code arena: 16 MB, shared with the 68k translator (Phase 2b);
  - block table: open addressing, a fixed number of entries;
  - return table: direct-mapped, 65,536 × 16 B = 1 MB, as 0012;
  - epoch slots;
  - source copies in a bump arena, reset at every flush;
  - an exit-site pool;
  - `code_bits`: one bit per 64 B of the 32-bit space, 8 MB, as 0012 (`0012:2702-2703`).
  When any one runs out, everything is flushed and the flush is counted. All are logged with the free heap, as
  `src/kernel/kernel.cpp:573-577` does for the 68k after each restart.
- **The kernel**: no size to aim at (AGENTS.md; [Decisions](../../project/decisions.md#kernel_max_size-of-16-mb),
  2026-11-28). The build checks `_end` against the reservation and fails past it (`src/kernel/Makefile:689-697`).
  The translator's growth of the image and `.bss` is stated with its reason; its tables live on the heap, never in
  `.bss` (route A's were 4.86 MB of `.bss`, [68k JIT](jit-68k.md#routes)).

#### Restarts and Shut Down

- **Restart in place**: a PowerPC Restart resets the nanokernel inside the engine; `ether_reset()` at `OP_RESET` runs
  the firmware and returns to the same Macintosh when the startup is unchanged
  ([Startup and shutdown](../../topics/startup-and-shutdown.md#restart-from-mac-os),
  `platform_bits_okapia.cpp:134-178`).
  It runs inside an `EMUL_OP`, so the arena's write pointer is reset only at the next return to the loop at depth 1:
  no translated frame may return into rewritten code.
- **Shut Down** reaches `QuitEmulator` from a handler (`EMUL_RETURN`, `sheepshaver_glue.cpp:259-261`); `exit_emul_ppc`
  deletes `ppc_cpu` before `XPRAMExit` and `DiskExit` (`src/common/sheepshaver/main_okapia.cpp:363-378`). The
  translator's state is not a member destroyed with `ppc_cpu`; it frees and unmaps nothing, and no translated frame is
  resumed: `halt()` and `reboot()` never return (on the desktop, `_exit` and `execv`,
  `src/hosts/desktop/main_desktop.cpp:522-547`).

#### Host side

- **Hooks named for this translator**, `jit_ppc_host_alloc_code` and `jit_ppc_host_poll`, behind `JIT_PPC_OWN_MEMORY`
  and `JIT_PPC_OWN_POLL`, never the 68k's names: the rename lists only the symbols the PowerPC half defines
  (`src/kernel/Makefile:676-683`), so a reference to a 68k-only name binds to the 68k's definition on both hosts.
- **`jit_ppc_host_poll`** lives in `src/common/sheepshaver/cpu_ticks_okapia.cpp`, beside `powerpc_check_ticks`,
  which the existing wildcards compile into the PowerPC half on both hosts. Both builds define `JIT_PPC_OWN_POLL`;
  kpx's own poll stays in `0027` for a SheepShaver without Okapia, and no host of Okapia's uses it. On the desktop
  every PowerPC definition becomes local after `ld -r -exported_symbol _OkapiaRunPowerPC`, so a poll in
  `board_desktop.cpp`, where the 68k's lives, could not reach `powerpc_check_ticks`.
- **Its clock is the architecture's**: the translator exists only on AArch64, where the generic counter is readable
  at EL0 on macOS and at EL1 under Circle. Measured on an M3 over 50 million reads: `CNTVCT_EL0` under 1 ns,
  `mach_absolute_time` 5 ns (kpx's poll; 2 % of the engine thread in the profile below), `SDL_GetTicksNS` 13 ns (the
  desktop's `CTimer`), and Circle's `CTimer::GetClockTicks` divides by `CNTFRQ`. The counter agreed with
  `mach_absolute_time` to the microsecond over 1.5 s; `CNTFRQ_EL0` reads 1 GHz there, 54 MHz on a Pi 4.
- **`jit_ppc_host_alloc_code`** lives in `src/hosts/circle/jit_ppc_circle.cpp`, added to the PowerPC `PLATFORM_SRCS`
  (an explicit list, `src/kernel/Makefile:211-219`), and calls the shared `ExecMemArena()`. The desktop takes the
  hosted `MAP_JIT` default; emission, patching and flushes happen only on the engine thread
  (`main_desktop.cpp:943-947`), never on the tick's.
- **Emitter rules**: ARMv8.0 encodings only (Circle compiles the Pi 4 kernel for `cortex-a72`,
  `libs/circle/Rules.mk:111-112`), no LSE; every emission and patched branch between `write_begin` and `write_end`,
  then the cache maintenance (`0012:727-741`, `:2711-2719`); never `SyncDataAndInstructionCache` per block
  ([68k JIT](jit-68k.md#executable-memory-is-reachable)).
- **The once-or-twice rule restated** in the same change: architecture.md and build.md say a symbol the PowerPC half
  references cannot be defined in the shared half, yet `MacRamClaim` and `FwOutputClaim` are called that way
  (`main_okapia.cpp:144`, `:387`). What renames is what the PowerPC half defines; what fails is the shared half calling
  a name both engines define.

#### Preference, switch and boot menu

- **The upstream translator reads SheepShaver's own `jit`** (`sheepshaver_glue.cpp:184-191`); the series needs no
  Okapia key.
- **On the card, `jitppc`**, declared in `platform_prefs_items` outside `#ifdef SHEEPSHAVER`
  (`src/common/prefs_okapia.cpp:57-118`; undeclared, it would be dropped, `:109-111`; why outside, under
  [`cpuppc`](#the-guests-processor-cpuppc)). `kernel_ppc.cpp` copies it onto `jit` in the PowerPC engine's private copy
  right
  after `PrefsInit` (`src/kernel/kernel_ppc.cpp:77`). Without that copy the card's 68k `jit true`, which SheepShaver
  also parses (`SS/prefs_items.cpp:58`), would turn the PowerPC translator on.
- **The mode is fixed at `init_emul_ppc`.** `jitppc` joins `TFirmwareStartup` and `FirmwareStartupSame`
  (`src/common/okapia_firmware.h:43-49`, `src/common/okapia_menu.cpp:1019-1038`), so a change at an in-place restart
  resets the board; today it would be ignored in place.
- **`OKAPIA_JIT_PPC=1`**, in the sheepshaver branch (`src/kernel/Makefile:120-135`): `-DPPC_ENABLE_JIT_ARM64
  -DJIT_PPC_OWN_MEMORY -DJIT_PPC_OWN_POLL`, and with `OKAPIA_TRACE=1` `-DJIT_PPC_REPORT_DECLINES` (as `:78-81`). The
  translator joins the kpx `CPU_SRCS` and its directory `VPATH`. It combines with `OKAPIA_JIT_ARM64=1` in one image,
  one translator per engine; `okapia-clean` when switching (`:702-705`).
- **Desktop**: `PPC_CPU` gets the same file, `PPCFLAGS` `-DPPC_ENABLE_JIT_ARM64=1 -DJIT_PPC_OWN_POLL`. It stays off by
  default until OkapiaBench's checks equal the interpreter's, then is on for arm64, as the 68k's is
  (`src/hosts/desktop/Makefile:61-70`).
- **Boot menu**: `OKAPIA_TRANSLATOR_PPC` beside `OKAPIA_TRANSLATOR` in `SHARED_DEFINES` (`src/kernel/Makefile:598`)
  and in the desktop's `CXXFLAGS` (`src/hosts/desktop/Makefile:68`); a second box, "JIT (PowerPC only)", in English
  and French (`assets/strings.tsv:125-126`). Today the one box reads "JIT (68K only)"
  ([Boot menu](../../topics/boot-menu.md)).
- **`scripts/make-pi-sd.sh`**'s second kernel becomes a translator kernel built with both switches, `jit true` and
  `jitppc true` in its preferences; the translators' log lines replace route A's `Arena: ` check (`:43-47`).

#### The guest's processor, `cpuppc`

- **Why here**: every reading from V2 on names the model it ran, so the key exists before the first one. It does not
  depend on the translator and can land first.
- **What the model changes, phase by phase**: in the interpreter a vector form is one dispatch and a scalar loop over
  4 to 16 lanes (`ppc-execute.cpp:1379-1402`; kpx has no host SIMD), where a scalar path pays a dispatch per element,
  so a 7400 may win. A vector form is `CFLOW_NORMAL`, so in translated code it is a handler call inside the block
  ([Calling the interpreter](#calling-the-interpreter)), at the interpreter's cost less the dispatch: the translator
  speeds a 750's scalar path and leaves a 7400's vector one where it was. Until Phases 3 and 4 translate the scalar
  forms, integer and FP, both models run mostly through handler calls, so the pair that bears on Phase 5 is read after
  Phase 4.
- **What the readings can see**: OkapiaBench has no vector code yet (no `-maltivec`,
  `tools/okapiabench/CMakeLists.txt:19-25`;
  its QuickTime test is skipped on PowerPC, `apps.c:193-194`), nor has Speedometer 4, which predates AltiVec. Their
  pairs show the System's own vector use only. Its `vec_` family
  ([Phase 5](#phase-5--altivec-when-the-counter-shows-vector-forms-in-the-workloads-that-matter)) will judge the
  translation of vector forms; Phase 5's question still needs an application that has both paths, named
  before Phase 4 ends ([Open questions](#open-questions)).
- **One variable reaches the guest**: `PVR`, set once (`main_okapia.cpp:68`), feeds the nanokernel's processor
  information (`SS/main.cpp:191`, `:205`, `:219`) and its cache and TLB table (`SS/rom_patches.cpp:787`; the 750 and
  7400 rows are identical, `:836-845`, `:864-873`), the ROM's patched `mfpvr` sites through `XLM_PVR`
  (`SS/main.cpp:230`, `SS/rom_patches.cpp:771-776`, `:943-964`), DriverServicesLib (`:1993-2005`), Gestalt's CPU type
  (`:1826-1833`), the Name Registry's processor node, `cpu-version` and cache properties
  (`SS/name_registry.cpp:107-157`,
  `:159`, rebuilt at every `OP_NAME_REGISTRY`, `SS/emul_op.cpp:280-282`) and `mfspr PVR` (`ppc-execute.cpp:1164-1166`).
  Every table has a 750 case (`SS/rom_patches.cpp:834`, `SS/name_registry.cpp:123`, `:233`); cache geometry, `dcbz`'s
  32 bytes and the clocks do not change. Upstream fixes a 7400 on every emulated host (`SS/Unix/main_unix.cpp:424`),
  with no preference: the key is Okapia's and needs no patch.
- **What software reads**: an application chooses its vector path from Gestalt `ppcf`, bit 4
  (`gestaltPowerPCHasVectorInstructions`; bit 1 announces `stfiwx`, bit 2 `fsqrt`,
  `reference/supermario/patchset/Custer/5-universal-interfaces-3.4.1-excluding-assembly.patch:146436-146442`). Nothing
  in SheepShaver writes that word, and `PatchROM` skips the ROM's own per-processor code (`SS/rom_patches.cpp:778-785`).
  7.6.1 on the TNT ROM has no `ppcf` at all (OkapiaBench's header, 2026-11-28), so on it no software takes a vector path
  through Gestalt and the pair measures nothing; nor on 8.6, which has no `ppcf` either (the pair read after Phase 4,
  [Phase 5](#phase-5--altivec-when-the-counter-shows-vector-forms-in-the-workloads-that-matter)). OkapiaBench's header prints `ppcf` beside `cput`
  (`tools/okapiabench/okapiabench.c:98`); the same word says whether `stfiwx` is announced, which kpx did not decode before `0054`
  ([Calling the interpreter](#calling-the-interpreter)).
- **With a New World ROM**, once one boots: SuperMario's start manager gives the ROM's 68k emulator an AltiVec buffer
  when `ppcf` reports vector instructions (`reference/supermario/patchset/Custer/8-source.patch:27504`,
  `:29381-29411`), so the model changes the hot path Phase 3 serves first. Both models to the Finder, and the
  profile's PC classes compared.
- **The key**: `cpuppc`, `TYPE_INT32`, 750 or 7400, default 7400 in `AddPlatformPrefsDefaults`
  (`src/common/prefs_okapia.cpp:200`), which both engines run: `write_prefs` writes every declared `TYPE_INT32`
  (`SS/prefs.cpp:448-476`), so without a default every save would write `cpuppc 0`. 7400 is what upstream reports and
  what `main_okapia.cpp:66-68` chose. `kernel_ppc.cpp` sets `PVR` to `0x00080000` (upstream's 750 on BeOS,
  `SS/BeOS/main_beos.cpp:290-291`) or `0x000c0000` before `InitAll` (`src/kernel/kernel_ppc.cpp:174`); the desktop
  compiles the same file (`src/hosts/desktop/Makefile:162-164`). Any other value is logged and keeps the 7400.
- **Declared outside `#ifdef SHEEPSHAVER`**, as `romppc` is (`src/common/prefs_okapia.cpp:108`): the firmware reads
  and writes only its own list, the 68k engine's (`src/common/okapia_firmware.h:37-42`). Undeclared there, the key is
  dropped at load with a warning (`SS/prefs.cpp:417-420`) and `FirmwareStartupRead` cannot compare it; the line
  survives a save (`src/common/prefs_okapia.cpp:320-336`), but the firmware never sees its value. `jitppc` has the
  same constraint.
- **Read once per engine start**: the engine reads its preferences at its first entry
  (`src/kernel/okapia_main_ppc.cpp:17-24`,
  `src/kernel/kernel_ppc.cpp:77`), after the firmware has run in the 68k engine and saved the card
  (`src/kernel/okapia_boot.cpp:19-33`; a desktop process starts the same way,
  `src/hosts/desktop/main_desktop.cpp:487-492`).
  An in-place restart redoes neither `PatchROM` nor the kernel data; only the Name Registry is rebuilt from `PVR`. So
  `cpuppc` joins `TFirmwareStartup` and `FirmwareStartupSame`, as `jitppc` does: a change at a PowerPC restart resets
  the board, or starts the process again on a desktop (`src/common/sheepshaver/platform_bits_okapia.cpp:150-176`). A
  second entry into the engine without a reset ([PowerPC engine](../../topics/engine-powerpc.md#status)) must read it
  again.
- **Vector state blind to the model**: kpx builds every decoder entry unconditionally (`ppc-decode.cpp:1790-1801`), so a
  750 still executes vector forms and `mfspr`/`mtspr VRSAVE` (`ppc-execute.cpp:1161`, `:1188`) where a real 750
  raises a program exception. There is no MSR[VEC] (`mfmsr` is `0xf072`, `:1146-1150`; SRR1 the same,
  `sheepshaver_glue.cpp:513`), so no vector-unavailable exception, and the host's interrupt path saves no vector
  register (`sheepshaver_glue.cpp:468-525`). Under a 7400 the guest's vector state rests on that; under a 750 nothing
  should touch it.
- **A vector-unit count** in the PowerPC trace build, taken where the decode cache fills so the hot path pays nothing:
  opcode-4 forms, the opcode-31 vector loads and stores, `dst`/`dstst`/`dss` (decoded as no-ops,
  `ppc-decode.cpp:318-331`), `mfvscr`/`mtvscr`, `mfspr`/`mtspr` 256. Under a 750 it reads 0; anything else names
  software that probes the unit or ignores Gestalt. The translator's interpreted-forms counter cannot say it: it
  prints the top 30 and exists only with the translator.
- **The harness**: `testppc` keeps the 7400 stub (`kpx_cpu/src/test/test-powerpc.cpp:201`); vector forms decode
  whatever PVR says. A translated `mfspr PVR` may be an immediate, as dyngen's is (`ppc-translate.cpp:803-804`):
  `PVR` is fixed before `InitAll`.
- **On the card only**: the boot menu admits a setting that unblocks a machine that refuses to start
  ([Boot menu](../../topics/boot-menu.md#what-earns-a-place-here)); a model earns a place there only if one is found
  that stops a System from starting.
- **Checked when it lands**: 7.6.1 and 8.6 to the Finder with each model, by screenshot; OkapiaBench's header reads
  `cput 00000108` or `0000010c`, and `ppcf` with bit 4 clear or set, or says the System does not answer. `run.py` takes
  the line once its PowerPC boot mode exists ([below](#runpy-for-the-powerpc-engine)), `"g3=cpuppc 750"`
  (`run.py:9-13`); before that, desktop Okapia headless once per model and `run.py report` on the two files. Docs in
  the same change: [Preferences](../../preferences.md), engine-powerpc.md (the processor reported).
- **Teaches**: what the System's own vector use costs, from OkapiaBench and Speedometer; whether an application's
  vector path is worth translating, from the one named for it.

#### End of Phase 2

- **On the desktop**: 7.6.1 and 8.6 to the Finder, judged by screenshot; OkapiaBench through `run.py`'s PowerPC boot
  mode, every check equal to the interpreted run; the first V2 reading.
- **Teaches**: what a dispatch, a handler call and a memory check cost on this host, read by V1 before any Mac, as
  route G's step 1 was meant to ([Emu68](emu68.md#route-g-an-emu68-shaped-jit-for-okapia)); the PowerPC's register
  pressure under Mac OS.

### Phase 2b — the board, once desktop Okapia boots 7.6.1 with the skeleton

**Phase 2b progress (2026-11-28).** `ExecMemArena()` in `execmem_circle.cpp` as written below;
`jit_arm64_host_alloc_code` calls it. `src/hosts/circle/jit_ppc_circle.cpp` is the translator's Circle host, in the
PowerPC `PLATFORM_SRCS`: `jit_ppc_host_alloc_code` (the arena, its line with the free heap) and `jit_ppc_host_poll`
(`CTimer::GetClockTicks()`, `powerpc_check_ticks()` once a millisecond); the poll lives there rather than in a
`jit_ppc_okapia.cpp`, the desktop keeping the hosted default (undone on 2026-12-07: the two polls had drifted apart,
only kpx's set `jit_polled`, and 9.x hung on the Pi; one poll since, [Host side](#host-side)). `OKAPIA_JIT_PPC=1` in `src/kernel/Makefile`'s
sheepshaver branch: `-DPPC_ENABLE_JIT_ARM64=1 -DJIT_PPC_OWN_MEMORY -DJIT_PPC_OWN_POLL`, the translator in kpx's
`CPU_SRCS` and its directory on that engine's `VPATH`; `0027` unchanged (its `__builtin___clear_cache` is libgcc's
`__clear_cache` on Circle, as `0012`'s). `OKAPIA_JIT_PPC_ENV="NAME=value ..."` reaches the translator's switches and
test modes through `setenv` in `JitPpcPrepare()`, before `init_emul_ppc`. `jitppc` joined `TFirmwareStartup` and
`FirmwareStartupSame`; an in-place restart logs the free heap; the build line says `jit-ppc`
(`OKAPIA_TRANSLATOR_PPC`, the shared half's only knowledge of it). `make-pi-sd.sh`'s second kernel is the one with
both switches. QEMU kernels: 3,263 KB image and 3,880 KB with `.bss` by default, 3,282 KB and 3,905 KB with
`OKAPIA_JIT_PPC=1` (the translator's tables on the heap: 16 MB of code and about 14 MB of tables, claimed at
`init_emul_ppc`), 3,326 KB and 4,013 KB with both. Under QEMU, 7.6.1 with `jitppc true` reaches the Finder and the
card's startup application (OkapiaBench) runs, at `cpu_copy` after 300 s where the interpreter is still at
`cpu_sieve` after 240 s; in the image with both translators, 7.5.5 with `jit true` to the Finder, Special → Restart,
7.6.1 chosen in the boot menu: "Reusing the 280 MB block", the PowerPC translator at the 68k's arena address, no
second claim (free heap 625,120 KB after the 68k's arena, 557,677 KB at its restart, 520,100 KB after the PowerPC
translator's tables). Built with `OKAPIA_JIT_PPC_ENV="PPC_JIT_IRQ=500 PPC_JIT_FLUSH=20000"`, the translator reports
both modes and the boot goes on as without them (42 flushes in 200 s). Later the same day: the boot signal (the
ROM's `SynchIdleTime` patch logs `Macintosh idle` on this engine too, about 22 s into a QEMU boot of 7.6.1 with
`jitppc true`), and `run-test.sh` judging a PowerPC card or image (`OKAPIA_ENGINE=powerpc`), its verdict now a full
`fsck_hfs` against the volume before the run, with drAtrb bit 11 read as in use. 7.6.1 with `jitppc true` killed
after 150 s: OK, no structural damage, the volume left in use by bit 11 with a stale MDB for Mac OS's own mount
check, which rebuilt it when measured; the repair read bit 8 only, and since `patches/hfsutils/0001` scavenges a
`0900` volume too ([Storage](../../topics/storage.md#status)). `JIT_PPC_SELFTEST` (`OKAPIA_JIT_PPC_SELFTEST=1` or the trace build) runs the translator once
through `call_macos5` before the Macintosh: `self-test PASS: loop 370 (want 370), marked 410 (want 410), re-emitted
1111 2222 3333`, the counters moved (`in_place=2`), the heap unchanged. Five in-place restarts of 7.6.1 from the
Finder with `jitppc true`, driven through the monitor on a card without OkapiaBench: 605,151 KB free after the
arena, 604,882 KB at every one of the five, one arena claim; then Special → Shut Down from translated code, `Shut
down cleanly, disk closed`, QEMU ended by the halt, the volume `0100` with nothing fsck had not found before but a
second freed node, and the next boot's repair found it clean. The boot menu's second box, "JIT (PowerPC only)", is in. Not done: everything on the Pi 4.

- **The arena in the shared half**: `ExecMemArena(size)` in `execmem_circle.cpp` holds one static block
  (`malloc(size + 64 KB)`, aligned to 64 KB, made executable once), returns the same pointer to every caller and
  refuses a larger size, as `MacRamClaim` does (`src/common/mac_ram_okapia.h:31-35`), and logs the free heap.
  `jit_arm64_host_alloc_code` becomes a call to it; the 68k's QEMU boot and `run-test.sh` are rerun after the move.
  Handing it over is safe: 68k → PowerPC happens at the firmware after the 68k Macintosh returned
  (`src/kernel/kernel.cpp:505-509`, `src/kernel/okapia_boot.cpp:31-34`), and once a PowerPC Macintosh has run the way
  back is a board reset (`kernel_ppc.cpp:192-211`). A row joins
  [Architecture](../../project/architecture.md#resources-taken-once-for-the-life-of-the-board): executable code arena,
  `ExecMemArena()`, else a second 16 MB claim at every engine switch. Never `vm_acquire`: on Circle it falls back to
  `calloc`, non-executable heap (`SS/CrossPlatform/vm_alloc.cpp:309`).
- **`jit_ppc_circle.cpp`** and `OKAPIA_JIT_PPC=1` in the Makefile.
- **Under QEMU**: 7.6.1 to the Finder with `jitppc true`, judged by screenshot; `run-test.sh` with a PowerPC image
  ([Durability](#durability)); `JIT_PPC_SELFTEST` PASS; five in-place restarts driven through the monitor.
- **On a Pi 4**: 7.6.1 and 8.6 to the Finder; OkapiaBench and Speedometer against the interpreter; the Mac's ticks
  against the clock; free heap after the Mac RAM block, after the arena and at each restart; an engine switch 68k →
  PowerPC with both translators on; every session ended with Shut Down. The first V3 reading.
- **Teaches**: what neither QEMU nor the first host shows — cache maintenance on real caches after each emission and
  patched
  branch; whether both translators' tables fit a 1 GB board beside 256 MB of Mac RAM.

### Phase 3 — coverage

One commit per family, each with its vectors and fuzz family, in the order the interpreted-forms counter gives on the
desktop and the Pi.

**Phase 3 progress (2026-11-28).** Written in the worktree `../okapia-ppc` (branch `ppc-phase3`), still in `0027` and
`0028`. First the counter: every handler call counts, as it runs, in a slot of its decoded entry (by Rc and OE, and
by register for `mfspr`/`mtspr`); `PPC_JIT_STATS=n` prints the thirty most frequent after the counters,
`PPC_JIT_FORMS=0` drops the count (later: counted only with `PPC_JIT_STATS` or `PPC_JIT_FORMS=1`, a handler call
being what Phase 3 makes cheap). A whole OkapiaBench run on the desktop (M3) before any Phase 3 form, in handler
calls: 7.6.1 `addic` 3.5 G, `mullw` 1.9 G, `rlwimi` 1.1 G, `lwzx` 1.1 G, `extsh` 1.0 G, `slw` 0.90 G, `addc` 0.88 G,
`srawi` 0.80 G, `srw` 0.78 G, `subfc` 0.62 G, `extsh.` 0.50 G, `lbzx` 0.40 G, `addic.` 0.38 G, `mtcrf` 0.30 G,
`addco` 0.27 G; 8.6 `mullw` 2.2 G, `lwzx` 1.8 G, `subfc` 1.8 G, `extsh` 1.7 G, `slw` 1.1 G, `addic` 1.0 G, `srawi`
1.0 G, `srw` 0.87 G, `lbzx` 0.66 G, `rlwimi` 0.65 G, `addc` 0.50 G, `extsh.` 0.48 G, `stmw` and `lmw` 0.42 G each.
The 68k emulator's dispatch is not there: its `bctr` is already the inline lookup's, and the whole 7.6.1 run leaves
for the loop on a table miss 0.67 M times (8.6: 1.7 M), against 2.7 M (3.4 M) budget exits.
Each family below is held by `testppc-jit` (every vector of `jit-forms.txt` equal to the plain loop, both digests,
three more integer seeds, under `PPC_JIT_POISON=flags,scratch,shadow` and `PPC_JIT_MARK=7`) and by both OkapiaBench
runs, every check equal; speeds are geometric means against the interpreter, 7.6.1 then 8.6.
`PPC_JIT_DECLINE=op[/xo],...` leaves chosen forms to their handler, to bisect a stream that differs.

- **Carry** (`addc`, `adde`, `addze`, `addme`, `subfc`, `subfe`, `subfze`, `subfme`, `addic`, `addic.`, `subfic`,
  `neg`, and the OE forms of these, of `add` and of `subf`): one 64-bit addition of the operands, zero-extended as
  every guest register is in its X register, CA its bit 32; OV from the same sum sign-extended, bit 63 XOR bit 31.
  No flag is set, so a field lazy in NZCV stays there, except before an OE form, which makes it whole first since
  materialising reads SO. Two faults the vectors had missed, found by the integer stream: a record form whose
  result went to an unpinned register compared `w16` after materialising had used it (now `w0`); and XO forms with
  OE set never reached the translator, `(op >> 1) & 0x3ff` holding the OE bit (they switch on nine bits now). 11,799
  vectors more (15,827). All tests 2.78× → 3.71× and 3.57× → 3.98×; Toolbox 2.92× → 5.05× and 3.59× → 4.90×,
  QuickDraw 2.21× → 3.68× and 3.72× → 4.27×, Color QuickDraw 2.02× → 3.10× and 3.02× → 3.70×, Embench 4.50× →
  4.92×.
- **Multiply and divide** (`mullw`, `mullwo`, `mulhw`, `mulhwu`, `mulli`, `divw`, `divwu`): `MUL`, `SMULL`/`UMULL`
  and the high word by `LSR` of the X register (its upper half zero, as a W write leaves it); `mullwo` OV when the
  product differs from its own low word sign-extended (`CMP x, w, SXTW`, flags free once the field is whole).
  `divwu` is `UDIV`, whose zero divisor gives kpx's 0; `divw` is `SDIV` with divisors 0 and −1 (`(b + 1) >> 1 = 0`,
  no flag) branching to kpx's answers: rA >> 31 for 0, −rA for −1 but −1 for `0x80000000`. A mutant without that
  last case fails 8 vectors. `divwo`/`divwuo` stay the handler's. 19,887 vectors. All 3.97× and 4.23×; Toolbox
  5.68× and 5.49×, Embench 6.19× and 6.23×, processor 3.13× and 3.30×.
- **Shifts** (`slw`, `srw`, `sraw`, `srawi`): the X forms of `LSLV`, `LSRV`, `ASRV` on the zero- or sign-extended
  source take rB mod 64, which is kpx's six bits, so 32–63 give 0 or the sign with no test. CA for `sraw`: the
  bits lost are the source XOR the result shifted back, made one bit by `NEG`/`ORR` and ANDed with the sign;
  `srawi` the same on a logical-immediate mask. 23,398 vectors. All 4.53× and 4.88×; Color QuickDraw 4.50× and
  5.42×, applications 4.74× and 4.64×, processor 3.48× and 3.59×.
- **Indexed loads and stores** (`lwzx`, `lbzx`, `lhzx`, `lhax`, `stwx`, `stbx`, `sthx`, their update forms, `lwbrx`,
  `lhbrx`, `stwbrx`, `sthbrx`): the D forms' path with rA|0 + rB, the byte-reversed forms without `REV`. 23,647
  vectors. All 5.95× and 6.63×; Embench 10.9× and 10.8×, processor 5.00× and 5.34×, applications 6.21× and 6.36×,
  QuickDraw 5.69× and 6.77×, Color QuickDraw 5.52× and 7.25×.
- **The handler call itself.** The user's M4 ran handler-heavy tests slower translated than interpreted (`fp_fft`
  0.60×, `cpu_muldiv` 0.67× before the families above): its predictor makes the decode-cache loop cheap, and a call
  stored and reloaded all sixteen pinned GPRs. A handler that touches no GPR but its fields (every one but
  SheepShaver's opcode, `sc`, `rfi`, `lmw`, `stmw` and the string forms) now gets the light call: the eleven pinned
  in registers a C call clobbers (`x5`–`x15`) go to the file and back in the thunk, the fields pinned in kept
  registers (`x24`–`x28`) are stored before and reloaded after at the call site, `x0` is `x19` minus the registers'
  offset, and the thunk returns spcflags: when set, a stub writes the other kept registers and leaves
  (`PPC_JIT_LIGHT=0`: the full save for all). The counter no longer counts unless asked. On the M3, `addi` sent to its
  handler in a `bdnz` loop: 3.6 → 2.65 ns an iteration when independent (three per iteration: 9.2 → 6.4 ns, the
  interpreter 6.6 ns), 4.5 ns unchanged when each call depends on the last through the register file. A mutant
  whose leave stub writes nothing fails the three `isync` vectors. All 6.23× and 6.86×; `fp_fft` 0.99× → 1.08× and
  0.98× → 1.10×, `fp_matrix` 0.88× → 0.97× and 0.86× → 0.96×, `app_jpeg_enc` 1.30× → 1.59× and 1.48× → 1.65×.
- **Sign extension, `cntlzw`, the complemented logic forms** (`extsb`, `extsh`, `cntlzw`, `andc`, `orc`, `eqv`,
  `nand`, `nor`): one instruction each, `MVN` after for `nand` and `nor`; `extsh` was the most frequent handler call
  left (1.7 G and 2.3 G). 27,647 vectors. All 7.28× and 7.76×; QuickDraw 7.91× and 8.92×, Color QuickDraw 7.38×
  and 8.78×, applications 7.42× and 7.49×, Embench 12.5× and 12.2×.
- **Rotates** (`rlwimi`, `rlwnm`): `rlwimi` with a mask that does not wrap is `BFI` of rS rotated right by
  (31 − ME − SH) mod 32, so that the field's bits come first (one or two instructions); a wrapping mask takes `ROR`,
  `AND`, `AND` with the complement and `ORR`; `rlwnm` is `NEG`, `RORV` (its amount mod 32 is kpx's five bits),
  `AND`. A mutant rotating the other way fails 600 vectors. 31,591 vectors. All 7.47× and 7.94×; Toolbox 8.46× and
  7.91×, Color QuickDraw 8.36× and 8.72×, Embench 13.2× and 13.3×.
- **The condition register, and kpx's nops** (`mfcr`, `mtcrf`, `mcrf`, `crand`… `creqv`; `sync`, `eieio`, `dcbt`,
  `dcbtst`, `dcbst`, `dcbf`, `dcbi`): `mfcr`, `mcrf` and the CR logic make CR whole first; `mtcrf` writes under its
  field mask and forgets a lazy field it replaces, keeping any other in NZCV (a mutant forgetting it always fails 136
  vectors); the nops emit nothing (`sync` was 0.24 G calls on 8.6). 32,516 vectors. All 7.71× and 8.03×; Toolbox 9.10× and 8.62×, QuickDraw 8.73× and 9.11×.
- **`lmw`, `stmw`, `dcbz`, `lwarx`, `stwcx.`**: one range check for a whole run or line (`x16 + len − 1` against
  gGuestSize, no flag), then the accesses at fixed offsets from its host address; when it fails (a bank, a stray, the
  block's end), a stub calls the form's handler and the block resumes after it, CR having been made whole before (a
  mutant whose stub skips the handler fails 49 vectors). `lwarx`/`stwcx.` keep kpx's reservation in regs
  (`reserve_valid`, `reserve_addr`; one CPU), `stwcx.` writing CR0 without flags. `INSN_MAX_WORDS` 128 (`lmw r0`:
  92 words). 32,606 vectors. All 8.34× and 8.99×; QuickDraw 9.72× and 11.1×, Color QuickDraw 9.57× and 10.3×, Toolbox 9.80× and 9.51×.
- **FP loads and stores** (`lfd`, `lfs`, `stfd`, `stfs`, update and indexed): the integer path, the FPR in the
  register file. `lfs` is `FCVT d, s`, which is what the handler's `(double)float` compiles to, under the same FPCR;
  `stfs` moves the bits as `fp_store_single_convert` does outside exponents 874–896 and takes `FCVT s, d` inside
  (a mutant with the bound at 875 fails 33 vectors). Exact on both hosts' terms, no FP arithmetic: that is Phase 4.
  On the way: an eight-byte access at a bank's last word (`0x2ffc`, `0x5ffffffc`, a stray page's `0xffc`) runs past
  kpx's own arrays (`gZeroPage`, `gKernelData`, `gStrayPage`) in the interpreter as well, and a vector doing it
  corrupted the harness for the vectors after it; the FP vectors keep off them. 33,030 vectors. All 8.43× and 9.10×; FP 1.19× → 1.82× and 1.21× → 1.81× (`fp_fft`, `fp_matrix` still mostly FP arithmetic through handlers), applications 8.05× and 7.94×.
- **`mfxer`, `mtxer`**: XER packed from and unpacked to its four bytes; `mtxer` makes the lazy field whole first.
  33,071 vectors. All 8.48× and 9.21× (a run without the counter).

Where Phase 3 leaves it, against the interpreter and against the translator before it (7.6.1, then 8.6; geometric
means, CoreMark by its iterations a second since its iteration count varies): Toolbox 10.1× and 9.9× (3.3× and 2.6×
the translator before), QuickDraw 9.0× and 10.5× (3.8×, 2.7×), processor without CoreMark 6.7× and 7.4× (1.9×, 2.1×),
applications 8.4× and 8.0× (2.7×, 2.6×), Embench 13.5× and 13.7× (3.0×, 3.0×), CoreMark 10.1× and 9.9× (1.9×,
1.9×), FP 2.0× and 1.9×, `cpu_codegen` 0.49× and 0.62× (unchanged: the coherence cost, not a form). The tests the
user's M4 had slower translated than interpreted, on the M3: `cpu_muldiv` 17×/19×, `cpu_chase_16k` 1.9×/2.2×,
`cpu_chase_4m` 1.3×/1.5×, `fp_fft` 2.0×/2.0×, `fp_matrix` 1.6×/1.5×, `app_jpeg_enc` 2.1×/2.2×. Every check equal
in every run. Handler calls left in a whole run: 0.12 G on 7.6.1 and 0.13 G on 8.6 (the thirty most frequent alone were 16.4 G and 18.1 G before), FP
arithmetic for the most part (`fmul` 33 M, `fadd` 31 M, `fsub` 16–20 M, `fmuls`, `fadds`, `fcmpu`, `mtfsf`, `mffs`,
`frsp`, `fmr`, `fneg`, `fctiwz`, `fdiv`, `fmadd`: Phase 4), then `stswi`/`lswi` (2.3 M on 7.6.1), SheepShaver's
opcode (2–3 M), `isync` (2 M), `stswx`/`lswx`, `divwo.`/`divwuo.`, `icbi`, `mftb`.
Not done: the 68k emulator's side table. With every integer form translated the whole run still leaves for the loop
on a lookup miss 0.67 M times (8.6: 1.35 M) and on the budget 4.7 M (5.8 M); a budget of 16,384 instead of 4,096
measured +1.5 % and +0.4 %, inside the noise, so it stays. What a dispatch costs now is the inline lookup's 16
instructions and its indirect branch, which the side table would shorten; that wants a count of dispatches first,
which the counters do not give yet. Nor: `lswi`/`stswi`, `mftb` inlined, SheepShaver's opcode inside the block, the
Pi.

#### Integer forms where AArch64 and kpx disagree

- **`divw`/`divwu`**: for a zero divisor and for `0x80000000 / −1`, kpx gives rA >> 31 (signed) and 0 (unsigned), and
  sets OV for the OE forms (`ppc-execute.hpp:172-192`); `SDIV` gives 0 and `0x80000000`. `divw` = `SDIV`, with `CBZ`
  on the divisor and on divisor + 1 to an out-of-line fix-up that tests rA = `0x80000000`. `divwu` = `UDIV`. OE forms
  through the handler.
- **`slw`/`srw`/`sraw`** take six bits of rB (`andi<0x3f>`, `ppc-decode.cpp:853-870`): amounts 32–63 give 0, or all
  sign bits for `sraw`, which then sets CA to the sign (`ppc-execute.cpp:254-297`). The W forms of `LSLV`/`LSRV`/`ASRV`
  take the amount mod 32; use the X forms on the zero- or sign-extended source, then `MOV wD`.
- **Rotates**: masks wrap when MB > ME and are all ones when MB = ME + 1 (`mask_operand::compute`,
  `ppc-operands.hpp:349-360`). Every other mask is a rotated run of ones, so a 32-bit logical immediate. `rlwinm` =
  `ROR` + `AND`, or one `UBFX`/`UBFIZ`/`LSL`/`LSR` when the mask lines up; `rlwnm` = `NEG` + `RORV` + `AND`; `rlwimi`
  = `BFI`/`BFXIL` when the mask lines up, else `ROR`, `AND`, `AND` with ~mask, `ORR`.
- **Multiplies**: `mulhw` = `SMULL` + `ASR #32`, `mulhwu` = `UMULL` + `LSR #32`, Rc testing the high word; for
  `mullwo`, OV when the 64-bit product differs from its own `SXTW` (`ppc-execute.cpp:414-439`).
- **Update forms** read rA as a register, r0 included (`ppc-decode.cpp:683-685`), and write rD before rA, so with
  rA = rD, rA ends with the EA (`ppc-execute.cpp:568-584`); non-update forms read rA = 0 as 0
  (`ppc-decode.cpp:678-680`).
  `lmw`/`stmw` run up to r31; `lswi` wraps from r31 to r0, treats nb = 0 as 32 and zero-fills a partial last word
  (`ppc-execute.cpp:592-620`, `:664-712`).

#### Carry

kpx computes CA as the carry out of a + b + c, subtractions as ~rA + rB + 1 or + CA (`ppc-execute.cpp:104-118`,
`:154-185`; `ppc-decode.cpp:1033-1054`): what `ADDS`/`ADCS`/`SUBS`/`SBCS` put in C, with no inversion as in 0012's
68k C (`0012:646-650`).

- With NZCV free: `addc` = `ADDS` + `CSET CS`; `addic` = `ADDS` from a temporary holding SIMM + `CSET` (`addic.` also
  records CR0); `subfc` = `SUBS wD, wB, wA` + `CSET`; `subfic` = `SUBS wD, wImm, wA` + `CSET`. The forms that consume
  CA first load C with `SUBS wzr, wCA, #1`: `adde` = `ADCS wD, wA, wB`; `addze` = `ADCS wD, wA, wzr`; `addme` =
  `ADCS wD, wA, wM1` (a temporary holding −1); `subfe` = `SBCS wD, wB, wA`; `subfze` = `SBCS wD, wzr, wA`; `subfme` =
  `SBCS wD, wM1, wA`; each ends with `CSET wCA, CS`.
- With a CR field lazy in NZCV: a 64-bit `ADD` of the zero-extended operands, plus CA where consumed (`MVN` for a
  complemented rA), CA = bit 32.
- `srawi`/`sraw`: CA = the sign AND any 1 bit shifted out (`ppc-execute.cpp:254-297`).

#### Reservation, cache lines, `isel`

- **`lwarx`/`stwcx.`** keep the interpreter's reservation: `reserve_valid` and `reserve_addr` in `regs`
  (`ppc-registers.hpp:241-248`). `lwarx` sets both; `stwcx.` stores only when the reservation is valid and the address
  matches, clears it, and sets CR0 to EQ when it stored, plus XER.SO (`ppc-execute.cpp:745-779`). Interrupts
  (`interrupt_copy`) and plain stores leave it alone. Not `LDXR`/`STXR`: the exclusive monitor is lost at every block
  exit, interrupt and C call.
- **`dcbz`** zeroes the 32 bytes at ea & ~31 (`ppc-execute.cpp:1289-1294`): the store check on the line, then two
  `STP xzr, xzr`; never `DC ZVA`, whose block size belongs to the core.
- **`lvx`/`stvx`** move the 16 bytes at ea & ~15 as four big-endian words (`execute_vector_load`,
  `execute_vector_store`), and kpx keeps guest word i of a VR in host order at `w[i]`: one `LDP`/`STP` pair of
  x registers with `REV32` on each, no lane shuffle. `lvxl`/`stvxl` are the same moves (LRU hint only). Neither the
  interpreter nor the translator tests MSR[VEC]. A mutant without the load's `REV32` fails every inline vector (`0057`).
- **`vperm`** (`execute_vector_permute`): byte i of vD is byte `vC[i] & 31` of vA:vB, and guest byte k of a VR is host
  byte k ^ 3 (`ev_mixed::byte_element`), so host byte j of vD is host byte `(H_C[j] & 31) ^ 3` of the pair: `AND`,
  `EOR #3`, a two-register `TBL` (which gives 0 past 31, where vperm keeps five bits). **`vcmpequw.`** sets cr6 as
  `record_cr6`: 8 all equal, 2 none, 0 otherwise, SO clear; `UMINV`/`UMAXV` give both without NZCV, so a lazy CR
  field stays lazy unless it is cr6. The decode masks are kpx's: `op & 0x3f` for VA forms, `op & 0x3ff` with Rc at
  `0x400` for VXR forms. A mutant without the `EOR` fails the four vperm vectors, one with cr6's bits swapped three
  `vcmpequw.` vectors (`0058`). `PPC_JIT_VEC=0` sends both to their handlers.
- **AltiVec's element-wise integer forms are NEON's own** (`0059`): guest word i of a VR is host word i, so element
  boundaries hold for bytes, halfwords and words alike; only fixed rearrangements need tables, host byte j of vD
  being byte `g(j ^ 3) ^ 3` of vA:vB. kpx's semantics, as `0059` follows them: shift amounts masked to the element
  (`op_vsl`, `op_vsr`, `op_vsra`, `op_vrl`); `vavg*` rounds up; `vmladduhm` wraps; `vsl`/`vsr` take vB's guest byte
  15 & 7 and shift across words, `vslo`/`vsro` (byte 15 >> 3) & 15 octets with zeros; splat indexes are `uimm` masked
  to the element count. VSCR is a plain word in `powerpc_registers`, SAT at bit 0, sticky. A record compare's cr6
  must be reduced by bytes: a word of byte results may read `00ff00ff`, which a word minimum takes for all ones —
  the first version's bug, caught by five byte-compare vectors.
- **`sync`, `eieio` and the `dcb*` hints** emit nothing (`ppc-translate.cpp:1125-1138`).
- **`isel`** does not exist here: not a 750/7400 instruction, and kpx does not decode it.

#### The ROM's 68k emulator

- **The indirect branch to serve first.** `execute_68k` enters the opcode table at table + opcode × 8
  (`sheepshaver_glue.cpp:589-592`); the table pointer is read from `KernelData+0x1074` (`:574`). Whether that word
  equals `LA_DispatchTable` (`ROMBase+0x480000`, `rom_patches.cpp:748`), and how a handler reaches the next entry
  (`bctr` through r29 or CTR is inferred, not shown), is not established; the profile reports both.
- **Lookup, two candidates, chosen by hit rate on `tb_traps`**: (a) the general table, sized and hashed for 65,536
  targets at an 8-byte stride; (b) a direct-mapped side table of 65,536 host addresses (512 KB), indexed by
  (target − table base) >> 3 with the base read from `KernelData+0x1074` at run time, filled as entries are translated
  and cleared at `OP_RESET` and by any flush over the emulator's copy. That copy lies in the ROM area but outside
  `MakeExecutable`'s exemption, which covers `ROM_SIZE` = `0x400000` only (`platform_bits_okapia.cpp:196-204`,
  `SS/include/cpu_emulation.h:30-31`). Chains from entries into handlers obey the epoch check like every other chain.
- **Per dispatch**: one budget unit, as 0012 spends one per table jump. A dispatch entry stays a two-instruction
  block that chains to its handler's block; the handler is not copied once per opcode.

#### `mftb`

- Translated as a call through the call thunk to the same `get_tb_ticks()` the handler uses
  (`ppc-execute.cpp:1219-1229`),
  right on both hosts. Inlined on the board only if bit-identical: `CNTPCT_EL0` × 1,000,000 / `CNTFRQ_EL0` as Circle
  computes it (`libs/circle/lib/timer.cpp:267-275`), then × 25. A finer count interleaved with interpreted reads would
  make the time base step back. An inline read keeps `g_nTimebaseReads` counting (`platform_bits_okapia.cpp:51-59`),
  this engine's proof that the guest runs (`tick_okapia.cpp:143-160`).

#### SheepShaver opcodes

- `EMUL_OP` and `EXEC_NATIVE` become calls inside the block once the counter shows them hot, as 0012 kept A-line
  traps and `MOVE CCR` inside. Those that may nest stay exits in tail position, dyngen's reentrant rule
  (`sheepshaver_glue.cpp:308-461`).

- **Teaches**: which forms Mac OS runs; how the ROM's emulator dispatches and what a return table does for it.

### Phase 4 — the FPU

- **No guard.** kpx sets no exception or sticky bits, and RN reaches the host's FPCR through `fesetround`, so host FP
  instructions are right in every mode as long as nothing else writes FPCR: helpers must not, and Circle's IRQ stub
  neither saves nor touches it (`exceptionstub64.S:96-122`). NI is never read (`ppc-bitfields.hpp:156`), so never
  set FPCR.FZ.
- **FPRF**: every arithmetic form decoded with FPSCR = true classifies its result while VE = 0
  (since `0030` whatever VE, unless an enabled invalid operation or zero divide leaves FRT). Single forms
  (`fadds`, `fmadds`) and `frsp` classify in float, `fnmadds`/`fnmsubs`/`fres` too since `0031`. Kept
  lazy: the last result and its precision stay in a host register and are classified at block exits, before handler
  calls, and at `mffs` and `mcrfs`. `fcmpu`/`fcmpo` write FPCC themselves (`ppc-execute.cpp:804`); Rc forms copy
  FPSCR[0:3], not FPRF (`ppc-cpu.hpp:125-126`). dyngen drops FPRF (`ppc-translate.cpp:1336-1392`), not an option while
  the interpreter is the reference.
- **Single forms**: the D-register operation, then `FCVT S,D`, then `FCVT D,S`; never the S-register instruction on
  narrowed inputs. `frsp` is `FCVT S,D` and back. `fnmadds`/`fnmsubs` are `-(float)fused`
  (`ppc-operations.hpp:142-143`):
  fused op, `FCVT S,D`, `FNEG`, `FCVT D,S`.
- **Fused**, once the interpreter uses `fma()` (Phase 0): `fmadd` = `FMADD`; `fmsub` = `FNMSUB` (n·m − a);
  `fnmadd`/`fnmsub` = the fused instruction then `FNEG`, matching kpx's `fnmadd_rounded`/`fnmsub_rounded` (`0031`:
  the compiler had turned `-mathlib_fmadd` itself into `FNMADD`) — AArch64's `FNMADD`/`FMSUB` round the negated
  exact value (an ISA fact), which differs in directed modes; `fmadds` = `FCVT` of each operand to single, `FMADD S`,
  `FCVT D,S` (kpx narrows the operands, `0020`).
- **`fctiw`/`fctiwz`**: NaN gives `0x80000000` where `FCVT` gives 0; in-range results are sign-extended into the FPR,
  saturated results and NaN zero-extended (`ppc-execute.cpp:851-872`). `fctiwz` is inline: `FCVTZS W`, a NaN fix-up
  and the two upper-word cases. `fctiw` with RN = 0 is `FCVTNS`, as the interpreter after Phase 0's
  fix; other RN values read FPSCR.RN at run time or call the handler.
- **`stfs`** extracts bits (truncating) except for exponents 874–896 (`ppc-execute.hpp:209-225`); `FCVT S,D` then
  `STR` would round. `lfs` uses `FCVT D,S`, what kpx's `(double)float` compiles to on this host (`:199-206`).
- **Other forms**: `fsel` = `FCMP #0.0` + `FCSEL GE`, kpx's result for NaN and −0 (`ppc-operations.hpp:145`); `fres`
  and `frsqrte` compute 1/x and 1/sqrt(x) in float on the float-rounded input, not as estimates (`:155-156`).
- **Emitter**: `FMADD`, `FNMSUB`, `FCSEL`, `FRINTX`, `FCVTNS` and `FCVTZS W` added to `codegen_arm64.h`.
- **Teaches**: where PowerPC and AArch64 floating point differ — fused rounding, FPRF, conversions — and what
  equality with an interpreter costs.

**Phase 4 progress (2026-11-29).** Written in the worktree `../okapia-ppc` (branch `ppc-phase4`).
- **Vectors first** (`0029`): `gen-fpu.py` computes what a PowerPC answers, in exact rationals for each rounding
  mode, and writes `vectors/fpu.txt`, 27,454 vectors (every arithmetic form on specials and finite edges, single
  forms at the single's edges, NaN propagation with up to three NaNs, VE and ZE, record forms, `frsp`, `fctiw`,
  `fcmpu`/`fcmpo`, every FPSCR move on every field and bit). FPSCR is expected under the mask `0001f0ff` (FPRF,
  enables, NI, RN): kpx computes no exception bit, FI or FR, by choice. Turning `PPC_ENABLE_FPU_EXCEPTIONS` on
  makes every FP handler clear and test the host's FPSR, and on the M3 an `MSR FPSR` costs 10 ns (an `MRS` 2.5 ns):
  sixteen million `fadd`/`fmul` iterations take 2.74 s instead of 0.23 s in the interpreter. Folding the host's
  accumulated FPSR flags instead, never cleared, would count the host's own FP work on the CPU thread. Mac OS barely
  reads them (below). The 22 `known_` vectors expect them, and the OE/UE scaled results, and stay `KNOWN`. On the
  others kpx gave 2,807 wrong answers at first, the bugs fixed below.
- **Who reads FPSCR.** A whole OkapiaBench run after Phase 3, handler calls: 7.6.1 `mffs` 2.36 M, `mtfsf` 2.75 M,
  `fcmpu` 4.56 M, `mcrfs`, `fcmpo` and every FP record form 0; 8.6 `mffs` 7.27 M, `mtfsf` 10.3 M, `fcmpu` 8.12 M,
  `fcmpo` 4. Against 102 M (7.6.1) and 117 M (8.6) forms that set FPRF: one read of FPRF for 43 and for 16 writes,
  and `mffs` comes with `mtfsf` (a save and restore). FPRF is classified lazily (Phase 4's design), CR1 never
  matters.
- **kpx's FPU bugs**, each a patch after `0029` with its vectors there. `0030`: a NaN result took the host's rules
  (AArch64 propagates a signalling NaN before a quiet one wherever it stands, and `-x` and `fma(x, y, -z)` negate
  the NaN they pass) where a PowerPC takes frA, frB, frC in that order and keeps the sign; VE=1 and an invalid
  operation, or ZE=1 and a zero divide, wrote FRT and FPRF, which must stay; and under VE=1 FPRF was never set.
  1,639 answers; FP stream digest `16cb683647906475`. `0031`: `fnmadd` was `-mathlib_fmadd()`, which clang and GCC
  compile into AArch64's `FNMADD` (`FMSUB` for `fnmsub`), rounding the negated exact value: another result in RP and
  RM, +0 for −0; the negation now goes through a volatile. `fnmadds`, `fnmsubs` and `fres` classified their result
  as a double (a single denormal read as normal). 876 answers; digest `6fa67e712ed4b001`. `0032`: `mtfsfi` put its
  immediate unshifted under the field's mask, so only field 7 (RN) ever got it and any other field was cleared, and
  `mtfsfi 0` could not write FX; VX and FEX, summaries, were made again after the FPSCR moves only in builds with
  FPU exceptions; `mtfsb1` set no FX. 292 answers; digest `1ad8afdacf860dab`. Every vector but the 22 `known_` now
  gets the architecture's answer.
- **The FP forms** (`0027`): `fadd`, `fsub`, `fmul`, `fdiv`, `fmadd`, `fmsub`, `fnmadd`, `fnmsub` and the single
  forms, `frsp`, `fctiw`, `fctiwz`, `fcmpu`, `fcmpo`, `fmr`, `fneg`, `fabs`, `fnabs`, `mffs`, `mtfsf`, record forms
  too (CR1 from FPSCR, which they leave but for FPRF). FPRs unpinned (`d0`–`d3` for one form). A result whose
  exponent is all ones (`FMOV`, `UBFX`, `ADD`, `TBNZ`: no flag) goes to `STUB_FP`, the handler, which has the NaN
  rules and VE/ZE; with VE or ZE set the stub leaves, since the handler may have kept FRT and FPRF. Arithmetic forms
  `materialise()` first (the stub calls a handler). FPRF lazy: `cx.fprf` names the FPR of the last result, classified
  by a thunk (x16/x17, no flag, keeps w0 for a dynamic exit) at every exit, before a handler of opcode 59/63 or a
  full one, before `mffs`, `mtfsf`, `fcmpu`, and before a load, a move or `fctiw` overwrites that FPR; stubs carry it
  as they carry the lazy CR field. `fctiw` is `FRINTX` (FPCR is RN), `FCVTZS W`, `SXTW` inside kpx's range, judged
  before rounding; outside or NaN, the handler (saturated, zero-extended, or under VE untouched). `mtfsf` writes FPCR's
  rounding mode only when RN changes (`MRS`/`MSR FPCR`, RN 0–3 → RMode 0, 3, 1, 2). `PPC_JIT_FP=0` leaves them all to
  handlers. Seventeen mutants, one per piece, each fail `fpu.txt` (from 3 vectors for `mtfsf` without FPCR to 2,970
  for `fsub` with its operands swapped; the FPRF ones 5 to 117, which the FP stream alone misses: its blocks end at a
  `blr` that classifies first). Every vector and both streams (seeds 1–6) equal, also under `POISON` (which caught a
  first leave path from `STUB_FP` relying on the register file after the handler), `MARK=7`, `LIGHT=0`, `BLOCK=1`,
  `IRQ=3`. Handler calls left in a whole run: no FP form; 7.6.1 SheepShaver's opcode 5.4 M, `stswi`/`lswi` 5.1 M
  each, `isync` 2.2 M; 8.6 SheepShaver's opcode 5.2 M, `isync` 2.6 M, `stswx`/`lswx` 0.6 M. FP 2.0× → 4.65× (7.6.1)
  and 1.9× → 4.54× (8.6) the interpreter, 2.37× and 2.38× Phase 3's end: `fp_fft` 8.95× and 8.70× (4.4× Phase 3),
  `fp_matrix` 4.10× and 3.83× (2.6×, 2.5×), `fp_whet` 2.74× and 2.82× (1.14×, 1.21×), `app_raytrace` 9.15× and
  9.35× (1.58×, 1.66×), `app_jpeg_enc` 5.0× and 5.2× (2.4×); applications 9.6× and 9.3×, all 8.84× and 9.49×; the
  integer families unchanged within the noise.
- **The FPR cache.** Unpinned FPRs cost a store and a load between two dependent forms: eight `fmadd` in a chain,
  64 M times, took 0.28 s, as long as one `fmadd` a block with its operands loaded (bound by the store-to-load path).
  Within a block an FPR read or written now stays in one of `d16`–`d31` (round robin, the operands a form still reads
  never given away), written through to the file, which stays the truth at exits, handler calls and stubs, so none
  needs anything; the chain takes 0.10 s. A handler call forgets the cache (C clobbers `d16`–`d31`); `STUB_FP` and
  `STUB_HANDLER` keep it in a static area around their call (not on the stack: a handler that leaves exits from inside
  `handler_thunk`, which knows only its own frame — the first version pushed them and crashed the FP stream there);
  `STUB_FP` reloads FRT's register from what the handler wrote. The cold access keeps them only for a block holding
  some (`mem_cold_fp_thunk`): saving them always measured Toolbox 9 % and 12 % slower (Low Memory makes the cold path hot there), the split
  thunk back within 2 % of Phase 3's end.
  `POISON=scratch` fills `d16`–`d31` at entries, handler returns and in the cold thunk, so that a mutant not saving
  them around `STUB_HANDLER` or the cold access fails; six mutants, each caught (3 to 17 vectors). FP 4.65× → 8.46×
  (7.6.1) and 4.54× → 8.46× (8.6): `fp_fft` 11.2× and 11.1×, `fp_matrix` 6.5× and 6.5×, `fp_whet` 8.4× and 8.4×,
  `app_raytrace` 10.0× and 10.2×, `app_jpeg_enc` 6.2× and 6.8×; all 8.84× and 9.61×.

Where Phase 4 leaves it (the run above, M3, 7.6.1 then 8.6, against the interpreter and against Phase 3's end):
FP 8.46× and 8.46× (4.3× and 4.4× Phase 3), applications 9.7× and 9.7× (1.16×, 1.21×), Toolbox 9.8× and 9.7×,
QuickDraw 9.4× and 11.0×, Color QuickDraw 9.7× and 10.5×, Embench 13.3× and 13.0×, CoreMark 14,303 and 13,866
iterations a second (14,324 and 14,070 at Phase 3's end: the same within the noise), all 8.84× and 9.61×. No FP form
is left to a handler; what is, in a whole run: 7.6.1 SheepShaver's opcode 5.4 M, `stswi` and `lswi` 5.1 M each,
`isync` 2.2 M, `stswx`/`lswx` 0.09 M, `divwo.`, `divwuo.`, `icbi`, `mftb`, `twi`; 8.6 SheepShaver's opcode 5.2 M,
`isync` 2.6 M, `stswx`/`lswx` 0.6 M, the rest under 0.05 M. Two runs made while other sessions loaded the machine
(load average 22 to 27) measured 20 to 30 % less everywhere, and in one CoreMark on 8.6 read `FAIL`: under load its
calibration chose 100,000 iterations, which ran 9.1 s, and CoreMark does not validate a run shorter than 10 s; the
next run, every check equal. A check that differs with a halved CoreMark iteration count is that, not a translation.
Not done: `fsel`, `fres`, `frsqrte` (no Mac OS run counted them); `fcmpu`'s field kept in NZCV for its branch
(`fcmpu` 4.6 M and 8.1 M a run, about ten instructions each to save); FPRF kept pending across a chained exit (each
block with an FP result classifies it once at its exit) and FPRs across blocks (a loop-carried value goes through the
file once an iteration); the exception bits, FI and FR, a decision with its cost above; the Pi.

### Where the time goes after Phase 4 (2026-11-29)

A reading, to choose the next work.
- **Setup**: M3, desktop headless, one OkapiaBench run (canonical binary) per System with `jitppc true`.
- **Builds**: a binary with `PPCEXTRA=-DOKAPIA_PPC_PROFILE`, plus two measurement-only changes that are not
  committed:
  - a histogram of hot guest addresses in the profile (the 68k PC, `r24`, inside the ROM's emulator);
  - the guest words in `PPC_JIT_DUMP`.
- **Host side**: macOS `sample` every millisecond over the whole run.
- **Mapping**: each host address is mapped to its block through the dump. Each sampled host instruction is
  disassembled and sorted by role.
- **Bias**: CoreMark takes 22 s of every run, so its blocks lead every list.

The engine thread's time, outside waits:
- **The translated code itself**: 90–92 % on 7.6.1, 87–90 % on 8.6.
- **What remains**:
  - the memory slow path (`mem_cold_offset`), 2–2.6 %;
  - `mach_absolute_time`, 2 % (the clock seam, `jit_ppc_host_poll`, read at every return to the loop);
  - `memmove`, 1.3 %;
  - kpx's handlers, 0.4–0.6 %;
  - the compositor and SDL, about 1 %.
- **Returns to the loop**: about 100,000 a second, nine in ten through the budget.
- **What the guest runs**: native code in RAM, 85–100 % of samples in most windows. The ROM's 68k emulator is
  0–12 %, and only in the Toolbox and QuickDraw windows.

The translated code is long: 6 to 11 host words per guest instruction in the hottest blocks. Sampled host
instructions by role:

| Role | 7.6.1 | 8.6 |
|---|---|---|
| Register file other than GPRs: XER.SO for the CR field (`ldrb [x19, #0x384]`, 17 % alone on 7.6.1), `spcflags` at backward transfers (7 %), CTR and LR stores, XER.CA stores (5 %) | 38 % | 28 % |
| Unpinned GPRs loaded from and stored to the file (`r31` alone 9 % on 7.6.1; then `r30`, `r28`, `r25`) | 17 % | 15 % |
| Guest loads and stores with their byte swap | 10 % | 10 % |
| The address check (`mov w0, wN; mov w17, #0x10000000; sub; sub; tbz`) | 7 % | 9 % |
| CR fields made from the host flags (`cset` ×3, `orr` ×3, `bfxil`/`bfi`) | 2 % | 6 % |
| Copies (`mov w0, wN` before an access, `mr` as `orr` of two loads of one register) | 4 % | 3 % |
| Budget | 2 % | 2 % |
| The rest, compute and the lookup table for indirect branches | 19 % | 28 % |

The hottest block shows most of these at once. It is CoreMark's list walk, guest `1f70dcec`, 13 % of
translated time on 7.6.1: 41 instructions, 268 host words.
- **Its loop**: `lwz r10,0(r31); stw r8,0(r31); cmpwi cr7,r10,0; mr r8,r31; bne cr7` back to its own start.
- **The back edge is a side exit**:
  - Each iteration makes CR7 (eight instructions, the SO load among them).
  - It checks the budget and `spcflags`.
  - It goes round through the chain. CR7 is dead there, since the loop's own `cmpwi` writes it before any read.
- **`r31` is not pinned**: the map is the System profile's sixteen, `r0`–`r12`, `r24`, `r27`, `r29`. So `r31` is
  loaded from the file seven times in the block.
- **Every access computes its address in seven instructions** before the load.

What this points to, in the order of the time each costs:
1. **CR liveness at exits**: drop the CR field a direct exit's target writes before reading it. Scanning the target's
   guest words at translation time is enough; a branch to the block's own start is the commonest case. Then XER.SO
   is read only where a field is really made.
   - **Done for targets among the block's own words** (2026-11-29, `cr_field_dead_at`):
     - **How the scan works**: it reads `src_words` from the target along the straight line. It stops, the field
       live, at a branch, a trap, SheepShaver's opcode or any form it does not know. It stops, the field dead, at a
       compare, record form, `mtcrf`, `mcrf` or `mcrxr` that writes the whole field.
     - **Why only the block's own words**: the block's source compare covers them, so a rewrite of the target
       retranslates the block that relied on it.
     - **Interrupts**: one taken at such an exit sees a stale field in CR, as the interrupted code never would.
       The guest resumes at the target, which writes the field before reading it. A lockstep has to mask the field
       there.
     - **Measured**: medians of four runs against four in A-B-B-A order on 7.6.1 and 8.6.
       - Gains: CoreMark +8 % and +9 %, Embench +12 % and +5 %, `cpu_sieve` +23 % and +31 %, `app_adpcm` and
         `app_jpeg_dec` +15 to +19 %.
       - All timed tests: +6 % (61 of 75 faster) and +1 %.
       - Noise: one run against one differs by 8 to 12 % per test, and no slower test is beyond that.
     - **Why the gain is smaller than the profile's share**: most exits that make a field go to another block's
       words. Liveness there needs the target's words in the block's source compare, or a mask kept per
       translated entry and checked at link time; neither is done.
2. **Unpinned GPRs cached within a block**: the FPR cache's scheme (`d16`–`d31`, written through) for the most-used
   unpinned GPRs of each block. GCC's and MrC's code leans on `r28`–`r31`, which the System profile left out.
   - **Done (2026-11-29)**, as one register:
     - **The register**: x29 is the only host register translated code leaves free. `jit_enter` saves it and C
       calls keep it.
     - **Why one is enough**: over the sampled blocks of both runs, one register per block removes 40 % of the
       unpinned loads, two 48 %, six 54 %.
     - **Which register**: `gslot_choose` scans the block's words before translating them and takes the one read
       most often.
     - **When it is loaded**: at the start of the first form that reads it (`gslot_before`), never inside a form,
       where a branch could skip it.
     - **Writes**: a result computed into it through `rdst` stays in w29 as well as in the file. Any other write
       (lmw, an update load into its own base, a handler call) forgets it (`gslot_after`). The file stays the
       truth, so exits, stubs and handlers need nothing. Every `rdst`/`rput` pair was read to check that the
       value stored is the one `rdst` gave.
     - **A first version, read only**, forgot the copy at every write. It took GPR loads from 17 % to 12 % of the
       samples and gained nothing on the M3: those loads hit the L1 off the critical path, and the wide core hid
       them. What a loop waits on is a value it writes and reads again, and that went through a store and a load.
       Keeping results in w29 is what gained: CoreMark +16 % on both Systems.
     - **Measured**: 8.6 alone, A-B-B-A, four runs each: all timed tests +2 to +3 % (59 of 75 faster).
     - **On a Pi 4**: the A72 is narrower than the M3, so the loads the read-only copy saved may count there.
3. **A shorter address check**: done otherwise (2026-11-30).
   - **What it waited on**: the access waited for `sub w16 = EA - low`, one cycle more on every hop of a pointer
     walk.
   - **Now**: X_BASE is the host address of guest 0, and the access is `[x20, wEA, UXTW]`, on rA itself when
     there is no displacement. The check (`mov`, `sub`, `sub`, `tbz`) runs beside it, its branch taken only
     outside the block.
   - **Outside the block**: a stub has the cold thunk route the offset and runs the access again on
     `[x20, x16]`.
   - **Stores**: a store's value is made in x3 before the check, since the thunk keeps x0–x15 and x17 is the
     check's.
   - **The constant**: `mov #low` stays. No register is free for it, and an EOR with it equals the subtraction
     only when the window is aligned to its own size, which RAM plus ROM is not.
   - **Measured**: best of four, one System at a time, while another session ran two emulators (two runs of one
     binary differed by up to 31 %). All timed tests +2 % and +3 %, CoreMark +13 % and +24 %. To read again on a
     quiet machine.
   - The original plan, for the record:
     - Use the guest register as it is, without copying it to `w0` (done).
     - Keep the guest RAM base in a register: no `mov #0x10000000` per access (no register free).
     - That makes five instructions instead of seven.
4. **CTR, LR and XER.CA kept in registers** across a loop rather than stored at every `bdnz`, `bl` or carry.
   - **Not done: measured first (2026-11-30, `testppc-jit` on the M3, 134 M iterations, best of five).**
   - **Context**: after items 1–3 the profile still gives these SPRs CTR stores 5–6.5 %, CA stores 2–5 % and LR
     2–4 % of the samples. No host register is left to hold any of them; x4 would have to leave the temporaries.
   - **CTR**: `lis; mtctr; loop: addi; bdnz` runs at 0.60 ns an iteration (about 2.4 cycles), CTR going through
     memory every time. The same loop counted in a pinned GPR (`addi; cmpwi; bne`, or `addic.; bne`) runs at the
     same 0.60 ns. The M3 forwards the store to the next load at no visible cost, and what an iteration costs is
     the back edge itself (budget, `spcflags`, the chained branch).
   - **CA**: four `addc`/`adde` per iteration take 1.05 ns against 0.66 ns for four `add`. That is about
     0.8 cycle per carry pair, on chains that go through memory.
   - **Why CA is not worth it here**: the profile shows no CA loads (0.0 %). The CA stores come from `addic`,
     `subfic` and `srawi`, whose CA nothing reads, so they are off the critical path.
   - **When to look again**: on a Pi 4. The A72 is three-wide, and its store-to-load forwarding sits on the
     chain, so CTR loops and carry chains may cost what they do not cost here. The loops above are the
     measurement to repeat there.
5. **Smaller items**:
   - `spcflags` and the budget at backward transfers folded into one test;
   - `mr` as one move;
   - the clock seam read from the counter register rather than through `mach_absolute_time`.

**`qd_text` on 8.6** costs 4.2–4.7 s per pass against 0.2 s on 7.6.1. The translator gives it its usual factor:
46 s interpreted.
- **Where its samples fall**: native code low in RAM, in the System heap (around `1018f580`–`102b31c0`). The same
  addresses recur in every pass of the depth sweep, and the ROM's emulator takes 2–11 %.
- **So it is what 8.6 runs to draw text**, the Font Manager's path, not a cost of the emulation.
- **Font smoothing is part of it, not all**: smoothing is on by default and the run leaves it as the System set it
  ([Benchmarks](../../contributing/benchmarks.md)), but at 1 bit, where nothing is smoothed, a pass still takes 3.1 s.
- **Which fragment it is** is not known yet.

### `cpu_interp` on the A72: placement, then replicated dispatch (2026-12-12)

**The symptom.** On the Pi 4, `cpu_interp` took one of three times by boot (3.31, 3.45, 3.77 s, 9.2.2) and none
of them moved with the patches that sped everything else; on the M4 it is 0.16 s and steady.
- **The PMU** (profiled kernels, `scripts/pi-profile.py`): 8.54 G instructions and 14 M mispredicted branches
  before `0058`–`0067` (13 % of its 109 M dispatches), 5.95 G and 78–97 M after (71–89 %), at about 35 cycles a
  miss. Fewer instructions, more time.
- **Not the range checks**: with the guest space off (`guestspace=0`, every load and store checked again) the
  misses stay at 78 M. A longer check that adds no branch (`PPC_JIT_SHORT_CHECK=0`, a subtraction more) brings
  them to 14 M and the test to 2.65 s, while every other test loses 5–10 % to the longer code.
- **Placement**: aligning every block (`jitalign`) moves it as surely, 3.80 s at 16 bytes, 4.25 at 64, every
  boot the same. Code that changes no instruction of the test's path changes its time.
- **Why**: the test is GCC's switch. Every case ends with `b` to one 10-word dispatch (`clrlwi`, `cmplwi`,
  `addi`, `bgt`, `lwz`, `slwi`, `lwzx`, `add`, `mtctr`, `bctr`): one guest `bctr`, so one host `BR` for every
  case, whose target the A72 guesses from that branch's address and the path to it. Whether the paths of the
  cases fall apart in its tables is the luck of where the blocks lie.

**The fix (`0070`)** is the threaded interpreter's: each case gets its own copy of the dispatch.
`compile_block` follows such a `b` once per block and translates the dispatch's words after the case's, so
the indirect branch a case ends with is its own and predicts the case that follows it.
- **Cost**: a second range of source per block. The CR liveness scan and the source compare read it through
  `0027`'s two hooks; an invalidation finds tails through a list behind a page filter (without the filter,
  `cpu_codegen`, which writes and announces code at every call, went 0.551 to 0.640 s; with it 0.560).
- **Pi 4, best of three against the kernel without it, alternated** (2026-12-12): `cpu_interp` 3.33–3.45 to
  1.43 s on 9.2.2, every boot within 2 ms, and 2.04–2.68 to 1.42–1.59 s on 8.6; all timed tests 382.3 to
  380.9 s and 300.0 to 299.0 s; checksums identical.
- **What it costs**: `cpu_codegen` 2–4 % (every `b` translated is looked at). `cpu_stream` was 6 % slower on
  9.2.2 and 3 % on 8.6 in every full run, but nothing it runs is translated differently (a `memcpy` and a
  loop, no `bctr`): it takes 2.24 s or 2.33–2.40 s by boot, on either kernel. Six boots each with only the
  `cpu_` tests: 2.236–2.295 s without the patch, 2.245–2.398 with it, 2.238–2.279 with it in a kernel laid
  out otherwise (code arena at `0x43c0000` instead of `0x3fb0000`); the best runs are equal. Where memory
  lies, as for `cpu_interp`'s branches, not what the patch translates.
- **M4** (desktop, best of three): `cpu_interp` ×0.93 and ×0.95, all timed tests ×1.01 and ×1.00. The `cpu_`
  tests moved 1–4 % between the two binaries; the same binary with `PPC_JIT_TAIL=0` and `=1` gives ×1.000 on
  8.6, so that was where the code lay, not the tails.
- **Verified**: three vectors (`vectors/tail.txt`), the third rewriting a word of the dispatch halfway and
  announcing it: without the tails' list in the invalidation it reads the old word, as it should fail.

### Phase 5 — AltiVec, when the counter shows vector forms in the workloads that matter

- **Whether to start**: the pair `cpuppc 750` and `7400` ([Phase 2](#the-guests-processor-cpuppc)), read after
  Phase 4 on the application named for it, with OkapiaBench and Speedometer for the System's own vector use: whether
  the scalar path, translated, matches the vector one at the interpreter's cost. If it does, the default may become a
  750 (a decisions.md entry) and AltiVec stays with the interpreter.
- **The pair after Phase 4 (2026-11-29, M3, desktop headless, canonical OkapiaBench `0e655fad…`, `--repeat 3`,
  7.6.1 and 8.6 at once)**: every check of both models equals the interpreter's, and both Systems print
  `ppcf none`. Interpreted, 7400/750 is 1.015 on 7.6.1 and 0.980 on 8.6 (geometric mean over the timed tests).
  Translated, the 750 run first gives 0.962 and 0.964, and the 7400 run first gives 0.989 and 0.999; the median of
  the six runs per model, pooled over both orders, gives 0.978 and 0.981. Pure integer tests such as `cpu_sieve`,
  which cannot depend on the PVR, move by the same few percent. The first model run is the slower one, and no
  difference is left beyond that order. This is what the [`cpuppc`](#the-guests-processor-cpuppc) analysis
  expected: no software sees AltiVec through Gestalt, so the pair cannot answer this phase's question. The default
  stays a 7400. The question waits for the `vec_` family and for something that announces vector instructions in
  `ppcf`, which nothing in SheepShaver writes.
- **Pitfall met on the way**: the desktop's `build/desktop` held objects built without `OKAPIA_JIT_PPC=1`, and
  relinking with it produced a binary with no translator (`?jitppc: no PowerPC translator in this build`, which
  `okapia-desktop.log` records). `run.py` does not check for `PowerPC translator running` behind a `jitppc true`
  column, so it timed the interpreter in a column named for the translator. A change of that switch needs a clean
  `OUT` (`src/hosts/desktop/Makefile:185-187`), or a fresh one: `OUT=<dir>`.
- **Layout**: kpx keeps vector words in PowerPC order, byte i at host byte i ^ 3 and halfword i at i ^ 1 (`ev_mixed`,
  `ppc-operands.hpp:150-174`); `lvx` is four big-endian word reads at ea & ~15 (`ppc-execute.cpp:1314-1338`), so
  `LDR Q` then `REV32` matches the handlers. Lane-wise arithmetic needs no remapping; `vperm` (EOR #3 on indices and
  result positions), `vsldoi`, merges, packs, byte and halfword splats, `lvsl`/`lvsr` and element loads do.
- **VSCR**: SAT is set by saturating forms (`ppc-execute.cpp:1393` and others); NEON reports saturation in FPSR.QC,
  so it is copied. NJ is never read (`get_nj` unused): no FZ for vector FP.
- **CR6**: vector Rc forms write it (`ppc-cpu.hpp:127-135`). Vector registers stay in `regs` in a first version, and
  VR and VSCR join every comparison.
- **OkapiaBench's `vec_` family**, written before this phase starts so that the interpreter's numbers exist first:
  - **Gated as applications gate**: on Gestalt `ppcf` bit 4 (`gestaltPowerPCHasVectorInstructions`), never on `cput`
    or the PVR. Without it, each `vec_` test writes `skipped (no AltiVec)`, so `run.py` does not read a missing line
    as a crash; the header prints `ppcf` beside `cput` (`tools/okapiabench/okapiabench.c:98`). Under `cpuppc 750` the
    family must read skipped, which checks that the System derives `ppcf` from the PVR. `-DVEC_FORCE` runs it
    regardless, for the harness and the translator, since kpx executes vector forms whatever the PVR; such a build
    crashes a real G3.
  - **A scalar twin per test**, the same computation without vectors: the check is that both hash alike, so the test
    carries its own verdict without a reference column, on the desktop and on the board; the ratio of their times is
    what the translator gives, before and after this phase.
  - **The forms this phase names as traps**: `vperm`, `vsldoi`, merges, packs and byte and halfword splats (the lane
    renumbering above); the misaligned-load idiom `lvsl` + `lvx` + `vperm`; saturating adds (VSCR[SAT]);
    `vmaddfp`/`vnmsubfp` and the estimates `vrefp`/`vrsqrtefp`; `vcmp*.` into CR6; `mfvscr`/`mtvscr` and VRSAVE.
  - **Built in one file, `vec.c`**, with `-mcpu=7400 -maltivec -Wa,-maltivec`, so the scalar code cannot pick up
    vector instructions. Checked with Retro68's GCC 16.1 (2026-11-28): it emits `vaddshs`, `lvsl`, `vperm` and
    `vcmpequb.` from `vec_*` calls; its driver does not pass `-maltivec` to the assembler, which rejects the opcodes
    without `-Wa,-maltivec`, and its install has no `altivec.h`, taken from GCC's sources
    (`gcc/config/rs6000/altivec.h` in the Retro68 tree). Its leaf functions leave VRSAVE alone; whether Mac OS needs
    VRSAVE kept (`-mvrsave`) for the vector registers to survive a task switch is checked on the interpreted engine
    before the family judges any translator.
  - It says whether the translation is right and fast, not whether real software gains from AltiVec: that stays the
    application named in [Open questions](#open-questions).
- **Teaches**: how AltiVec maps onto NEON, and whether Mac software's vector paths matter here.

### Phase 6 — leaving experimental

What the 68k translator still owes, owed here too
([Decisions](../../project/decisions.md#no-jit-by-default-two-experimental-ones)): Speedometer CPU at least 2× the
interpreter on the Pi 4; the durability tests green; Shut Down and five restarts in a row on the Pi; `run-test.sh` on
the Pi card's images (run under QEMU, `scripts/run-test.sh:39`); no allocation while the Macintosh runs. For the
PowerPC, a proposed addition to decisions.md in the same change: Mac OS 7.6.1 and 8.6, and a New World ROM boot.

### Deliverables

| Milestone | Code | Docs |
|---|---|---|
| Phase 0 | `0016` guards, `0017` harness, `0018…` interpreter fixes, each with its test; `testppc` interpreter-only, `check_ppc_core`, `check_ppc_fpu`; the recorder started and dumped (`OKAPIA_PPC_FLIGHT`; `kernel_ppc.cpp`, `main_okapia.cpp`, `sheepshaver/cpu_ticks_okapia.cpp`, `main_desktop.cpp`) and the kernel's `-DPPC_FLIGHT_RECORDER=0`; `testppc --trace` for the interpreter; 0004 rewritten in place; `PPCEXTRA`; `ENGINE_WRAPS` per engine; PowerPC trace build with the FP stream, and the profile | engine-powerpc.md (CPU section, seam counts blocks, `jit68k` disabled, status box); build.md (patch table, 0004's wording, `ENGINE_WRAPS` per engine, the PowerPC trace build); testing-and-debugging.md (`OKAPIA_PPC_FLIGHT`, `ppc-flight.log`); desktop.md (`PPCEXTRA`) |
| Phase 1 | — | `ppc-jit-designs.md`, `apple-68k-emulators.md` |
| Phase 2 | the translator patch; `OKAPIA_JIT_PPC=1` in the desktop Makefile (the kernel's lands with `jit_ppc_circle.cpp`, Phase 2b); the harness's translator side (`testppc` interpreter against translator, `--trace` under `PPC_JIT_BLOCK=1`) and `tests/host` running it on arm64 hosts; `jitppc`; `cpuppc` (independent of the translator, may land first) | engine-powerpc.md "The translator", Pitfalls, Development notes; preferences.md; AGENTS.md (settled decisions, Commands) |
| Before the first V2 | `tools/okapiabench`: `-DFAMILY`, `-DSHUTDOWN`, the `io_` family, the verdict build; `run.py`: PowerPC boot mode, `MISSING`, files without `END` refused, `--compare` on checks, the OkapiaBench binary's hash beside every result, a `jitppc true` column refused without the translator's start line in `okapia-desktop.log` | benchmarks.md (OkapiaBench, `run.py`'s options) |
| Phase 2b | `ExecMemArena()`; `jit_ppc_circle.cpp`; `run-test.sh` and `screenshot.sh` for the PowerPC; `scripts/bisect-jit-ppc.sh`; the boot signal; `JIT_PPC_SELFTEST` | engine-68k.md (arena moved); architecture.md (arena row, rename rule) and build.md's rename rule; startup-and-shutdown.md (flush at `OP_RESET`, Shut Down from a handler); testing-and-debugging.md (QEMU runs unpublished code, `run-test.sh` for the PowerPC) |
| Boot menu | `OKAPIA_TRANSLATOR_PPC`; the second box in both languages | boot-menu.md; desktop.md (on by default on arm64 or not) |
| Each Pi reading | — | benchmarks.md, a section per run; decisions.md, a third experimental translator under the same heading (six pages link its anchor) |

### Verdict points

- **V1** (the first host, harness): the timing kernels, interpreter against translator, median of five. A reading, no
  Mac.
- **V2** (the first host, desktop Okapia headless, through `run.py`'s PowerPC boot mode): `--repeat 3`, OkapiaBench 2 on
  7.6.1
  and 8.6, the preference off and on in one binary, each reading naming its `cpuppc`; after Phase 4, one pair 750
  and 7400 with the translator on. Every check equals the interpreted run on the same host. Read:
  CoreMark, Embench, the `cpu_`/`qd_`/`tb_` medians; for the ROM's 68k emulator, `tb_traps`, `tb_packbits` and the
  68k-only build on 8.6 (CoreMark 147 on the M4, 2026-11-27).
- **V3** (Pi 4, one kernel, one card, sessions ended with Shut Down): Speedometer 4 CPU (the 68k decision's metric),
  three runs each way, each naming its `cpuppc`; an OkapiaBench `-DFAMILY=cpu_` build
  ([OkapiaBench as the verdict](#okapiabench-as-the-verdict)); the tick count
  against the clock, compared with the interpreter's on the same board; revision, frequency, temperature and System
  recorded.
- QEMU judges correctness only. Kernels and cards are measured from copies outside the tree, since other sessions
  build in this checkout.

### Acceptance

- **Every commit that adds or changes a form**: `compare.py` on all vector files; `fuzz.py` on fixed seeds, and its
  family under each POISON mode; `selfmod.txt`; the `check_ppc_core` and `check_ppc_fpu` digests unchanged unless the
  commit is an interpreter fix, which says so; `testppc --rom "$OKAPIA_PPC_ROM"` with an Old World ROM, outside
  `tests/host`, which cannot hold a ROM.
- **Desktop boot**: 7.6.1 and 8.6 to the Finder by screenshot; OkapiaBench through `run.py`, checks equal to the
  interpreter's with the same `cpuppc`, 750 as well as the default, and a clock lag no worse than the interpreter's on
  the same host; the stray count no higher; the decline report read; one run each with `PPC_JIT_IRQ`, `PPC_JIT_FLUSH`
  and a 128 KB arena.
- **Circle**: a QEMU boot, `JIT_PPC_SELFTEST` PASS, `run-test.sh` with the PowerPC engine and its boot signal, Shut
  Down; `gStrayCount` zero on a complete 7.6 boot with `jitppc true`, as without.
- **Pi 4**: `JIT_PPC_SELFTEST` and the FP digest PASS; OkapiaBench and Speedometer; the seam's reported rate at the
  rate the poll was given; restarts and the engine switch with free heap logged.

## Toolkit and verification

### The tools, in order

Each serves several decisions, and none is a gate. Numbered by kind; they land 1, 2, 3, item 7's build half, 4, 5, 6, 8,
then the rest of 7 and 9 (the paragraph after the list).

1. `0016`: `#ifndef` guards on the `PPC_*` switches of `SS/Unix/sysdeps.h:115-121`, `:124`, and the decode cache's
   size as a guarded define. Proof: `-dM -E` on `ppc-cpu.cpp` with `-DPPC_FLIGHT_RECORDER=2 -DPPC_DECODE_CACHE=0`
   prints 1 and 1 before, 2 and 0 after.
2. `0017`: `SheepShaver/jit-test/`, the twin of `BasiliskII/jit-test/`, written in `external/macemu` and exported:
   `testppc` (with `--rom FILE [--pef FILE]`, [Fixed cases](#fixed-cases)),
   `vectors/{macemu-jit,forms,extra,selfmod,kernels}.txt`, `compare.py`, `fuzz.py`. Interpreter only at first, the
   decode-cache build against the cache-free one. Two interpreter builds that share a bug agree, so the first red case
   is `check_ppc_fpu`'s `mtfsb1 31; mffs` (RN reads 0, the architecture gives 1).
3. `tests/host`: a target that builds `testppc` against the patched `external/macemu` and runs `compare.py` and fixed
   fuzz seeds, the translator on arm64 hosts and the interpreter elsewhere; `check_ppc_core`, the interpreter's
   integer stream, pinned; `check_ppc_fpu`, the FP known answers, each added with its fix (4). Today `tests/host`
   builds no `kpx_cpu` (`tests/host/Makefile:45`). This also gives the
   tree the regression test the 68k translator still lacks.
4. The interpreter fixes, `0018…`, each with its test: for an FP fix, a vector in (2) and a known answer in
   `check_ppc_fpu`; for the decode cache, `selfmod.txt` against the cache-free build; for `spcflags`, the `LDXR`/`STXR`
   loop read in the kernel's objects (`cortex-a72`, no LSE; the desktop's clang emits `LDSETAL`/`LDCLRAL` for the same
   calls) ([Risks](#risks)); for `logging`, a `testppc` run with the recorder on
   and off. The FP stream's digest is pinned after the last FP fix.
5. Traces of interpreted runs: the flight recorder started and dumped (Phase 0), and `testppc --trace`, on the
   principle of kpx's `PPC_EXECUTE_DUMP_STATE` (`ppc-config.hpp:112-119`, settable with `-D` today, which prints every
   register after each instruction but the FPRs as `%02.5f`): FPRs and FPSCR in hex, from the interpreter, and from
   the translator under `PPC_JIT_BLOCK=1` once the skeleton exists: two traces a failing vector diffs line by line.
6. In the translator patch, from its first commit: the test modes, the bisect switches with the lockstep,
   `PPC_JIT_PARANOID`, the counters, `JIT_PPC_REPORT_DECLINES`, and on hosted builds the translator's part of the
   fault report ([Trace the guest first](#trace-the-guest-first)).
7. `jit_ppc_circle.cpp` and a PowerPC trace build: modes set by `setenv` from build defines; `JIT_PPC_SELFTEST`, the
   FP digest on the board, the counters in the seam's five-second line. kpx's own tables (`ppc-cpu.cpp:380-443`:
   predecode count and time, generic calls, which need `use_jit`, `:409`, and register use), enabled by
   `PPC_PROFILE_*` once `0016` guards them, print from `~powerpc_cpu`, which runs at Shut Down (`QuitEmulator` calls
   `exit_emul_ppc`, `src/common/sheepshaver/main_okapia.cpp:364-365`, which deletes the CPU,
   `sheepshaver_glue.cpp:902`), but through `printf`: to the serial port on Circle, and on the desktop lost unless
   stdout is a terminal, since `halt()` ends in `_exit(3)` (`src/hosts/desktop/main_desktop.cpp:522-527`) and
   `run.py` discards stdout. The counters belong in the five-second line; what a hosted build prints at exit goes
   through `HostLog`. Two build fixes come with it:
   - `OKAPIA_TRACE=1` passes the 68k's `Sys_read`/`Sys_write` wraps to the PowerPC partial link as well
     (`src/kernel/Makefile:450-452`, `:672`), which defines no wrapper, and the rename keeps undefined `__wrap_` names
     as they are (`:674-681`): the PowerPC half's disk calls would bind to the 68k's trace wrapper and its copy of
     `Sys_read`. Seen in a toy partial link, to confirm with a real trace build. `ENGINE_WRAPS` is split per engine,
     and the merge fails when `nm -u engine-ppc.o` lists a `__wrap_` symbol the PowerPC half does not define.
   - The desktop Makefile has no extra-flags hook for the PowerPC objects (`src/hosts/desktop/Makefile:173-180`;
     `PPCDEFS`, `:221-237`, is set per object): a
     `PPCEXTRA` variable, so the profile and the recorder's level reach the first host without editing `PPCFLAGS`.
8. `tools/okapiabench`: `-DFAMILY`, `-DSHUTDOWN`, an `io_` family, a verdict build, `ppcf` in the header, and before
   Phase 5 the `vec_` family
   ([Phase 5](#phase-5--altivec-when-the-counter-shows-vector-forms-in-the-workloads-that-matter)); `run.py` boots
   desktop Okapia,
   shows a missing test as `MISSING`, refuses a file without `END`, and compares checks under `--compare`
   ([OkapiaBench as the verdict](#okapiabench-as-the-verdict)).
9. `scripts/`: `run-test.sh` and `screenshot.sh` for the PowerPC engine; `bisect-jit-ppc.sh`.

Items 1–5 come before the first translated form, except item 5's translator trace, which lands with the skeleton.
Item 7's build half (the `ENGINE_WRAPS` split, `PPCEXTRA`, the PowerPC trace build with the FP stream and the
profile) comes before item 4: the `fmadd` fix is judged by the same digest on the desktop and the board, and the
profile is Phase 0's measurement. `jit_ppc_circle.cpp`, `JIT_PPC_SELFTEST` and item 9 open Phase 2b, before its first
QEMU boot; item 8 comes before the first V2.

### Instruments

- **PowerPC profile**, behind a define set through `PPCEXTRA` on the desktop, the first host, and through the trace
  defines on Circle (a `TRACE_SRCS` twin for the PowerPC half: today `TRACE_SRCS` reaches only the 68k engine,
  `src/kernel/Makefile:200-205`; the trace defines, `:449-473`, reach both engines' compiles, but no PowerPC-side file
  reads them), sampled at the 1 kHz seam:
  - PC class: the ROM's 68k emulator code from `ROMBase+0x460000` and its dispatch table from `+0x480000`
    (`rom_patches.cpp:748-749`; the table's end, `+0x500000`, inferred from 65,536 entries of 8 bytes); other ROM;
    RAM;
  - `XLM_RUN_MODE`, `execute_depth`, and r24 (the 68k PC) while emulating.
  Counted: decode-cache whole flushes, `invalidate_cache_range` calls and their range sizes, bank hits. It serves:
  where 8.6 spends its time, the pinned set, the return table's size, the coherence policy, nesting, Phase 5. Host
  time inside `EmulOp` is invisible to it; upstream's `EMUL_TIME_STATS` counters cover that.
- **Translator counters**, from its first commit, in static storage, printed in the seam's five-second line when
  `perfreport` is on (`cpu_ticks_okapia.cpp:146-165`) and at exit on hosted builds:
  - exits by kind (budget, unlinked, table miss, stale, handler leave) and loop entries by reason (new, stale,
    evicted), 0012's set (`0012:3255-3270`);
  - interpreted forms by decoded entry, top 30; SheepShaver opcodes by selector;
  - instructions at `execute_depth > 1`;
  - cold memory-path hits by bank; `gStrayCount`; stores into the ROM range after boot;
  - flushes by origin (`icbi`/`isync` ranges, `MakeExecutable` ranges, whole, for room) and revalidations;
  - arena bytes in use.
- **Decline report** in the trace build: each form left to the interpreter, printed once, the twin of
  `JIT_ARM64_REPORT_DECLINES`.

### The harness, `testppc`

- **The core alone**: `ppc-cpu.cpp`, `ppc-decode.cpp`, `ppc-execute.cpp`, `mathlib/`, `vm_alloc.cpp` and the
  translator, under a `powerpc_cpu` subclass. Stubs as `test-powerpc.cpp:197-222` names them (`PrefsFindBool`,
  `GetTicks_usec` fixed so that `mftb` is deterministic, `HandleInterrupt`, `ROMBase`, `PVR`, `TimebaseSpeed`), plus
  `powerpc_check_ticks`. Its own `config.h`, as the 68k harness has; `SS/Unix/sysdeps.h`'s `PPC_*` switches set with
  `-D`, which `0016`, landed before it, allows.
- **Okapia's memory model, not a flat one**: `VM_PORT_PLACES_GUEST`, with the harness's own `gZeroPage`,
  `gKernelData`, `gStrayPage`, `gGuestLow`/`gGuestSize` and `VMBaseDiff`; guest RAM at `0x10000000` and the ROM after
  it ([PowerPC engine](../../topics/engine-powerpc.md#memory-layout)). Code at RAM+`0x4000`, r1 at RAM's top −`0x4000`,
  and an implicit `blr` to a sentinel: `macemu-jit`'s offsets (`sheepshaver_glue.cpp:1699-1720` there), so its
  vectors run unchanged.
- **Opcode 6 keeps SheepShaver's encoding**, which the translator must handle: selector 1 returns to the harness;
  selector 2 runs a harness native op, with and without FN; the `EMUL_OP` range holds the harness's actions (a
  nested `execute()` in `Execute68k`'s shape, `TriggerInterrupt`, `invalidate_cache_range`, a host call that reads
  every register); selector 0 has one vector of its own.
- **Compared after each vector**: every GPR; FPRs as bits; FPSCR with FPRF; the packed CR; XER's four bytes; LR; CTR;
  PC; VSCR and VRs; `reserve_valid`/`reserve_addr`; a memory window; both banks; `gStrayCount`/`gStrayFirst`; and the
  instructions retired, translated plus interpreted equal to the interpreter's count.
- **Safety and reporting**: a watchdog for a vector that runs away, `sigsetjmp` on SIGSEGV/SIGBUS, as the 68k harness
  does (`harness.cpp:35-36`, `:63-70` on the clone); `compare.py` prints how many vectors ran fully translated, partly,
  or interpreted only (`compare.py:26-33`).
- **`test-powerpc.cpp` is a source of cases, not the runner**: it compares only rD, XER and CR (`:990-995`) and writes
  its results only under `NATIVE_POWERPC` (`:2203-2213`). `0017` gives it a record mode on other hosts
  ([Upstream form](#upstream-form)) — the interpreter writes, `--jit` reads, `--jit` reaching `enable_jit` only under
  `PPC_ENABLE_JIT` today
  (`:2193-2197`).

### What the harness compares against

- **The interpreter after Phase 0's fixes**, which land before the first translated form
  ([The tools, in order](#the-tools-in-order)). Where kpx still differs between hosts, the architecture is the
  reference (`check_ppc_fpu`).
- **Code changes are compared against a cache-free build** (`PPC_DECODE_CACHE 0`, the plain loop of
  `ppc-cpu.cpp:732-760`), never against the decode cache; the decode-cache fix takes its test from that harness.
- The integer stream (`check_ppc_core`) is pinned first. Each FP known answer lands with its fix, and the FP
  stream's digest is pinned after the last FP fix, so no pinned digest records a known bug. A later interpreter fix
  changes the digests once, in its own commit, and says so.

### Fixed cases

In the 68k harness's format, `name|words|optional GPR0-31 CR|optional memory`, plus an optional expected state (GPRs,
FPRs as bits, FPSCR, CR, XER, memory) for the cases whose answer is written down rather than taken from the interpreter:
the straddling accesses of `extra.txt` and the FP edges:

- **`macemu-jit.txt`**: the fork's 298 ordered vectors and 5 regressions, extracted from its `jit-test/run.sh` by a
  script (bash arrays). Hand-written integer, CR, branch and string sequences, with no register seeding. The fork
  compared GPR0–31, CR, LR, CTR and XER only (`sheepshaver_glue.cpp:1898-1910` there) and ran each case as a whole
  SheepShaver under Xvfb (`run.sh:81-131`); here they run in-process, the full state is compared, and their expected
  values are not used. `mftb_basic` (`run.sh:445-452`) needs the fixed clock. No notice states the file's licence
  (`run.sh:1-12`); it is settled as for the 68k file (`vectors/macemu-jit.txt:1` on the clone).
- **`forms.txt`**, generated from `test-powerpc.cpp`'s operand sets (integer, rotate, compare, CR logical, VMX
  arithmetic and loads: `:1367-1851`) crossed with its XER values (`gen_xer_values`, `:889`).
- **`extra.txt`**, by hand, for what neither reaches:
  - every load and store form, with update and indexed, at each bank's two edges: `0x2ffc`–`0x3003`; `0x5fffe000` and
    `0x60000000` ±4; `0x68ffe000` and `0x69000000` ±4; `gGuestLow`−4 and `gGuestLow + gGuestSize`; the block's last
    word. An access that straddles an edge is routed by its first byte (`vm.hpp:212-216`), so its expected result is
    decided and written down, not taken from the interpreter;
  - `lmw`/`stmw`/`lswi`/`lswx`/`stswx` with `byte_count`; `lwarx`/`stwcx.` with a matching and a mismatched
    reservation; `bclr`/`bcctr` with LK; `mtcrf`/`mcrf`/`mcrxr`;
  - `stfs` inside and outside exponents 874–896; `mffs`/`mtfsf`/`mtfsb`; every opcode-6 selector;
  - integer edges: `divw` by 0 and `INT_MIN`/−1; shift amounts 31, 32 and 63; `rlwinm` with MB > ME and MB = ME + 1;
    update forms with rA = rD and rA = 0; `lswi` with nb = 0 and register wrap.
- **Real code, `testppc --rom FILE [--pef FILE]`**: every synthetic file above misses what compilers and Apple's
  engineers actually wrote. On the model of `macemu-jit`'s `rom-harness` ([Phase 1](#phase-1--readings)): the ROM's
  PowerPC code, the 68k emulator included (file offset `0x360000` of a 4 MB Old World ROM, which `PatchROM` copies to
  `ROMBase+0x460000`, `SS/rom_patches.cpp:728-729`, `:749`), and optionally a System's PEF code, cut into
  blocks; registers seeded, base registers pointed into the filled RAM window; kpx itself as the reference, not a
  subset interpreter; blocks with memory accesses kept, which the `rom-harness` skips
  (`external/macemu-jit/SheepShaver/rom-harness/README.md:11`). It needs a ROM, so it runs outside `tests/host`.
- **`kernels.txt`**, timing loops: the fork's `ss-ppc-register-loop-v1` (`addi`, `add`, `xor`, `rlwinm`, `add`,
  `bdnz`; `sheepshaver_glue.cpp:1642-1659` there); a load/store loop; a `blr` call/return loop; a `bctr` dispatch
  through a table of 8-byte entries indexed by a halfword (`Execute68k`'s mechanics); an FP loop. They inform the
  pinning and return-table choices without a boot.

### Fuzzer

`fuzz.py <seed> <count> [families]`:

- random sequences drawn from kpx's decode table (`ppc-decode.cpp`);
- base registers inside a RAM window filled with a fixed pattern, one access in eight at a bank edge;
- integer operands from an edge list (0, 1, `0x7fff`, `0x8000`, `0x7fffffff`, `0x80000000`, `0xffffffff`…), as the
  68k fuzzer's `EDGE` does (`fuzz.py:15-19` on the clone); CR, XER's SO/OV/CA and FPSCR's RN random;
- FPRs from classes: ±0, ±∞, quiet and signalling NaN with payloads, double and single denormals, the
  single-precision edges, the .5 and 2^31 ties for `fctiw`;
- branches forward, or bounded loops (`bdnz` with a small CTR), so that side exits and lazy CR cross exits;
- every FP family under each RN value 0–3: kpx is built without `-frounding-math` or `-ffp-contract`, so how the
  compiler treated `-mathlib_fmadd` in directed modes is not established.

On a difference, the sequence is rerun with one instruction per block (`PPC_JIT_BLOCK=1`), which names the first
instruction whose state differs; the sequence is then shortened. Each family also runs under each POISON mode. The
harness runs under ASan and UBSan, as the softfloat did ([68k engine](../../topics/engine-68k.md#development-notes)),
and is shown to fail: a build switch that miscompiles one form on purpose must turn `compare.py` red. The fork's 68k
harness once read a failed emulator as 0 ([68k JIT](jit-68k.md#macemu-jit-since-august)).

### Code that changes

`vectors/selfmod.txt`, compared against the cache-free build:

- patched, then `dcbst`/`sync`/`icbi`/`isync`;
- patched with no announcement: no reference here, both runs must only be repeatable;
- two instructions swapped, then announced: an order-blind check once accepted stale code
  ([68k JIT](jit-68k.md#macemu-jit-since-august));
- `icbi` lines accumulated into one range (`ppc-execute.cpp:1259-1283`), including a line in the middle of a block that
  starts before it, and a range over 128 KB;
- `isync` inside the block being invalidated: the block must end there;
- a block that is a single branch;
- a harness op calling `invalidate_cache_range` over translated and untranslated ranges;
- a store into the ROM range, with the expected result the Phase 2 decision gives.

**In the guest**: `cpu_codegen` (`tools/okapiabench/cpu.c:335-363`) rewrites four words and calls
`MakeDataExecutable` 300,000 times; its sum is the check. Whether `MakeDataExecutable` reaches SheepShaver's native op
or issues `icbi`/`isync` is not established; the flush counters say.

**Guest or translator?** Two interpreter builds bracket it: one whose decode cache never flushes whole, one that
flushes every n blocks (both need the guarded size). Today the interpreter forgets everything whenever 32,768 decoded
instructions fill (`ppc-cpu.cpp:668-674`), which hides an unannounced write that a 16 MB arena would expose. Once the
invalidation fix has landed, a fault that also appears with the never-flushing interpreter is the guest's.

**`PPC_JIT_PARANOID`**: every block entered from the loop is compared with its source, even when the epoch has not
moved; the count and the first PCs of code changed without an announcement go to the log.

### Test modes

Environment variables on hosted builds; on Circle, `jit_ppc_circle.cpp` sets them with `setenv` from a build define,
as `jit_circle.cpp:278-283` does for route A.

- **`PPC_JIT_POISON=flags`**: blocks said to ignore incoming CR0, CR1, XER.CA or FPRF are entered with them garbage
  (0012's `B2_JIT_POISON`, `0012:3188-3191`, `:3225-3226`); **`=scratch`**: `x0`–`x17` filled with a pattern after
  every helper return; **`=shadow`**: while translated code runs, the in-memory copies of the pinned GPRs hold a
  pattern, so a handler reached without a full write-back reads garbage.
- **`PPC_JIT_IRQ=n`**: `SetInterruptFlag(INTFLAG_VIA)` and `TriggerInterrupt()`, as the tick does, every n returns to
  the loop, so a fault tied to where an interrupt lands repeats.
- **`PPC_JIT_FLUSH=n`**: every translation forgotten every n returns.
- **`PPC_JIT_CODE_SIZE`**: a 128 KB arena that fills (0012's `JIT_ARM64_CODE_SIZE`).
- **`PPC_JIT_LUT_BITS=0`**: a one-entry return table, so every lookup collides.

Harness cases only these modes reach: a loop spinning on the CR bit `HandleInterrupt` ORs in `MODE_68K`, which must
end (the budget brings the loop back, CR is in memory at every return); a nested `execute()` whose inner run fills a
small arena, from which the outer frame must leave, never return into rewritten code; two blocks colliding in the
return table, one in RAM and one in ROM.

### Bisect switches

Delivered like the test modes; build defines on Circle. Most are branches the translator needs anyway.

- **`PPC_JIT_HELPERS=1`**: every instruction through its handler — the skeleton, kept. A fault that survives it
  belongs to the frame (exits, chaining, table, epoch, seam, interrupts); one that disappears belongs to a form.
- **`PPC_JIT_BLOCK=n`**: at most n instructions per block.
- **`PPC_JIT_CHAIN=0`**, **`PPC_JIT_LUT=0`**, **`PPC_JIT_PIN=0`** (every guest register written back after every
  instruction), **`PPC_JIT_MEM=0`** (every access through `vm_*`), **`PPC_JIT_FP=0`**.
- **`PPC_JIT_FORMS=<set>`**: the decoded forms translated, the rest declined (a file hosted, a compiled-in list on
  Circle); `scripts/bisect-jit-ppc.sh` halves the set until the harness, a boot screenshot or an OkapiaBench check
  flips. kpx keys its `generic_calls_count` by decoded form too, but only dyngen increments it
  (`ppc-translate.cpp:1529`), so the counter is ours to write.
- **`PPC_JIT_RANGE=lo-hi`**: PCs in that range interpreted.
- **Accounting**, in debug builds: translated plus interpreted instructions equal the interpreter's count on the
  same vector.
- **`PPC_JIT_LOCKSTEP=n`** (hosted, from the skeleton on), chaining off: at every nth loop entry, save PC, GPR, FPR, VR,
  CR, XER, LR, CTR, FPSCR, VSCR, VRSAVE and the reservation field by field, about 1 KB (`ppc-registers.hpp:229-247`),
  never
  `spcflags`, and start a store log; run the block translated and save its state; roll registers and memory back, and
  set the host's rounding mode from the restored FPSCR, as `mtfsb` does (`ppc-execute.cpp:1124`), since a translated
  `mtfsf`/`mtfsfi`/`mtfsb` leaves FPCR changed;
  replay with the cache-free interpreter's step, not `execute()`, which would run `powerpc_check_ticks` and
  `check_spcflags` (`ppc-cpu.cpp:754-760`), to the same exit PC and count; compare registers and stores, and name the
  first block that differs with its source and its AArch64. During each pair, the lockstep raises a flag that
  the desktop's tick thread (`src/hosts/desktop/board_desktop.cpp:217-239`) reads before calling its handler
  (`:232-236`), so no interrupt lands; the flag is lowered after the compare. Stores are logged by the translator's
  debug store path and a debug hook in `vm.hpp`'s write functions, in the translator patch under `PPC_JIT_LOCKSTEP` and
  compiled out otherwise. Blocks with opcode 6, `mftb`, `sc`, stray-page accesses or impure helpers are skipped. A
  checked block
  costs one translated and one interpreted pass. It turns a differing OkapiaBench check into a block and a register,
  which the 68k translator never had.

### FP known answers and a pinned stream

The 68881's method ([68k engine](../../topics/engine-68k.md#fpu-the-68881-in-80-bit-softfloat)):

- **`tests/host/check_ppc_fpu`**, known answers written from the PowerPC architecture, not from kpx: `fmadd` with a
  product whose double rounding differs from the fused result; `fctiw` on ties under each RN; `stfs` inside and outside
  exponents 874–896; `frsp` under each RN; `fres`/`frsqrte` as kpx computes them; FPRF for every class; `fsel` on NaN;
  `fcmpu`/`fcmpo` into CR1 and FPCC; `mffs`/`mtfsf` round trips. Then a million random FP instructions through the
  handlers under every RN, the FPRs, FPSCR and CR1 hashed after each, the hash pinned after the last FP fix
  ([What the harness compares against](#what-the-harness-compares-against)).
- **The same stream in the PowerPC trace build**, before the Macintosh starts (today `FPU_SELFTEST` belongs to the
  68k's trace defines, `src/kernel/Makefile:449-473`). The digest must equal the host's, under QEMU and on the Pi.
  The known answers run there too: a random stream almost never reaches a binary128 double rounding, so the `fmadd`
  known answers (one per path, Phase 0), not the digest, are the fix's test; a digest that differs only under RN ≠ 0
  points first at newlib's `fesetround` ([Risks](#risks)).
- The translator's FP forms run the same stream (fuzz family `fp`) against the pinned digest.

### OkapiaBench as the verdict

A translated run is accepted when every check equals the interpreted PowerPC's on the same host and System: `cpu_`
with `codegen`, CoreMark, the 19 Embench programs, the integer `app_` tests, every `tb_` test, `qd_`/`cqd_` at the
same depth, and `fp_`, `app_raytrace` and `app_jpeg_enc`, which agree only between PowerPC runs
([Benchmarks](../../contributing/benchmarks.md#okapiabench-2-on-the-macbook-pro-m4-both-engines-2026-11-27)). Limits:

- OkapiaBench's own sources are compiled `-ffp-contract=off` for the PowerPC (`tools/okapiabench/CMakeLists.txt:20-25`,
  `fp.c:10-13`); whether the C library's `sin`, `cos`, `atan`, `exp`, `log` and `sqrt` that `fp_` calls contain
  `fmadd` is not established. Fused operations are judged by `check_ppc_fpu` first.
- An interpreted run on a Pi takes an hour or more, and `-DONLY` names one test (`tools/okapiabench/bench.c:138-139`,
  `:155-156`): a family switch (`-DFAMILY=cpu_`) serves routine runs.
- **What the checks miss**: `hashWindow` reads every fourth row (`tools/okapiabench/bench.c:81`); `cpu_sieve`,
  `tb_memory`, `tb_traps` and `tb_events` check little (`cpu.c:17`, `toolbox.c:34`, `:59`, `:96`); flags nothing reads,
  rare forms and unannounced code writes change no result. A verdict build (`-DHASH_ALL_ROWS`: every row in
  `hashWindow`; `cpu_sieve`, `tb_memory`, `tb_traps` and `tb_events` hashing their full state) leaves OkapiaBench 2's
  default lines as they are and is compared only with another verdict build; the rest is the harness's.
- **What `run.py` trusts**: a test missing from one column, or (in `report`) a file without `END`, still reads "same
  work: yes"
  (the `complete` flag, `run.py:73`, is never read), and `--compare` compares times only. Before the first V2, a missing
  test reads `MISSING`, a file without `END` is refused, and `--compare` compares checks too.
- **The reference** is an interpreted run on the host that runs the translated columns, same System, ROM and depth,
  saved with `--save`; one Mac's times do not transfer to another. The OkapiaBench binary's hash is recorded beside
  every result, and a column whose translator did not start (an undeclared `jitppc` is dropped with a warning) is
  refused by `run.py` when the run's `okapia-desktop.log` (`src/hosts/desktop/okapia_host_desktop.cpp:127`; `okapia.log`
  is the Pi's) lacks the translator's start line, the first line
  `jit_ppc_okapia.cpp` logs, its text fixed in the skeleton's first commit.
- The clock is judged by ticks against microseconds, as `run.py`'s clock line does. The translator's lag must be no
  worse than the interpreter's on the same host and System: 3 to 7 % in the interpreted runs of 2026-11-27 on the
  MacBook Pro M4, to be measured again on the first host, not yet on the Pi; the 68k
  translator held 0.2 % ([68k engine](../../topics/engine-68k.md#the-translator-okapia_jit_arm641-experimental)).

### `run.py` for the PowerPC engine

Its boot mode starts a Basilisk II binary with fixed 68k preferences (`tools/okapiabench/run.py:172-176`), and the
PowerPC runs of 2026-11-27 were read with `report`. A desktop-Okapia mode:

- a card folder per configuration: `Okapia_Prefs` with `romppc`, `disk`, `extfs`, the `engine <volume> powerpc` line
  (`src/common/prefs_okapia.cpp:103`) and the configuration's lines; OkapiaBench copied in with `hcopy`, as now. Desktop
  Okapia takes a folder and refuses `--config` (`src/hosts/desktop/main_desktop.cpp:821`). The prepared universal
  volumes carry MacBench v1 in Startup Items, which would run in the same boot: the harness removes it with `hdel` on
  its copy;
- `build/desktop/okapia --headless --work-dir … --seconds …` ([Desktop](../../topics/desktop.md)), the result read
  from the shared folder at `END`. With a `-DSHUTDOWN` build, `run.py` then waits for the process to exit and refuses
  the run unless the exit code is 3; without one, it stops the process (`tools/okapiabench/run.py:183-196` kills it
  today). Each run works on its own copy;
- the same for a native SheepShaver once one is built.

`--repeat`, `--save`/`--compare` and the same-work column then serve every phase, switch and mode. A `-DSHUTDOWN`
build of OkapiaBench ends each run with Shut Down (today `okapiabench.c` has only `NO_RECAP`, `:346`); the process
exits with code 3, and every run exercises the shutdown path under translation.

### Test volumes and ROMs

Supplied by the owner, never in the repository. On an M3 (2026-11-28): a Power Macintosh 9500 ROM (Old World, 4 MB)
boots 7.6.1 headless; a New World `Mac OS ROM` 10.2.1 is untried; no 8.6 volume. OkapiaBench's PowerPC half needs
Retro68 built with the PowerPC (`scripts/build-okapiabench.sh:16-19`), so a machine without it takes the fat
`OkapiaBench.bin` from one that has it, through `OKAPIABENCH_BIN` (`tools/okapiabench/run.py:147`), its hash recorded:
on the M3, 2026-11-28, one built on the M4. V2, the end of Phase 2 and the desktop acceptance need 8.6 on the first
host: the owner copies the 8.6 volume of 2026-11-27 onto the first host and points `OKAPIA_PPC_IMAGE` at it before the
first V2, and until then a reading names 7.6.1 alone. Today
`qemu/sd-contents` holds `boot755.img` and `okapia.rom` only,
with `romppc: none on this test card` (`qemu/sd-contents/Okapia_Prefs:19-22`); `systems/prepared` has `sys761.img`
and `sys81.img`, no 8.6; the 8.6 of 2026-11-27 came from the QEMU card's French Systems and is not in the tree. Scripts
take the ROM and the volume from the environment (`OKAPIA_PPC_ROM`, `OKAPIA_PPC_IMAGE`). Matrix: the Old World TNT ROM
with 7.6.1 and 8.6; a New World ROM with 8.6 or 9.0.4, once booting one is recorded
([PowerPC engine](../../topics/engine-powerpc.md#status)); 7.5.5 on `boot755.img` if this engine boots it (not
established). The verdict is the screen, since this engine has no idle signal; the PowerPC boot signal
([Startup and shutdown](../../topics/startup-and-shutdown.md#status)) makes runs unattended, built in Phase 2b.

### Durability

`run-test.sh` cannot judge this engine today: it copies only `okapia.rom` (`scripts/run-test.sh:68`), its boot check
only warns and greps `Macintosh idle` (`:107-113`), which only the 68k side logs (`src/common/main_okapia.cpp:418`),
and its verdict rests on fsck and a logged boot volume (`:234-247`). It needs `romppc` and the `engine` line on the
throwaway card (through `OKAPIA_EXTRA_PREFS`, which writes a fresh preferences file in image mode, `:73-79`), a
PowerPC volume as argument, and the boot signal counted in the verdict ("A test must name what it judged",
[Testing](../../contributing/testing-and-debugging.md#pitfalls)). It runs with `jitppc true` and false.

fsck judges structure, not content: a mistranslated File Manager or driver writes wrong bytes into a sound structure,
the family of the fork's 68k lazy invalidation ([68k JIT](jit-68k.md#the-macemu-jit-backend-2026-08-03)). An `io_`
family in OkapiaBench, which today writes only its result file to the share (`tools/okapiabench/okapiabench.c:142-166`),
writes files of a fixed pattern through the File Manager onto the boot volume, reads them back and hashes them as the
check, and leaves them; after the run the host extracts them with `hcopy` and compares. The same family serves the
open `Disk` regression ([Benchmarks](../../contributing/benchmarks.md#status)). A clean Shut Down is judged by the log
line `Shut down cleanly, disk closed` (`src/common/sheepshaver/main_okapia.cpp:402`). The translator adds no
write-back cache between the guest and the card; a desktop SIGKILL is not a durability test
([Testing](../../contributing/testing-and-debugging.md#native-test-runs)).

### Restarts, the engine switch and Shut Down

Each a test with its verdict, driven through the QEMU monitor
([Testing](../../contributing/testing-and-debugging.md#driving-the-mac-through-the-qemu-monitor)), then by hand on the
Pi:

- **five in-place restarts** with the translator on, then OkapiaBench with the same checks; the harness has a vector
  that resets with translations live;
- **the engine switch**: 68k with `jit true` → Restart → a PowerPC volume with `jitppc true`, one arena, free heap
  logged at each step;
- **the preference toggled in the restart window**: the board must reset;
- **Shut Down reached from translated code**, judged by its log line. On the desktop, `exit()` with a translator
  running crashed once ([Desktop](../../topics/desktop.md#pitfalls)).

### The board's self-test

`JIT_PPC_SELFTEST`, in the PowerPC trace build beside an `EXECMEM_SELFTEST` (`src/kernel/Makefile:470-472`), runs a
few hundred of the harness's vectors before the Macintosh starts, interpreter against translator, and logs PASS or
FAIL: patched chained exits, a flush with re-emission at the same addresses, a small arena filling. QEMU runs
re-emitted code without any cache maintenance ([68k JIT](jit-68k.md#executable-memory-is-reachable)) and the desktop is
clang with `sys_icache_invalidate`, so only the Pi checks the maintenance after each emission and patched branch. The
68k translator ran on the Pi without such a test; this one is a regression check that costs one trace boot, its
compiled-in vectors kept small.

What exists (2026-11-28) is the smallest form of it, no harness vectors: `JitPpcSelfTest()` in
`jit_ppc_circle.cpp`, built with `OKAPIA_JIT_PPC_SELFTEST=1` or `OKAPIA_TRACE=1` and called by `kernel_ppc.cpp`
between `init_emul_ppc` and `emul_ppc`. Through `call_macos5`, so through the CPU the Macintosh will use and at the
first level, it runs code it writes halfway up Mac RAM (and puts back): a `bdnz` loop with a store and a load (fresh
emission, a chained exit patched, the fast memory path: 0x370), the same block after one of its words is rewritten
and invalidated (a marked block's entry rewritten: 0x410, not the stale 0x370), and `li r3`; `blr` rewritten twice
(re-emission in place over code already run). Each result comes out wrong, or never comes back, on a core whose
caches miss the maintenance, which QEMU never shows; the counters line must move and the heap stay put.

### Who catches what

- **QEMU's raspi3b** is a Cortex-A53, ARMv8.0 too: it should refuse newer encodings (a platform fact, not in the tree),
  but it runs code never published to the instruction cache and overstates exits
  ([68k engine](../../topics/engine-68k.md#pitfalls)): correctness only.
- **The first host** (Apple Silicon) needs the invalidation, but executes v8.1+ encodings the Pi faults on.
- **The Pi 4** judges both. The small-buffer run, re-emission over freed code, is made on the first host and on the Pi.

### Trace the guest first

The 68k lesson holds ([68k engine](../../topics/engine-68k.md#pitfalls)), with this engine's own confounders:
QuickDraw checks change with the System and ROM, dithering carries error from one call to the next
([Benchmarks](../../contributing/benchmarks.md#pitfalls)), and the interpreter's whole-cache flush hides unannounced
code writes (the never-flushing build settles that one). For interpreted runs on hosted builds (the kernel builds the
recorder out, Phase 0), kpx's flight recorder keeps PC, opcode,
r1 and r24 for the last 32,768 instructions (`ppc-cpu.cpp:152-178`, decode-cache path `:651-656`), every GPR, LR, CTR,
CR and XER at level 2, and `dump_log` writes them (`:193-237`), once Phase 0 initialises `logging` and gives it a
start and its dumps; FPRs and FPSCR are kept but printed only once Phase 0's patch adds them. For translated runs, a
ring of the last loop returns (PC, LR, CTR, r1, r24, exit kind), dumped at the stray
count's first jump or at an illegal-instruction report. A host fault (SIGSEGV, SIGBUS, SIGILL, SIGTRAP) leaves only
macOS's crash report today, the PowerPC side installing no handler (`src/common/sheepshaver/platform_bits_okapia.cpp`
only logs `sigsegv_install_handler`, `:230`). Phase 0's `sigaction` handler dumps the flight ring; while the translator
is
on, it also writes that ring of loop returns, the current block (PC, source words, AArch64 bytes, the host PC's
offset in the arena) and the pinned registers from the `ucontext`. Under the translator kpx's recorder holds only
what the interpreter loops ran (nested runs, declined blocks), since `record_step` is inserted at decode
(`ppc-cpu.cpp:651-656`, `:740-742`).

## Risks

- **Stray stores.** Translated loads and stores that skipped Okapia's routing would reach host memory, the arena
  included; this engine has no such failure today. The routing is kept and the stray count is an acceptance criterion.
- **Self-modifying code**: CFM loads code; code changed without an announcement runs stale under the translator as
  under the decode cache, and the epoch and compare guard against coarse invalidation, not unannounced writes
  ([68k engine](../../topics/engine-68k.md#pitfalls)). The ROM's DR emulator cannot be turned on (`jit68k && 0`,
  `SS/emul_op.cpp:298-299`); while it stays off, 68k code is data to the ROM's emulator — SuperMario points the cache
  flush at an `RTS` when an emulator runs (`reference/supermario/…/OS/TrapDispatcher/Dispatch.a:29-30`, `:671-675`) —
  and no coherence concern for a PowerPC translator.
- **Reentrancy**: `EMUL_OP` handlers and interrupts call back into PowerPC code (`execute_depth > 1`). The rule: never
  reset or reuse arena memory while a translated frame is live; the reset waits for depth 1. `macemu-jit` resets its
  write pointer at a flush with no depth check (`ppc-jit.cpp:3788-3799`).
- **Short blocks and indirect branches**: the ROM's emulator dispatches once per 68k instruction, and CFM's glue ends
  in `bctr` every few instructions. Without the return table and chaining the translator spends its time in dispatch —
  the `macemu-jit` figure.
- **The time base**: an inline `mftb` finer than the interpreter's would make the time base step back.
- **`spcflags` race**: the tick sets `TRIGGER` from an IRQ on Circle and from another thread on the desktop, and an
  unlocked clear that races it delays the interrupt to the next tick (`InterruptFlags` itself is locked,
  `src/common/sheepshaver/main_okapia.cpp:276-295`). The atomic fix is checked in the disassembly: an inline
  `LDXR`/`STXR` loop, not an outline-atomics call.
- **FPCR under interrupts**: with the guest's RN in FPCR, IRQ handlers' float code runs under it; the tick path's float
  use is checked. Whether newlib's `fesetround` writes FPCR on AArch64 is checked before relying on kpx's handlers to
  set it.
- **Two translators in one session**: after a 68k → PowerPC switch the 68k translator's tables stay claimed, about
  29 MB with its arena (`0012:774-783`, `:944-950`, `:2702-2703`); the worst case is proved on a 1 GB Pi 4 with 256 MB
  of Mac RAM, the free-heap line recorded.
- **QEMU lies**: it runs unpublished code and overstates exits; speed is read on the first host and the Pi.

## Open questions

- How Mac OS 8.6's time divides between native code, the ROM's 68k emulator, SheepShaver's opcodes and nested runs.
- How a handler of the ROM's emulator reaches the next dispatch entry, and whether `KernelData+0x1074` equals
  `LA_DispatchTable`; which 68k the emulator emulates.
- How often PowerPC Mac OS flushes code and over what ranges; whether `MakeDataExecutable` reaches the native op.
- How hot Low Memory and Kernel Data are under the 68k emulator.
- Whether the decode cache, or the translator, can serve `execute_depth > 1` safely.
- Whether desktop clang fuses `mathlib_fmadd`'s expression; whether newlib's `fesetround` writes FPCR.
- Whether a lost `TRIGGER` matters, and why SheepShaver's ticks lag its microseconds by 3 to 7 %.
- Whether translations in the ROM area are checked or kept.
- Whether a native upstream SheepShaver builds on arm64 macOS.
- What Emu68's PowerPC translator serves (an Amiga PowerPC card, it seems) and what it took from its 68k side.
- Whether the DR emulator announces its generated code, and what enabling it costs.
- Whether the PowerPC engine boots 7.5.5.
- Which application has both a vector and a scalar path and runs here, to time with each model; what writes Gestalt
  `ppcf` on a real G4 under 8.6 (7.6.1 and 8.6 answer none here, whatever the PVR), and whether Okapia should.

## References

- `kpx_cpu/src/cpu/ppc/` — `ppc-cpu.{hpp,cpp}`, `ppc-config.hpp`, `ppc-decode.cpp`, `ppc-execute.{hpp,cpp}`,
  `ppc-operations.hpp`, `ppc-operands.hpp`, `ppc-registers.hpp`, `ppc-blockinfo.hpp`, `ppc-translate.cpp` (the dyngen
  translator, 1,618 lines); `kpx_cpu/src/cpu/vm.hpp`, `block-cache.hpp`, `spcflags.hpp`;
  `kpx_cpu/include/block-alloc.hpp`,
  `nvmemfun.hpp`; `kpx_cpu/src/mathlib/mathlib.hpp`; `kpx_cpu/src/test/test-powerpc.cpp`
- `kpx_cpu/sheepshaver_glue.cpp`; `SS/rom_patches.cpp`, `SS/emul_op.cpp`, `SS/prefs_items.cpp`, `SS/Unix/sysdeps.h`
- `external/macemu-jit/SheepShaver/src/kpx_cpu/src/cpu/jit/aarch64/`, `external/macemu-jit/SheepShaver/jit-test/run.sh`
- `patches/macemu/0001`, `0004`, `0012`; `src/hosts/circle/execmem_circle.cpp`, `jit_arm64_circle.cpp`,
  `jit_circle.cpp`; `src/common/sheepshaver/cpu_ticks_okapia.cpp`, `platform_bits_okapia.cpp`, `main_okapia.cpp`,
  `mac_layout.cpp`; `src/common/okapia_menu.cpp`; `src/kernel/Makefile`; `src/hosts/desktop/Makefile`
- `BasiliskII/jit-test/` on the clone's `jit-aarch64` branch; `tools/okapiabench/run.py`; `scripts/run-test.sh`
- `reference/emu68/src/PPC_*.cpp`, `reference/dolphin/Source/Core/Core/PowerPC/JitArm64/`,
  `reference/pearpc/src/cpu/cpu_jitc_aarch64/`, `reference/cemu/src/Cafe/HW/Espresso/Recompiler/`,
  `reference/dingusppc/`
- [68k JIT](jit-68k.md), [Emu68](emu68.md), [PowerPC engine](../../topics/engine-powerpc.md),
  [68k engine](../../topics/engine-68k.md), [Startup and shutdown](../../topics/startup-and-shutdown.md),
  [Architecture](../../project/architecture.md), [Decisions](../../project/decisions.md),
  [Benchmarks](../../contributing/benchmarks.md), [Testing and debugging](../../contributing/testing-and-debugging.md)
