# System 6 in 24-bit addressing

> Technical study, first written 2026-09-11, rewritten 2026-11-29 after a probe on the desktop. **Phases B and D
> are implemented** ([Plan](#plan)): a System 6 volume starts in 24-bit mode with no setting. The compacts are
> not. Goal: start System 6 with no new setting (choosing the volume is enough), and, as a
> bonus that costs little, the compact Macintoshes' systems (System 2.0 to 7.5.5 on an SE ROM).

## Where it stands

The probe (2026-11-29, [below](#the-probe-2026-11-29)) settled the questions the first version could only argue:

- **System 6.0.8 runs in 24-bit mode on a `$067C` ROM**, both on upstream's old `uae_cpu` in memory banks (to
  Special → Shut Down) and on **Okapia's own `uae_cpu_2021` with nothing more than a 24-bit mask** in its one
  translation function (Finder interactive). No earlier attempt with a 32-bit clean ROM is recorded.
- **The Quadra ROM `F1ACAD13` does it too, in colour**, and so does the IIci ROM. No second ROM is needed for
  System 6 on the 68030/68040 side. System 6 refuses a Quadra by its model number; Basilisk announces a IIci, and the
  IIci's ROM patches mostly land on the same code in this ROM ([why](#why-the-quadra-rom-runs-system-6)).
- **The SE ROM `B2E362A8` starts System 6.0.8 to a working Finder** on the old core, with upstream's code of 2017 and
  one build fix: the compact Macintoshes are within reach of a third engine.
- **The one blocker found was Basilisk's**: its boot globals force the 32-bit start mode, so the ROM installs
  `Swap32Only` and System 6's Finder, believing itself in 32-bit mode, says "Finder is older version" and goes no
  further. A 24-bit start with no MMU fixes it ([below](#the-finder-blocker-and-its-fix)).

## Proposed decision

```text
System 7, 8 (68k)        -> 68k engine, uae_cpu_2021, direct addressing, F1ACAD13 (today, untouched)
System 6                 -> the same engine and ROM, 24-bit: the high byte of every guest address ignored
Systems 2.0-6.0.x, B&W   -> optional third engine for the 68000: old uae_cpu in memory banks, SE or Classic ROM
PowerPC System           -> SheepShaver
```

- **24-bit for the 68030/68040 guest stays in the engine we have.** First as the probe did it, an `& 0x00FFFFFF` in
  `do_get_real_address()`; then, to pay nothing per access, as **host page aliases**: the 16 MB a 24-bit Mac can
  address, mapped 256 times across a 4 GB window, the host MMU doing what the IIci's 68030 did with `TC.IS = 8`. The
  translator keeps working, the 32-bit path compiles to the same code.
- **A third engine only for the 68000**, which `uae_cpu_2021` cannot run (its table is generated for the 68040
  only, `uae_cpu_2021/gencpu.c:2781`). The old `uae_cpu` already has the 68000, the banks and Basilisk's Classic patches.
- **ROM**: `F1ACAD13` for System 6, unless deeper testing finds faults from System 6's `PTCH $67C`
  ([ROM choice](#rom-choice)); then the IIci ROM `368CADFE`, which runs System 6 on `uae_cpu_2021` but fails there
  with System 7.0.1 in 32-bit. The SE ROM for the compacts.

## What 24-bit means

The 68020/68030 keeps 32-bit registers and pointers. In 24-bit mode only the low 24 bits decode, and System 6, its
applications, INITs and drivers keep flags in the high byte: the Memory Manager's master pointers carry lock (bit 31),
purgeable (30) and resource (29). The limit is **8 MB of RAM**; 16 MB is the whole logical space.

### How a real IIci does it

"32-bit clean" says that the ROM's own code keeps nothing in the high byte. It does not forbid 24-bit mode, and the
IIci ROM supports both:

- At start, InitMMU reads XPRAM `$8A`, whose bit 0 is the start mode, 0 for 24-bit (`MMPRAMloc`, `MMFlags` at `$1EFC`;
  `supermario/.../Internal/Asm/InternalOnlyEqu.a:183-200`). It always builds the 32-bit tables, and the 24-bit ones
  when that bit is clear (`OS/MMU/MMUTables.a:1846-1882`, `:2133-2155`).
- The 24-bit tables load TC `$80F84500`: enabled, 32 KB pages, **initial shift 8**, the 68030 ignoring the high
  byte (`MMUTables.a:295-308`). The 24-bit template (`MMUTables.a:680-689`):

  | Logical (24-bit) | Physical |
  |---|---|
  | `$000000-$7FFFFF` | RAM |
  | `$800000-$8FFFFF` | ROM, `$40800000` |
  | `$s00000-$sFFFFF` (s = 9 to E) | slot s, `$Fs000000` |
  | `$F00000-$FFFFFF` | I/O, `$50000000` |

  The IIci and IIsi (MDU decoder) carve the RBV video out of bank A (`Rbv24b`, `Rbv24e`, `MMUTables.a:2690-2772`).
- `_SwapMMUMode` changes mode on the fly: the 68030 version reloads TT0, TT1, CRP and TC (`OS/MMU/MMU.a:352-380`), the
  Mac II's HMMU version toggles VIA2 PB3 (`:467-500`). The Slot Manager swaps to 32-bit around every card access
  (`OS/SlotMgr/SlotMgr.a:3472-3520`) and builds `$FssXXXXX` pointers, valid in both modes since the high byte drops
  away in 24-bit (`SlotMgr.a:818-830`).
- The IIci ROM ships this code: `INITMMU $42FE`, `MMUCLEANUPFOR8MB $4B5E`, `TRANSLATE24TO32 $2F090`
  (`supermario/bin/MPW-3.2.3/ROM Maps/MacIIciROM.map:133-138`, `:1521`). The 1994 universal build is 32-bit only:
  without `Supports24Bit`, InitMMU forces 32-bit "until we make room for a 2 meg rom" (`MMUTables.a:2136-2143`).

### How Basilisk does it

Basilisk has no MMU. `patch_rom_32()` disables InitMMU (`rom_patches.cpp:1114-1154`); the boot globals say "No MMU"
and also force the 32-bit start mode (`emul_op.cpp:202-203`), so InitMMUGlobals installs `Swap32Only`, a
`_SwapMMUMode` that switches nothing (`MMU.a:175-204`, `:254-256`). What the addressing mode leaves is a fixed map
for the session:

- The old core's banks build it: 65,536 banks of 64 KB, each bank under `0x100` copied into all 256 high-byte aliases
  when `TwentyFourBitAddressing` is set (`uae_cpu/memory.cpp:625-638`), every 24-bit handler masking with `0xffffff`.
- `TwentyFourBitAddressing` comes from the ROM version alone: true for 64K, Plus, Classic and `$0178`, false for
  `$067C` (`main.cpp:74-98`).
- XPRAM `$8A` reads always return the 32-bit bits (`emul_op.cpp:134-135`: "32bit mode is always enabled"). This is
  why System 6's own alert, "System 6.0.8 does not work with 32-bit addressing" ([Storage](../../topics/storage.md)),
  offers a 24-bit button that never takes: the write goes in, every read says 32-bit.

## History

| When | Who | What | State |
|---|---|---|---|
| 1999-07 (V0.6) | Christian Bauer | 24-bit addressing, Plus/II memory maps, 68000/010, Classic/SE ROM patches, 512×342 1-bit video (`ChangeLog:291-322`) | in the tree |
| 2001-02 (V0.9) | Bauer, Gwenolé Beauchesne | real and direct addressing; 24-bit stays banks-only (`TECH:45-49`) | |
| 2002-07 | Nigel Pearson | Mac OS X port built direct: no 24-bit; "a 32-bit ROM probably never allows 24-bit" ([list](https://sourceforge.net/p/basilisk/mailman/message/2164783)) | |
| 2004-05 | Bauer | "Add support for System 6.0.x" in `TODO:7` | still listed |
| 2004-2005 | Nigel Pearson | a separate "classic" banks build for Mac OS X, dropped a year later; "Felix also got System 6.0.8 to work with SE/30 Roms" (`MacOSX/HowTo.html:76-77`) | gone |
| 2017-09/10 | Simon Frankau | the 24-bit frame buffer, aliased to 0 at `0xa0000000` (PR #131, `ec1a9418`); 6.0.8 boots from floppy on an SE ROM | in the tree |
| 2017-09/10 | Ricky Zhang | the emulated hard disk on 24-bit ROMs, installed from the `.Sound` driver's Open (PR #136, `ca11c258`); 1-bit frames on SDL (PR #137) | in the tree |
| 2020-07 | Ricky Zhang | SDL2 palette for 24-bit ROMs (PR #212, `e63c6b91`); frame buffer moved out of RAM to `$500000` and the SE ROM screen patch "ported from mini vMac" (PR #215, `342fbbce`) | lost |
| 2021-03-03 | kanjitalk755 | merge `6d3fbba4` keeps the fork's side of every file: the 2020 work is gone; the old core comes back on 2021-05-06 in its 2017 state (`5862662b`) | |
| 2021-03 | adespoton | "Port RickyZhang's 24-bit patches?" (kanjitalk755 #87), closed without a port | |
| 2021-11 | | "Does Basilisk support System 6.0.8 or older?" (cebix #250): only on a patched SE ROM | open |

The 2020 commits are still among `external/macemu`'s objects. `frame24_bank` (in `342fbbce`) is Zhang's own code;
**the SE ROM screen patch is derived from Mini vMac, GPL v2 only, and cannot enter a GPLv3 project**
([Licence](../../contributing/guide.md#licence)). No earlier attempt with a `$067C` ROM in 24-bit is recorded. Okapia's
own earlier attempts are not recorded beyond "my attempts have not succeeded" ([About](../../using/about.md)).

## Reference emulators

Every hardware-level emulator implements 24-bit as **a translation chosen by a hardware bit**:

- **Snow** (`~/github-repositories/snow`, MIT): the Mac II's AMU folds 24-bit addresses into the 32-bit map exactly as
  the template above (`core/src/mac/macii/bus.rs:649-668`), enabled while VIA2 PB3 is low (`:836-837`). The SE/30, IIx
  and IIcx get a real 68030 PMMU whose translation cache is sized by `TC.IS + TC.PS`
  (`core/src/cpu_m68k/pmmu/translate.rs:217-228`).
- **pom68k** (`reference/pom68k`): a software HMMU on the 68020 machines (`src/MacIIMemory.cpp:450-479`), the ROM's own
  PMMU tables on the 030s, walked by Moira honouring IS (`extern/moira/Moira/MoiraExecMMU_cpp.h:269-276`). It boots
  System 6 on the II, IIx, IIcx, SE/30 and the compacts, never on a `$067C` machine (`assets.lock:52-64`).
- **Mini vMac** and **Infinite Mac**, from their public documentation: Mini vMac emulates the compacts and a Mac II in
  24-bit mode; Infinite Mac builds Mini vMac per model (Plus, 128K, 512Ke, SE, II, IIx) beside Basilisk II,
  SheepShaver and Snow, and System 6 is Mini vMac's ([README](https://github.com/mihaip/infinite-mac)).

Basilisk sits apart: no MMU, a patched ROM, and a static map instead of a translation. For a 68030 guest that static
map is enough, because `_SwapMMUMode` switches nothing and the Slot Manager's pointers survive the mask; Basilisk's
video lives in pseudo-slot 0 at the end of the ROM (`slot_rom.cpp:449-450`), reachable at `$8xxxxx`.

## The probe (2026-11-29)

Two throwaway builds in the scratchpad, nothing in the repository or `external/`:

- **Old core, banks**: a copy of the kanjitalk755 clone, `configure` sending banks builds on AArch64 to `../uae_cpu`
  (`Unix/configure.ac:1693-1697`, `:1944-1946`), `--enable-addressing=banks --enable-fpe=uae`. Upstream's banks build
  no longer compiles on macOS: `main_unix.cpp:738` sets `ScratchMem` outside `USE_SCRATCHMEM_SUBTERFUGE`. 24-bit
  for `$067C`, behind an environment variable:
  - `TwentyFourBitAddressing` true (`main.cpp`);
  - `ROMBaseMac = 0x00800000`, the 24-bit ROM window: upstream's `0x40800000` lies above bank `0x100`, outside the
    aliases (`basilisk_glue.cpp:90-91`); RAM is then capped at 8 MB by `memory.cpp:590`;
  - `MacFrameBaseMac` a variable, `0x00E00000` (slot E's window) instead of `0xa0000000`, with a masking frame bank
    after Zhang's `frame24_bank`;
  - XPRAM `$8A` left alone in 24-bit mode.
- **Okapia's `uae_cpu_2021`**: a copy of the tree, desktop host, `do_get_real_address()` masking with
  `probe_addr_mask`, the same `main.cpp` and `emul_op.cpp` changes, the frame buffer at `RAMBaseHost + 0xE00000`.

8 MB, `modelid 5`, screens judged from the guest frame buffer (old core) or `--screenshot-at` (desktop):

| Run | Core | ROM | System | Result |
|---|---|---|---|---|
| P1 | old, banks 32-bit | IIci | 7.0.1 | Finder, "Macintosh IIci", menus work |
| P2 | old, banks 24-bit | IIci | 6.0.8, 6.0.7 | Finder (grey), "Finder is older version", events not consumed |
| P3 | old, banks 24-bit | Quadra `F1ACAD13` | 6.0.8 | the same, **in colour** (Color menu) |
| P4 | old, banks 24-bit | SE `B2E362A8` | 6.0.8 | **Finder 6.1.8, 512×342, 4 MB, menus work, no alert** |
| P5 | old, banks 24-bit | IIci | 7.0.1 | Finder, menus work |
| F1 | old, banks 24-bit, **fix** | IIci | 6.0.8 | **Finder 6.1.8, System 6.0.8, 8,192K; Special → Shut Down quits cleanly** |
| F2 | old, banks 24-bit, **fix** | Quadra | 6.0.8 | **the same, in colour** |
| D1 | `uae_cpu_2021`, direct | IIci | 7.0.1 | **"Finder: unimplemented trap"** (`cpu 3` and `cpu 4`) |
| D3 | `uae_cpu_2021`, direct | Quadra | 7.0.1 | Finder |
| M1 | `uae_cpu_2021`, masked | Quadra | 6.0.8 | Finder in colour, the same alert, its text not drawn |
| M2 | `uae_cpu_2021`, masked | Quadra | 7.0.1 | Finder |
| M6 | `uae_cpu_2021`, masked, **fix** | Quadra | 6.0.8 | **Finder in colour; Cmd-O opens "Macintosh HD"** |
| M7 | `uae_cpu_2021`, masked, **fix** | IIci | 6.0.8 | **the same, grey** |

The whole Basilisk path runs in 24-bit: RESET, boot globals, `FIX_MEMSIZE`, drivers, Sony, disk, video open,
`SetMode`, `GrayPage`, `SetEntries`, `SetGamma`, serial. The desktop's `--click` does not reach the Mac
(`main_desktop.cpp:237`), so its runs were driven with `--keys`.

### The Finder blocker and its fix

**What it was not**, each tried in turn:
- the input path: `MBState` (`$172`) followed the button, `SysEvtMask` was `$FFEF` as on the SE, and the event posted
  stayed in the queue (head = tail = `$6840`) while the SE's emptied;
- a hang: PC samples spread over Finder and ROM code on a stable stack;
- ExtFS, the image (6.0.7 from another installation did the same; on the SE the same 6.0.8 reports Finder 6.1.8 and
  System 6.0.8), the ROM (IIci and Quadra alike);
- System 6's `PTCH 1660`: skipped entirely, the alert stayed. It reinstalls no Time Manager, unlike `PTCH 630`,
  which Basilisk already neutralises (`rsrc_patches.cpp:167-192`).

**What it was.** A ring buffer of A-line traps, dumped at the first `_Alert`, showed the alert only 9,549 traps after
reset. Just before it, the Finder asks `_GetTrapAddress` for `_Unimplemented` and for `_SwapMMUMode`. The latter was
`$804B82`: `moveq #1,d0; rts`, Apple's `Swap32Only` ("always return 32 bit", `OS/MMU/MMU.a:254-256`). InitMMUGlobals
(`MMU.a:175-197`; IIci ROM `$4B0A`):
- sets `MMU32bit` (`$0CB2`) to `true32b`;
- then installs `Swap32Only` when `sgMMFlags` has `MMStartMode` (bit 0) set;
- otherwise picks a swap routine by `sgTypeMMU`, an `rts` for "No MMU".

`StartGlobals` is a `DECR` record anchored on `sgRamTable` (`Internal/Asm/BootEqu.a:49-61`): `sgTotalRAM` at −20,
`sgMMFlags` at −25, `sgTypeMMU` at −26. Basilisk's `PATCH_BOOT_GLOBS` writes `sgTypeMMU = 0` and then
`sgMMFlags |= 1`, commented "No MMU" (`emul_op.cpp:202-203`): it **forces the 32-bit start mode**. Harmless in a
32-bit-only emulator, it tells System 6 that the machine runs in 32-bit mode, which its Finder cannot do: "Finder is
older version" means this Finder is too old for that mode.

**The fix**, for 24-bit mode only:
1. `PATCH_BOOT_GLOBS` leaves `MMStartMode` alone, so the start mode follows XPRAM `$8A`.
2. `MMU32bit` starts at `false32b`: the immediate of InitMMUGlobals' `move.b #1,$0CB2` becomes 0.
3. "No MMU" gets a real swap routine: `Swap32Only`'s `moveq #1,d0` becomes `moveq #0,d0`, and the first entry of the
   swap table points to it. Callers asking for 32-bit get "you were in 24-bit" and stay there, which is what the
   static map can honour.

The code is found by pattern, as `patch_rom_32()` does:
- `btst #0,-25(a1); beq; lea Swap32Only(pc),a0`, then `move.w @swaps(pc,d0.w*2),d0` and `move.b #1,$0CB2`;
- found in the IIci ROM at `$4B12`, `$4B28`, `$4B40`, and in `F1ACAD13` at `$3E14`, `$3E34`, `$3E42`.

## ROM choice

| ROM | Checksum | System 6 | Notes |
|---|---|---|---|
| Quadra/Centris 610, 650, 800 | `F1ACAD13` | not supported by Apple (68040) | **probe: 6.0.8 to the Finder in colour**, the ROM Okapia already uses |
| IIci | `368CADFE` | 6.0.4-7.6.1 | the layout `PTCH $67C` targets; probe: 6.0.8 to the Finder; fails on `uae_cpu_2021` in 32-bit |
| IIfx | `4147DD77` | 6.0.5+ | IOPs and OSS; in SuperMario's "old CPU graveyard" (`OS/UniversalTables.a:7308-7791`) |
| IIsi, LC | `36B7FB6C`, `350EACF0` | 6.0.7+ | the LC's ROM sits at `$A00000` in 24-bit (`MMUTables.a:487`) |
| LC II | `35C28F5F` | 6.0.8L only | |
| II, IIx/IIcx/SE/30 | `9779D2C4`, `97221136` | all | `$0178`: refused by `CheckROM()`, no patcher (`rom_patches.cpp:831-843`, `:1670-1681`) |
| SE | `B2E362A8` | 2.0-7.5.5 | **probe: 6.0.8 to a working Finder**; Okapia already names it (`okapia_rom.cpp:127`) |
| Classic | `A49F9914` | 6.0.7-7.5.5 | same patcher as the SE (`patch_rom_classic`, version `$0276`), untested |
| Plus, 64K | `4D1EEEE1`, `28BA61CE` | | refused by `CheckROM()`, no patcher |

System 6 and earlier load a `PTCH` resource whose ID is the ROM version (`Patches/LoadPatches.a:10-14`; in 6.0.8,
`PTCH -1` reads the word at `ROMBase+8`), `$67C` for every 32-bit clean ROM, so the Quadra ROM gets the IIci's
patches. Their code calls fixed addresses of the "Aurora" ROM, shared by the IIci, IIfx, IIsi and LC maps
(`ROMGetAuxGuts EQU $19888`, `PatchIIciROM.a:1098`; `GETAUXCTL $19884` in each map), and gates some patches on the
ROM's sub-version byte (`:615-617`). `F1ACAD13` (sub-version `$23F2`) has no map.

### Why the Quadra ROM runs System 6

Read from 6.0.8's System file on 2026-11-29, its `PTCH` resources disassembled (offsets within each resource):

- **System 6 refuses newer machines itself.** `PTCH 0`, loaded on every Macintosh, stops a Color QuickDraw machine
  whose `BoxFlag` (`$CB3`) is above 13, the LC, with `_SysError 102`, `dsOldSystem`, "System is too old for this
  ROM" (`PTCH 0` `$6A-$7C`; `Interfaces/AIncludes/SysErr.a:772`). A real Quadra, 14 and up, stops there. Checked on
  the screen, Quadra ROM, 6.0.8 in 24-bit on the desktop: `modelid 14` stops on "This startup disk will not work on
  this Macintosh model", which adds that System 6.0.8 does not work on this model; `modelid 13` reaches the Finder
  in colour.
- **Okapia passes because the model is announced, not read.** `modelid` goes into the ROM's `productKind`
  (`rom_patches.cpp:1036`), from which the ROM sets `BoxFlag`; `modelidauto` gives 5, the IIci, below System 8
  (`src/kernel/kernel.cpp:219`). System 6 believes it runs on a IIci. **System 6 needs `modelid` 13 or below.**
- **`PTCH 1660`'s ROM addresses mostly land right.** At load it adds `ROMBase` to 369 ROM offsets (table at
  `$4CFA`, loop at `$405A`), 311 of them `jsr` or `jmp` targets. `F1ACAD13` keeps the IIci's code where it was in
  its first 256 KB: 73, 92, 99.7 and 99.8 % of long words equal per 64 KB, 5 to 54 % above `$40000`. Of the 334
  call, jump and address targets, 321 hold the same 12 bytes in both ROMs.
- **The other 13 are guarded by the patches themselves**, as Apple wrote them for a `PTCH` shared by several ROMs:
  - the SANE patch installs only for `BoxFlag` 12 or 13, and only when `Pack4` still points at ROM+`$73940`
    (`$4440-$4478`);
  - the interrupt patches install only when the level-1 and level-4 vectors (`$64`, `$70`) hold ROM+`$9B50` and
    ROM+`$9B10` (`$4B4C`, `$4C30`);
  - the come-from patches act only when called from ROM+`$6B542` or `$6B550` (`$35C2`).

  On another ROM they stay out or never fire.
- **One is not proven harmless.** A routine installed in `$1F4C` with no check of its own (`$4BB2`) calls
  ROM+`$E5A2` (`$3720`), and the IIci's code from there sits at `$87944` in `F1ACAD13`. Nothing has reached it so far
  (Finder, OkapiaBench). It is the one reason to keep the IIci as the fallback.

## Mechanisms compared

| | Cost per access | Engines | Translator | 68000 | Work |
|---|---|---|---|---|---|
| Old `uae_cpu`, banks | indirect call | third | none (banks disables it, `configure.ac:1505-1509`) | yes | FPU, seams, video |
| `uae_cpu_2021`, mask in `do_get_real_address` | one `and` | third, or a load everywhere | an `and` before each access | no | minimal |
| `uae_cpu_2021`, host page aliases | none | the same | unchanged | no | host MMU on each host |
| banks ported to `uae_cpu_2021` | indirect call | third | none | no | most |

**Host page aliases, on a Pi.** Circle's AArch64 tables use a 64 KB granule: one level-2 table with up to 256
entries of 512 MB, each pointing to a level-3 table of 8,192 pages (`lib/translationtable64.cpp:40-90`,
`include/circle/armv8mmu.h:31`, `:81`, `:124`). One level-3 table holds 32 copies of the 16 MB pattern:
- RAM;
- ROM;
- the frame buffer at `$E00000`;
- a scratch page for every hole, so a stray access lands in harmless memory.

Eight level-2 entries pointing to that one table make the 4 GB window: 64 KB of tables. `MEMBaseDiff` points at the
window. Free virtual space:
- Pi 4: above 4 GB, up to 64 GB (`T0SZ`);
- Pi 5: 8 to 64 GB, outside the I/O ranges (`memorymap64.h:116-126`);
- Pi 3 and QEMU's raspi3: `T0SZ` is 4 GB in all (`lib/memory64.cpp:206-214`), so the engine must widen it before
  mapping.

On macOS, a shared memory object mapped 256 times at 16 MB strides, inside the 4 GB that `board_desktop.cpp:129-195`
already reserves beside `MEMBaseDiff`. Since Basilisk never installs `_SwapMMUMode`, one window serves the whole
session.

**Why not the mask for good:** compiled in, it needs a second build of the core; as a variable, it puts a load and an
`and` in every 32-bit access too. It stays the way to measure and to validate behaviour, since its semantics are the
aliases' exactly.

## The Basilisk recipe

Whatever the mechanism, a `$067C` ROM in 24-bit mode needs:

1. `TwentyFourBitAddressing` decided by Okapia from the selected System, before `Init680x0()`, constant for the session.
2. XPRAM `$8A` not forced to 32-bit on read in that mode (`emul_op.cpp:134-135`).
3. 8 MB of RAM at most, the ROM at `$800000` (the direct layout puts it there already when `ramsize` is 8 MB,
   `main_okapia.cpp:157`), its `$408xxxxx` aliases included.
4. The frame buffer below 16 MB: slot E's window, `$E00000`, 1 MB; modes filtered on `bytes_per_row × height`
   (640×480×8 and ×16, 800×600×8 and ×16, 1024×768×8, 1152×870×8 fit; 640×480×32 does not).
5. InitMMU left disabled, and the 24-bit start with no MMU of [the fix](#the-finder-blocker-and-its-fix):
   `MMStartMode` not forced, `MMU32bit` starting `false32b`, a swap routine that stays in 24-bit.
6. Gestalt `cpu 3` for System 6, though `uae_cpu_2021` runs the 68040 table whatever the setting.

## The compact Macintoshes

What made Basilisk's "Mac Classic (MacOS 0.x thru 7.5)" (`README:32-34`) work:
- the old core's 68000 (`uae_cpu/newcpu.cpp:209-225`);
- the banks with the compact map, RAM ≤ 4 MB, ROM at `$400000` (`uae_cpu/basilisk_glue.cpp:79-96`);
- `patch_rom_classic`'s fixed offsets in the `$0276` ROM: debugger, checksum, IWM, chime, ADB, RAM test, SCSI scan,
  Sony, disk and serial drivers, Time Manager, VBL (`rom_patches.cpp:849-1013`);
- the 1-bit 512×342 screen read from the top of RAM (`fram24_bank`, 2017);
- the hard disk installed from `.Sound`'s Open (2017);
- `PTCH 630` stopped from replacing the Time Manager (`rsrc_patches.cpp:167-192`).

What a third engine gets for free: SE and Classic ROMs, System 2.0 to 7.5.5 by the ROM's own range, black and white,
4 MB. What it does not:
- the Plus and 64K ROMs (refused, no patcher);
- sound (`TODO:16`);
- Ethernet;
- screens larger than 512×342 without the Mini vMac-derived patch, to be redone from Apple's documentation if wanted;
- the mouse handler issue `TODO:15` lists, not seen in the probe.

## Detecting System 6

Done on 2026-11-29. The inventory missed System 6 because it required type `zsys` and System 6 says `ZSYS`. The
6.0.8 System Folder holds four `ZSYS/MACS` files (Backgrounder, MultiFinder, Scrapbook File, System), and
MultiFinder's `vers` says 6.0.8 too, so the System file is now, in the blessed folder, creator `MACS`, type exactly
`zsys` or `ZSYS`, and **`boot` resources** in its resource fork (`OpenSystemFile()`, `hfs_volume_okapia.cpp`); then
`vers`. Every System on hand from 6.0.8 to 8.1 has `boot` in its System file and in no other. Otherwise unreadable —
never System 6 from a name.

- `HfsSystemWants24Bit()` (`hfs_volume_okapia.h`, inline so the PowerPC half needs no rename): major below 7. No
  new flavour: System 6 is 68k, and 24-bit is a property of its own.
- `CKernel::MatchMachineToSystem()` sets `modelid` (5) and `addressing24` from it under `modelidauto`, at every
  start; `modelidauto false` leaves both as the file has them. 5 keeps System 6 under its own model check
  ([why](#why-the-quadra-rom-runs-system-6)).
- `MacMemoryLayout()` lays the block out for that mode at every start, then the ROM is loaded: the claim stays
  once, at power-on, before the drivers.
- The boot menu's volume row says "System 6.0.8, 68k, 24-bit".
- Checked: `tests/host/check_platform` makes a 6.0.8-shaped folder with libhfs (Backgrounder first) and a 7.5.5 one
  named `Système`; 6.0.8 with no setting to the Finder on the desktop and under QEMU; 7.5.5 still 32-bit; on the
  desktop, 6.0.8 → 7.5.5 → 6.0.8 by restarts in one session, each to its Finder (a one-shot restart application on
  each volume, the boot menu clicked between).

## Impact on Okapia

**24-bit in the 68k engine:**
- `main.cpp` and `emul_op.cpp` (a patch);
- the window and its tables in `mac_ram_circle.cpp` and `board_desktop.cpp`;
- `MEMBaseDiff`;
- the frame buffer placed in the window by `video_okapia.cpp`;
- the restart path: a restart can cross 6 → 7 → 6, so the window is built per start, the Mac block stays claimed
  once ([Startup and shutdown](../../topics/startup-and-shutdown.md)).

No new engine, no growth of the image beyond the code itself.

**The third engine, if the compacts are wanted:**
- the old core compiled per engine, its symbols renamed like `ppc__`;
- its FPU (Okapia's softfloat ported from `uae_cpu_2021/fpu/`, the same interface);
- the tick seam the old core lacks (no `cpu_do_check_ticks`);
- `video_okapia.cpp` filling `MacFrameBaseHost`, `MacFrameSize`, `MacFrameLayout` and the classic mode;
- `TOkapiaExit`, `TFirmwareEngine`, `TChooserCPU` and the desktop's `EngineThread` widened;
- a third ROM slot, chosen by "Automatic ROM selection" ([68k engine](../../topics/engine-68k.md)).

It fits the 16 MB reservation (image 3,266 KB, `_end` 3,883 KB today).

## Plan

- **A. The Finder blocker** — done in the probe, 2026-11-29: found and fixed
  ([above](#the-finder-blocker-and-its-fix)), 6.0.8 to Special → Shut Down on IIci and Quadra.
- **B. 24-bit in `uae_cpu_2021`** — done, 2026-11-29:
  - `patches/macemu/0034` (the mask, `DIRECT_ADDRESSING_24BIT`, a wrapper of `do_get_real_address()` that leaves
    `0007` as it is), `0035` (the `addressing24` preference; XPRAM `$8A`; the boot globals), `0036` (the 24-bit
    start with no MMU). The translator's own guard is in `0012`;
  - Okapia: `MacMemoryAllocate()` lays out the 16 MB (RAM capped at 8 MB, ROM at `$800000`, the rest zeroed; the
    block still claimed at `ramsize`), `video_okapia.cpp` puts the frame buffer in slot E's window and offers the
    modes up to 1 MB, `OKAPIA_ADDR24` (default 1) in both Makefiles;
  - `tests/host/check_addressing24`: the map, and the ROM facts `0036` relies on;
  - checked: 6.0.8 to the Finder on the desktop (Quadra ROM and IIci) and under QEMU (Quadra ROM, 121 s);
    7.0.1 in 32-bit unchanged, with the translator;
  - OkapiaBench (68k, Quadra ROM, `cpu 3`, desktop), 6.0.8 in 24-bit against 7.5.5 in 32-bit on the same build:
    - all 99 tests both ran; `cqd_mask` skipped (System 6 has no `CopyDeepMask`), `app_qt_jpeg` (no QuickTime);
    - every `cpu_`, `emb_`, `app_`, `fp_` and `fpu_` check equal, times within 0.5 % (CoreMark 1,433 against
      1,414 iterations a second); the 42 checks that differ are QuickDraw's and `tb_textwidth`, which only agree
      on the same System;
    - System 6 is lighter: QuickDraw 0.82 of 7.5.5's time, the Toolbox 0.39;
    - Gestalt says `system 00000607` with this 6.0.8, `ram 8388608`;
  - the mask's cost, 7.5.5 in 32-bit with and without `DIRECT_ADDRESSING_24BIT`: 29 KB of image, 1.005 overall
    on OkapiaBench (from 0.981 to 1.037 by family, single runs), every check equal.
  
  The 24-bit start with no MMU belongs upstream too, for any banks build.
- **C. Host page aliases** on the desktop, then the Pi (QEMU raspi3 needs the wider `T0SZ`). The 32-bit engine must
  measure the same.
- **D. Detection and selection** — done, 2026-11-29 ([above](#detecting-system-6)): `zsys|ZSYS` + `boot` +
  `vers`, `addressing24` and the memory layout chosen from it at every start.
- **E. Video** in slot E's window, mode filter, palette, mode change.
- **F. The compact engine** (optional): the old core, FPU, seams, classic video, SE/Classic ROM selection. The
  [Mac II ROM probe](macii-rom.md) (2026-11-29) ran Systems 1.0 to 6.0.8 in `uae_cpu_2021` instead, 3.0 and later on
  the Mac II ROM and 1.0 to 2.1 on the SE ROM, which may make this engine unnecessary.
- **G. Validation**:
  - 6.0.8 and 6.0.7 to the Finder and back with Shut Down;
  - restarts crossing 6 → 7 → 6 (done on the desktop, 2026-11-29; on a Pi, not yet);
  - 7.1, 7.6, 8 and SheepShaver unchanged;
  - `run-test.sh` on a copy of a System 6 volume;
  - no allocation in hot paths.

## Risks

1. Beyond the Finder, applications, control panels and INITs are untested in 24-bit on a `$067C` ROM; a caller that
   asks `_SwapMMUMode` for 32-bit and then uses 32-bit slot addresses would land in the static map's aliases.
2. `PTCH $67C` on `F1ACAD13` has one unguarded call into code the Quadra ROM moved
   ([why](#why-the-quadra-rom-runs-system-6)); the IIci ROM is the fallback for System 6, and D1 (7.0.1 in 32-bit
   on `uae_cpu_2021`) is a separate open question.
3. Host page aliases depend on Circle's table layout; a Circle update can move it.
4. The old core on AArch64 builds and runs here, but has not run on a Pi or under Circle.
5. Sound, Ethernet and ExtFS in 24-bit come after the Finder; their absence is not a mechanism failure.

## Not required

A manual 24/32-bit setting, a per-volume machine profile, a second ROM for System 6, 512×342 for the 68030 guest,
14 MB presented as RAM, a `_SwapMMUMode` that really switches, porting Mini vMac or Snow, the translator in the compact engine, any change
to the disk write path.

## References

- Basilisk: `README:32-34`, `:596-601`; `emul_op.cpp:202-203` (the forced start mode); `TECH:18-25`, `:45-49`; `TODO:7`, `:15-16`; `ChangeLog:291-322`;
  `MacOSX/HowTo.html:76-77`; `main.cpp:74-98`, `:173`; `emul_op.cpp:97-117`, `:134-135`, `:157-158`, `:202-203`;
  `rom_patches.cpp:831-843`, `:849-1013`, `:1036`, `:1114-1154`, `:1670-1681`; `rsrc_patches.cpp:167-192`;
  `adb.cpp:340-460`; `uae_cpu/memory.cpp:584-640`; `uae_cpu/basilisk_glue.cpp:79-96`; `uae_cpu/cpu_emulation.h:44`;
  `uae_cpu_2021/memory.h:76-83`; `Unix/configure.ac:1693-1697`; `Unix/main_unix.cpp:738`
- Upstream: [PR #131](https://github.com/cebix/macemu/pull/131), [#136](https://github.com/cebix/macemu/pull/136),
  [#212](https://github.com/cebix/macemu/pull/212), [#215](https://github.com/cebix/macemu/pull/215),
  [issue #250](https://github.com/cebix/macemu/issues/250),
  [kanjitalk755 #87](https://github.com/kanjitalk755/macemu/issues/87),
  [basilisk-devel, 2017](https://sourceforge.net/p/basilisk/mailman/message/36006181)
- Apple's sources (`reference/supermario`, read only): `Internal/Asm/InternalOnlyEqu.a:183-200`;
  `OS/MMU/MMUTables.a:295-308`, `:680-689`, `:2133-2155`; `OS/MMU/MMU.a:175-204`, `:254-256`, `:352-380`;
  `Internal/Asm/BootEqu.a:49-61`; `Interfaces/AIncludes/SysEqu.a:283-284`, `:340`; `Interfaces/AIncludes/SysErr.a:772`;
  `OS/SlotMgr/SlotMgr.a:818-830`, `:3472-3520`; `Patches/LoadPatches.a:10-14`; `Patches/PatchIIciROM.a:646-649`,
  `:1098`, `:9040-9060`
- Snow: `core/src/mac/macii/bus.rs:649-668`, `:836-837`; `core/src/cpu_m68k/pmmu/translate.rs:217-228`
- pom68k: `src/MacIIMemory.cpp:450-479`; `docs/BASILISK_ROM_NOTES.md`
- Circle: `lib/translationtable64.cpp:40-90`; `lib/memory64.cpp:206-214`; `include/circle/memorymap64.h:116-126`
- [Inside Macintosh — Addressing Modes](https://dev.os9.ca/techpubs/mac/Memory/Memory-152.html#MARKER-9-47),
  [Macintosh IIci Developer Note](https://www.macdat.net/files/pdf/apple/developer_notes/macintosh_iici.pdf)
