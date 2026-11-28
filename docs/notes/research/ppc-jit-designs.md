# PowerPC JIT designs, read for the skeleton

> Reading study of 2026-11-28, Phase 1 of the [PowerPC JIT](jit-ppc.md#phase-1--readings). Question: for each of the
> skeleton's decisions ([Phase 2](jit-ppc.md#phase-2--the-skeleton-in-its-final-shape)), what do the PowerPC → AArch64
> translators that exist do, and what should Okapia take, adapt or refuse? Sources, cloned in `reference/` and read,
> **not built, not run, not measured**: Emu68 `61a61f7` (2026-11-10), PearPC `2e27a1f` (2026-07-27), Dolphin `44a1e00`
> (2026-11-25), Cemu `2f49c07` (2026-11-20); in tree, kpx's dyngen translator and our 68k translator
> (`patches/macemu/0012`, "0012" below). A cost in instructions is counted from the code; a cost in cycles is a
> hypothesis, said so.
>
> Paths: `emu68/` is `reference/emu68/`; `jitc/` is `reference/pearpc/src/cpu/cpu_jitc_aarch64/` and `pearpc/` is
> `reference/pearpc/`; `JitArm64/` is `reference/dolphin/Source/Core/Core/PowerPC/JitArm64/` and `dolphin/` is
> `reference/dolphin/Source/Core/`; `cemu/` is `reference/cemu/src/Cafe/HW/Espresso/Recompiler/`; `kpx/` is
> `external/macemu/SheepShaver/src/kpx_cpu/src/cpu/`.

## Verdict

1. **Nothing read changes the skeleton's five decisions; two readings sharpen them.** Of the four translators, only
   Emu68 keeps guest registers in host registers across blocks; PearPC keeps them in memory around every instruction,
   Dolphin and Cemu flush at every block or function exit. Only PearPC holds a CR field lazily in NZCV, and it is the
   one shape that fits our "one lazy field" rule. Nobody chains blocks the way 0012 does except Dolphin, whose links
   read the budget from NZCV, which our lazy field forbids.
2. **PearPC's code cannot be borrowed: every file is GPL-2.0-only**, not "or later" (`jitc/jitc.h:8-10`,
   `pearpc/src/cpu/ppc_liveness.h:9-11`, `pearpc/COPYING`; no file of `src/cpu/` says "any later version"). GPL-2.0-only
   code cannot enter a GPL-3.0-or-later work. [PowerPC JIT](jit-ppc.md#what-exists) and its decisions of 2026-11-28
   say GPL-2.0-or-later: they are wrong on this point. PearPC stays a source of ideas.
3. **Emu68's PowerPC side is the closest design and has one unsafe shortcut**: an unconditional `blr` whose return
   address is on its compile-time return stack is translated by continuing at the predicted address, with no
   comparison against LR at run time (`emu68/src/PPC_Translator.cpp:771-803`). A callee that changes LR runs the wrong
   code. Its 68k side compares ([Emu68](emu68.md#2-a-block-is-a-trace-along-the-predicted-path)); we would too.
4. **The code worth reusing is small**: our own emitter (0012's, GPL-2.0-or-later) extended with a logical-immediate
   encoder, for which Emu68's `A64.h` (MPL-2.0) takes exactly the (width, rotation) pair a PowerPC mask gives; kpx's own
   decoder; Dolphin's FPRF routine for Phase 4. Dolphin's emitter and Cemu's allocator are too entangled to lift.

## 1. Which guest registers live in host registers, and when they are stored

| Reference | What it does | Evidence |
|---|---|---|
| Emu68 | Two tiers. r0–r13, LR, CTR and PC are fixed in `x13`–`x17`, `x19`–`x29` and `w18` for good; r14–r31, CR and XER live in lanes of `v22`–`v26` and are cached per block in free X registers, LRU, written back to their lane (one `INS`, no memory) at every exit and exception. The context is loaded from memory only when the loop misses | `emu68/include/PPC.h:100-114`, `:402-407`; `emu68/src/PPC_TranslatorContext.cpp:426-497`, `:587-633`, `:21-26`; `emu68/src/PPC_ExecutionLoop.cpp:52-64`, `:345-355` |
| PearPC | Memory-resident in practice: `addi` loads `rA` from the state block (`x20`) and stores `rD` at once; a register cache exists (`NativeRegType`, LRU) but `clobberAll` drops every mapping without a store at each block end, branch and load | `jitc/ppc_alu.cc:174-199`, `:831-842`; `jitc/jitc.h:177-243`; `jitc/jitc.cc:1232-1243`, `:902`; `jitc/ppc_mmu.cc:2184-2195` |
| Dolphin | Per-block cache, callee-saved registers first; analysis discards registers dead after an instruction; full flush at every exit and around every interpreter fallback; `PPC_REG` is `x29`, `MEM_REG` `x28` | `JitArm64/JitArm64_RegCache.cpp:441-479`; `JitArm64/Jit.cpp:1427-1432`, `:262-266`; `JitArm64/JitArm64_Branch.cpp:145-146`, `:381-382`; `JitArm64/JitArm64_RegCache.h:22-26` |
| Cemu | A whole function in one translation; linear-scan allocation over liveness ranges extended out of loops; names loaded from and stored to the state block at range edges; skips `x18` | `cemu/IML/IMLRegisterAllocator.cpp:1712-1756`, `:1956`; `cemu/BackendAArch64/BackendAArch64.cpp:393-531`; `cemu/PPCRecompiler.cpp:330-342` |
| dyngen | Every operand through T0/T1, loaded and stored per instruction | `kpx/ppc/ppc-translate.cpp:438-506` |

- Emu68's tier 2 in V lanes is a bare-metal choice: it also takes `x18` and `x29` (`emu68/include/PPC.h:100-114`,
  `emu68/src/PPC_Translator.cpp:38`), which macOS reserves or wants as the frame pointer.
- Dolphin's and Cemu's caches allocate at translation time (`std::vector` of host registers,
  `JitArm64/JitArm64_RegCache.cpp:478-479`; `std::unordered_map` and Boost containers,
  `cemu/IML/IMLRegisterAllocator.cpp:13-48`).

**For Okapia**: keep the plan ([Registers](jit-ppc.md#registers)): a profile-chosen subset pinned across blocks,
the rest in `regs`, stored only at the exit to the loop and around handlers. Take from Emu68 the two-tier shape, but
with tier 2 in `regs` (L1 memory) rather than V lanes: V registers are wanted for FPRs in Phase 4, and nothing read shows
a lane move cheaper than an L1 load on an A72 (hypothesis, unmeasured). Reserve the temporaries in the first map so
that a per-block LRU cache of unpinned registers (Emu68's tier 2, Dolphin's cache) can come later without changing
the conventions. Refuse `x18`/`x29` as guest registers, and Cemu's allocator (translation-time allocation, 2,200
lines, a function-level IR we do not have).

## 2. CR and XER, and flag liveness

| Reference | CR | XER | Liveness |
|---|---|---|---|
| Emu68 | Packed, eager: `cmp` then three `MOV`s, two `CSEL`s and a `BFI` into the field; `bc` is `TBZ`/`TBNZ` on bit 31−BI; the CTR decrement is `SUBS` (`emu68/src/PPC_Translator.cpp:59-100`, `:381-383`, `:426-432`; `emu68/src/PPC_Arithmetic.cpp:1203-1228`) | SO not propagated into CR by default (`PPC_SO_PROPAGATION 0`, `emu68/include/config.h:32-33`); CA by `ADDS` and a `CSEL` into the XER register (`emu68/src/PPC_Arithmetic.cpp:1090-1097`) | none |
| PearPC | One field lazy in NZCV, its kind (signed, unsigned) kept with it; record forms are `CMP wD, #0`; materialised by `CSET`, `CSINC`, `LSLV`, SO added from XER, `BFI`, with a `LDR`/`STR` of CR (`jitc/jitc.h:223-225`; `jitc/ppc_alu.cc:141-155`, `:161-166`); a `bc` right after consumes the flags (`:380-399`) | CA lazy in the host's C is a TODO: `clobberCarry` drops it without a store (`jitc/jitc.cc:1212-1230`) | backward pass per block (`pearpc/src/cpu/ppc_liveness.h:54-79`) and a page CFG solved to a fixed point, used by `bc` to skip materialising on a path where the field is dead (`jitc/ppc_alu.cc:411-427`). The header says the solver is wrong on Mac OS X (`ppc_liveness.h:83-86`); the project's doc says fixed (`pearpc/doc/ABSTRACT_SEMANTICS.md:576-588`) |
| Dolphin | Eight 64-bit fields: EQ iff the low word is 0, GT iff positive, LT bit 62, SO bit 59 (`dolphin/Core/PowerPC/ConditionRegister.h:23-56`); `cmp` is `SXTW`+`SUB` into the field, no flags (`JitArm64/JitArm64_Integer.cpp:546-600`); `bc` is `CBZ`, `TBNZ` or `CMP` (`JitArm64/JitArm64_SystemRegisters.cpp:164-179`); fields are register-cached like GPRs | CA lazy in the host's C, with constant states, flushed by `CSET`+`STRB` (`JitArm64/JitArm64_Integer.cpp:129-149`); carry merge enabled (`JitArm64/Jit.cpp:111-113`) | analyzer marks CR fields and GPRs discardable (`dolphin/Core/PowerPC/PPCAnalyst.h:47-74`; `JitArm64/Jit.cpp:1427-1432`) |
| Cemu | One bool register per CR bit, up to three compare-sets per `cmp`, unused ones removed by dead-code elimination (`cemu/IML/IMLInstruction.h:257-261`; `cemu/PPCRecompilerImlGen.cpp:540-545`; `cemu/IML/IMLOptimizer.cpp:570-620`); the fusion into a flag branch exists for x86 only (`:623`, `:709`) | CA, SO as byte names (`cemu/BackendAArch64/BackendAArch64.cpp:415-419`) | per segment, in the optimizer |
| dyngen | `gen_compare_T0_T1(crf)` per compare (`kpx/ppc/ppc-translate.cpp:607-628`) | in memory | none |

**For Okapia**: keep the plan ([Condition register and XER](jit-ppc.md#condition-register-and-xer)): packed `wCR`
in kpx's layout, one lazy field in NZCV with its kind, materialised at every exit. PearPC is the evidence that the
shape works on Mac OS workloads, and its materialisation without a branch (`CSET`/`CSINC`/`LSLV`/`BFI`) is the
sequence to write, fresh, since its code is GPL-2.0-only; with `wCR` in a register ours drops its `LDR`/`STR`.

- Refuse Emu68's eager compare (seven instructions per `cmp`, `TBZ` stays available to us once materialised) and its
  missing SO: `record_cr0` copies SO (`kpx/ppc/ppc-cpu.hpp:121-124`) and the harness compares CR whole.
- Refuse Dolphin's 64-bit fields: cheap compares, but a host register per live field out of a 28-register budget,
  and `mfcr`/`mtcrf` become eight-field gathers.
- Refuse Cemu's per-bit form: it needs an IR and its dead-code pass to be cheap.
- Liveness: PearPC's per-block backward pass is twenty lines of idea (`ppc_liveness.h:54-79`), cheap on blocks of at
  most 64 instructions, and would let a lazy field dead before the exit skip materialisation. Not in the skeleton: it
  needs a per-form effect table (PearPC's `InsnEffect`, `pearpc/src/cpu/ppc_liveness_sem.h:38-50`) that kpx's
  `instr_info` does not have, and the plan already waits for the exit counters. A page-level solver, which its own
  authors flag as wrong once, is refused.
- CA as 0/1 in a host register stays: Dolphin can keep CA in C because its CR never uses NZCV; ours does.

## 3. Loads and stores

| Reference | Path to guest memory | Instructions on the fast path |
|---|---|---|
| Emu68 | Guest address is host address, host big-endian: `LDR wD, [rA, #d]`; byte-reversed forms add `REV` (`emu68/src/PPC_LoadStore.cpp:1056-1096`, `:1195-1215`) | 1 |
| PearPC | `clobberAll`, then `BL` to an assembly stub: software TLB (compare tag, load host page), `LDR`, `REV`, `RET`; page-crossing and misses to C (`jitc/ppc_mmu.cc:2184-2195`; `jitc/jitc_mmu.S:239-256`) | 15 in the stub, 2 for the call (`LDR` + `BLR`), plus the address and the spills; the stub's `CMP` destroys NZCV |
| Dolphin, fastmem | `LDR [MEM_REG, addr]` + byte swap; a host fault rewrites the site into a branch to a far-code slow path (`JitArm64/JitArm64_BackPatch.cpp:150-170`, `:333-367`) | 2, a 4 GB reservation and a fault handler |
| Dolphin, no fastmem | Table of host pointers per 128 KB: `LSR`, `LDR` table, `CBNZ`, `AND`, access (`JitArm64/JitArm64_BackPatch.cpp:78-93`; `dolphin/Core/PowerPC/MMU.h:68-69`) | 5 + swap, one extra load |
| Cemu | `ADD`, `LDR [MEM_BASE, w, UXTW]`, `REV`; no check; halfwords `LDRH`, `REV`, `LSR`/`ASR` (`cemu/BackendAArch64/BackendAArch64.cpp:1022-1060`) | 3 |
| kpx (ours) | Zero page, two Kernel Data windows, stray page, else `VMBaseDiff + a` (`kpx/vm.hpp:207-232`) | — |

- Emu68's and Cemu's path is not open to us: our guest address is not the host address
  (`VM_PORT_PLACES_GUEST`), and Circle is little-endian.
- Fastmem is not open on the board: Circle gives no fault-driven backpatch, and the zero page, Kernel Data and strays
  must be routed, not faulted.

**For Okapia**: keep the plan ([Loads and stores](jit-ppc.md#loads-and-stores)): a flag-free range check on the one
block (`ADD`, `SUB`, `SUB`, `TBZ`, `LDR [xBase, x1]`, `REV`, the `MOVZ` hoisted) and a cold stub for the zero page,
Kernel Data and strays. It costs one `TBZ` and two `SUB`s over Cemu's unchecked form, and needs no table load, unlike
Dolphin's non-fastmem table. Take Dolphin's out-of-line slow path layout (already the cold stub) and Cemu's
`UXTW`-indexed access. Keep Dolphin's table as the documented fallback if a fourth region ever needs to be inline.
Refuse fastmem on the board; on the desktop it would be a second memory path to test, for a gain the counters have not
asked for.

## 4. Blocks, chaining, indirect branches, budget

| Reference | Block | Direct transfers | `blr`/`bctr` | Budget and interrupts |
|---|---|---|---|---|
| Emu68 | Trace: `b` within 8191 bytes followed, `bc` predicted from the BO hint and the sign, the other side an exit stub (`emu68/src/PPC_Translator.cpp:238-302`, `:323-336`) | **No chaining**: every block returns to the loop, which tries the last PC, a 4-way LRU, then a hash keyed with the epoch (`emu68/src/PPC_ExecutionLoop.cpp:232-360`) | Compile-time return stack; `blr` continued at the predicted address **without a run-time check** (`emu68/src/PPC_Translator.cpp:771-803`) | Pending-interrupt word tested by the loop after each block (`:246`); length bounded by instruction depth and loop count (`PPC_Translator.cpp:1529-1534`) |
| PearPC | A 4 KB page translated in one pass; translation continues through block ends (`jitc/jitc.cc:858-934`) | None: `b` calls `ppc_new_pc_asm`, which checks exceptions, translates EA to PA and calls `jitcNewPC` in C; same-page targets get a table lookup (`jitc/ppc_alu.cc:283-310`; `jitc/jitc_tools.S:104-139`, `:174-225`) | Through the same stub; complex forms through the interpreter (`jitc/ppc_alu.cc:632-697`) | `exception_pending` tested at every transfer (`jitc/jitc_tools.S:254-263`) |
| Dolphin | Branch following and conditional continue (`JitArm64/Jit.cpp:111-113`) | Three-instruction link patched to `B.GT dest`, the flags those of the downcount `SUBS` (`JitArm64/JitArm64Cache.cpp:22-82`; `JitArm64/Jit.cpp:368-373`, `:514-591`) | `bl` pushes {host return, guest PC} on the host stack; `blr` pops, compares, `RET`s; on a miss resets SP (`JitArm64/Jit.cpp:528-547`, `:780-820`, `:375-382`). Dispatcher: a flat entry map of 64 GB of virtual space (`dolphin/Core/PowerPC/JitCommon/JitCache.h:121`; `JitArm64/JitAsm.cpp:97-153`) | Downcount in memory, `LDR`/`SUBS`/`STR` per exit |
| Cemu | A function, from a boundary tracker, translated once visited (`cemu/PPCRecompiler.cpp:57-110`) | Every exit out of the function: `LDR` from a table of one pointer per guest instruction over 256 MB, `BR` (`cemu/PPCRecompiler.h:4-6`, `:126-130`; `cemu/BackendAArch64/BackendAArch64.cpp:911-930`) | Same table | Cycle counter tested on loop back-edges only (`cemu/BackendAArch64/BackendAArch64.cpp:880-887`) |
| dyngen | Ends at every branch (`kpx/ppc/ppc-translate.cpp:176-183`) | Direct chaining only within a page or into ROM (`:59-68`); constant jumps followed (`:45`) | Through the loop | spcflags tested at every block entry (`kpx/ppc/ppc-dyngen.cpp:58-67`) |

**For Okapia**: keep 0012's shape ([Blocks and chaining](jit-ppc.md#blocks-and-chaining)): blocks of up to 64
instructions with `bc` as side exits, direct chaining patched on first resolve, the inline return/indirect table
(`0012:943-953`, `:1094-1113`), and a register budget spent with `SUB`+`CBZ`.

- Dolphin's link cannot be ours: `B.GT` on the downcount's flags would destroy the lazy CR field at every exit.
- Its host-stack return prediction shares the C stack with nested `execute()` under an `EMUL_OP`; 0012's table
  touches no stack.
- Emu68's absence of chaining is paid for by long traces; ours are bounded at 64 and chained instead.
- Following unconditional `b` and `bl`/`blr` pairs (Emu68, Dolphin) is a later gain, conditional on the exit
  counters. If taken, the return is checked as Emu68's 68k side and Dolphin do: a compare of LR with the predicted
  address and a side exit. Emu68's unchecked PowerPC form is refused.
- Refuse PearPC's per-transfer C call and Cemu's 512 MB pointer table (64 M entries of 8 bytes, against a 1 GB board).

## 5. Code invalidation

| Reference | `icbi` | `isync` | How blocks are found and unlinked |
|---|---|---|---|
| Emu68 | Empties the whole LRU and raises the epoch, inline (`emu68/src/PPC_SystemInstructions.cpp:700-755`) | `ISB` and end of block (`:685-698`) | A block of an older epoch is verified when next found: ROM always valid, else a fingerprint (first two words XOR) then CRC32 of its [low, high); on mismatch freed (`emu68/src/PPC_Translator.cpp:2078-2131`). No links to undo |
| PearPC | Destroys the whole 4 KB page's translation, block ended after it (`jitc/ppc_alu.cc:3354-3376`; `pearpc/doc/AARCH64_JIT_PORT.md:362`) | No-op (`jitc/ppc_alu.cc:4077-4081`) | Per-page arrays of 1,024 entry points (`jitc/jitc.h:159-176`) |
| Dolphin | Interpreter fallback, flagged end of block (`JitArm64/JitArm64_Tables.cpp:284`; `dolphin/Core/PowerPC/PPCTables.cpp:382`); invalidates the emulated I-cache set and the JIT's line (`dolphin/Core/PowerPC/PPCCache.cpp:388-414`) | Nothing (`JitArm64/JitArm64_Tables.cpp:146`) | A bit per 32 B says whether any block covers the line; overlapping blocks found through a range map, unlinked through a reverse link map, their entry overwritten with `BRK` since one may still be running (`dolphin/Core/PowerPC/JitCommon/JitCache.h:182-200`; `JitCommon/JitCache.cpp:278-380`; `JitArm64/JitArm64Cache.cpp:94-103`) |
| Cemu | Not in the recompiler; the OS loader and the code-generation HLE call `PPCRecompiler_invalidateRange` (`cemu/../Interpreter/PPCInterpreterOPC.cpp:313-320`) | — | Range list checked before a function goes live (`cemu/PPCRecompiler.cpp:372-400`) |
| kpx | `invalidate_cache_range`, rounded to pages when chaining, sets `SPCFLAG_JIT_EXEC_RETURN` (`kpx/ppc/ppc-cpu.cpp:865-879`) | — | `block_cache::clear_range` (`kpx/block-cache.hpp:122-160`) |

**For Okapia**: keep the plan ([Coherence](jit-ppc.md#coherence)): epoch and source compare, `code_bits` to keep
flushes over untranslated memory free, `icbi` and `isync` ending the block (all three references that translate them
agree on ending or invalidating at once). Emu68 is the evidence that the epoch design serves a PowerPC guest. Take its
fingerprint as a cheap first test before the byte compare, and its ROM shortcut once the ROM decision is written
(the ROM is writable here, unlike Emu68's). Dolphin's 32 B bit is our 64 B `code_bits`. Refuse eager destruction
through `std::map` and `std::unordered_set` (allocation while the guest runs) and page-wide destruction (a CFM load
into a page would lose its neighbours' translations).

## Reusable code

| Candidate | Licence (per file) | Verdict |
|---|---|---|
| 0012's emitter, `codegen_arm64.h` (UAE4ARM; `0012:115-623`) | GPL-2.0-or-later (`0012:129-132`) | **The base.** Already ours. Missing: a general logical-immediate encoder (it hand-encodes a few masks, `0012:407-416`) and the FP forms Phase 4 needs |
| Emu68 `include/A64.h`, 1,498 lines of `constexpr` encoders | MPL-2.0 (`emu68/include/A64.h:1-8`) | **Take the logical-immediate and bitfield encoders**, or the file: `and_immed(rd, rn, width, ror)` (`A64.h:371`) is what `rlwinm`'s MB/ME give directly, as Emu68's `rlwinm` uses it (`emu68/src/PPC_Arithmetic.cpp:479-491`). Its `INSN_TO_LE` assumes a big-endian build (`A64.h:137`) and must become the identity. MPL-2.0 §3.3 allows the combination; the file keeps its notice |
| Emu68 `updateFPCR`: RN → FPCR in six instructions (`emu68/src/PPC_FPU.cpp:64-80`) | MPL-2.0 | Take in Phase 4 |
| Dolphin `GenerateFPRF`: FPRF from a result without a branch per class (`JitArm64/JitAsm.cpp:464-510`) | GPL-2.0-or-later (SPDX line 2 of every file read) | Candidate for Phase 4, rewritten onto our emitter. Dolphin itself ships it off by default (`dolphin/Core/Config/MainSettings.cpp:238`); kpx computes FPRF (`kpx/ppc/ppc-execute.cpp:926-946`), so we must |
| Dolphin `Arm64Emitter` (5,919 lines) | GPL-2.0-or-later | Refused as a whole: `fmt`, `std::function`, Dolphin's `Common/` (`dolphin/Common/Arm64Emitter.h:6-19`). Its `LogicalImm` encoder is a second reference for ours |
| kpx's decoder (`instr_info`, `ppc-decode.cpp`) | GPL-2.0-or-later | **The decoder.** The handlers the translator calls are keyed by it; no other is imported |
| PearPC `aarch64asm.cc`, `ppc_liveness*.h`, the materialisation sequence | **GPL-2.0-only** (`jitc/jitc.h:8-10`) | Ideas only; no line copied |
| Cemu IML and its allocator | MPL-2.0 at the root (`reference/cemu/LICENSE.txt`); the files carry no notice | Refused: Boost, translation-time allocation, an IR we do not want. Borrowing a file would mean adding the MPL notice ourselves |
| Cemu `BackendAArch64` | MPL-2.0, root | Built on `xbyak_aarch64` (`cemu/BackendAArch64/BackendAArch64.cpp:5`), a dependency not cloned and not checked; refused |

## Open questions

- **Tier 2 of the register map**: memory or V lanes. Settled by a micro-benchmark on the A72 (an `LDR` against a
  `UMOV` from a lane, each followed by a dependent `ADD`) only if the profile shows unpinned registers hot.
- **Per-block liveness for the lazy field**: worth the effect table only if the exit counters show materialisations
  of fields overwritten before use. PearPC's per-block pass is the model; its page solver is not.
- **Static `bc` prediction**: Emu68 lays out the predicted side first from the BO hint
  (`emu68/src/PPC_Translator.cpp:334-336`); 0012 always falls through. Whether Mac OS 8.6's compiled code sets the
  hint is a count away.
- **0012 allocates while the guest runs**: its block map and exit sites are `std::unordered_map` and `std::vector`
  (`0012:969-970`, `:2700-2709`). The PowerPC translator claims its tables at start
  ([Tables and memory](jit-ppc.md#tables-and-memory)); whether 0012 should follow is its own question.
- **The licence rows of [PowerPC JIT](jit-ppc.md#what-exists) and its decisions** name PearPC GPL-2.0-or-later; they
  should be corrected to GPL-2.0-only, and Cemu's "per file" to "at the repository root".

## References

- Emu68 `61a61f7`: `include/PPC.h:24-114`, `:395-414`; `include/A64.h:1-8`, `:137`, `:371`; `include/config.h:32-65`;
  `src/PPC_Translator.cpp:38`, `:59-100`, `:238-336`, `:381-432`, `:771-803`, `:1529-1534`, `:1592-1660`,
  `:2078-2131`; `src/PPC_TranslatorContext.cpp:21-80`, `:426-497`, `:587-633`; `src/PPC_ExecutionLoop.cpp:52-64`,
  `:232-360`; `src/PPC_LoadStore.cpp:1056-1096`, `:1195-1215`; `src/PPC_Arithmetic.cpp:479-491`, `:1090-1097`,
  `:1203-1228`; `src/PPC_SystemInstructions.cpp:685-755`; `src/PPC_FPU.cpp:64-80`
- PearPC `2e27a1f`: `src/cpu/cpu_jitc_aarch64/jitc.h:1-60`, `:155-243`; `jitc.cc:858-934`, `:1187-1243`;
  `ppc_alu.cc:118-199`, `:283-310`, `:380-427`, `:632-697`, `:827-852`, `:3354-3376`, `:4077-4081`;
  `ppc_mmu.cc:2184-2195`; `jitc_mmu.S:239-256`; `jitc_tools.S:104-263`; `src/cpu/ppc_liveness.h:1-175`;
  `src/cpu/ppc_liveness_sem.h:24-60`; `doc/ABSTRACT_SEMANTICS.md:576-588`; `doc/AARCH64_JIT_PORT.md:74-80`, `:362`,
  `:438`; `COPYING`
- Dolphin `44a1e00`: `Core/PowerPC/JitArm64/Jit.cpp:111-113`, `:262-300`, `:368-382`, `:514-591`, `:616-682`,
  `:780-820`, `:1427-1432`; `JitArm64_RegCache.h:22-26`, `:71-82`; `JitArm64_RegCache.cpp:441-479`;
  `JitArm64_Branch.cpp:145-146`, `:381-382`; `JitArm64_Integer.cpp:129-149`, `:546-600`;
  `JitArm64_SystemRegisters.cpp:164-179`; `JitArm64_BackPatch.cpp:57-200`, `:333-367`; `JitArm64Cache.cpp:22-103`;
  `JitArm64Cache.h:32`; `JitAsm.cpp:58-153`, `:464-510`; `JitArm64_Tables.cpp:146`, `:284`;
  `Core/PowerPC/JitCommon/JitCache.h:121`, `:182-210`; `JitCommon/JitCache.cpp:278-380`;
  `Core/PowerPC/ConditionRegister.h:23-56`; `PPCAnalyst.h:47-74`, `:156-187`; `PPCTables.cpp:232`, `:382`;
  `PPCCache.cpp:388-414`; `MMU.h:68-69`; `Core/Config/MainSettings.cpp:238`; `Common/Arm64Emitter.h:1-19`
- Cemu `2f49c07`: `src/Cafe/HW/Espresso/Recompiler/PPCRecompiler.h:1-60`, `:126-130`; `PPCRecompiler.cpp:57-110`,
  `:330-400`; `PPCRecompilerImlGen.cpp:540-545`; `IML/IMLInstruction.h:181-261`; `IML/IMLOptimizer.cpp:570-720`;
  `IML/IMLRegisterAllocator.cpp:13-48`, `:1712-1756`; `BackendAArch64/BackendAArch64.cpp:5`, `:23-54`, `:393-531`,
  `:880-930`, `:1022-1060`; `Interpreter/PPCInterpreterOPC.cpp:313-320`; `LICENSE.txt`
- In tree: `kpx/ppc/ppc-translate.cpp:45`, `:59-68`, `:155-200`, `:438-506`, `:607-628`, `:1505-1560`;
  `kpx/ppc/ppc-dyngen.cpp:58-67`; `kpx/ppc/ppc-cpu.cpp:865-879`; `kpx/block-cache.hpp:122-160`; `kpx/vm.hpp:207-232`;
  `patches/macemu/0012` (lines above)
- [PowerPC JIT](jit-ppc.md), [Emu68](emu68.md), [68k JIT](jit-68k.md)
