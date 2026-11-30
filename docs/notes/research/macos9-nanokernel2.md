# Mac OS 9.1 to 9.2.2: the NanoKernel 2, not an MMU

> Study, 2026-11-30; no code changed. Goal: every Mac OS from 9.0 to 9.2.2 in the PowerPC engine. Method: SheepShaver's
> history and patches, a differential of the 44 New World ROM files against `rom_patches.cpp`, boots of five of them
> on the desktop host, and how Classic (Mac OS X 10.0–10.4), Blue, Mac-on-Linux and the low-level emulators run 9.1 and
> later. The probe's scripts, results and runs stay outside the tree (`compat-assets/probes-os9/`).

## Where it stands

SheepShaver runs Mac OS 7.5.2 to 9.0.4 and nothing later: its System patches name no version past 9.0
(`SheepShaver/src/rsrc_patches.cpp:123-178`, `:212-237`). The line is at 9.1, and the folklore's reason for it, "9.1
needs an MMU", does not hold:

- **What stops 9.1 is the NanoKernel 2 interface.** SheepShaver keeps a version 1 NanoKernel under every System,
  including 8.6 and 9.0, which ship a version 2. 9.1's System and ROM require a version 2 underneath: Multiprocessing
  Services with Mac OS as its "blue task".
- **An MMU is one way to provide that interface, not a requirement.** Classic ran 9.1 to 9.2.2 with no NanoKernel at
  all: the host serviced the version 2 interface, and Mach owned the MMU. Blue, an emulator, reports 9.1 and 9.2.2 at
  the Finder the same way, with no MMU.
- **The ROM files that 9.0.2 and later ship are refused before they run.** Every "Mac OS ROM" file from 1.7.1 on
  carries a version 2 NanoKernel, and `PatchROM()` rejects them all.

Okapia itself has recorded Mac OS 8.6 at the Finder ([Desktop](../../topics/desktop.md), 2026-11-21); 9.0 and 9.0.4
are not recorded yet.

## The New World ROM files, one by one

The 44 files of sentient06/MacROMan's `TestImages/New World ROM`, one per version, were decoded as SheepShaver decodes
them (`scripts/check-rom.py`'s port of `DecodeROM`). For each file the analyser read:

- the NanoKernel's version, at `KernelCodeOffset` of the ConfigInfo at `0x30d000`, by `tbxi`'s rule
  (`powerpc_dump.py:get_nk_version`);
- each of the 88 byte signatures that `rom_patches.cpp` searches for.

ROM 1.6 is the baseline: it is the one SheepShaver accepts, and 71 signatures are found in it.

| ROM files | Shipped with | NanoKernel | Signatures lost against 1.6 |
|---|---|---|---|
| 1.1 to 1.6 | 8.1 to 8.6 | **v1.02** (Gary Davidian's) | 0 |
| 1.7.1, 1.8.1 | 8.6, Power Mac G4 (PCI) | **v2.05** (René Vega's) | 6 |
| 2.3.1 to 3.1.1 | 8.6, 9.0 | v2.11 | 18 |
| 3.5 to 3.8 | 9.0.2 to 9.0.4 | v2.13 | 20 |
| 4.6.1 to 5.5.1 | 9.0.4, mid-2000 machines | v2.16 | 33–34 |
| 6.1, 6.7.1 | **9.1** | v2.21 | 36 |
| 7.5.1 to 8.4 | 9.1 to 9.2.1 | v2.22–v2.24 | 38–41 |
| 8.6.1 to 10.2.1 | 9.2.1, **9.2.2** | v2.27–**v2.28** | 41 |

- **Two kinds of loss.** For 10.2.1, 26 signatures are still in the file but outside the fixed window
  `find_rom_data()` searches, so a wider search would find them. The other 15 are gone:
  - `mdec`, `suspend`, `jump68k`, `sr_load` and `pvr_read3` in the NanoKernel;
  - `powermac_id`, `nvram4` to `nvram6`, `timek`, `page_size`, `page_size2`, `cpu_speed`, `time_via` and
    `open_firmware` in the 68k code.
- **Boots confirm it.** On the desktop host (System 7.5.3, `romppc` set to each file), ROM 1.6 reaches "Entering
  PowerPC execution" and the System's own boot code. ROMs 1.7.1, 3.7, 6.1 and 10.2.1 stop at "Unsupported ROM type."
  and `InitAll failed`. SheepShaver's New World support is therefore NanoKernel 1 only. Its 9.0.4 runs on a kernel older
  than any Apple shipped with 9.0.x.
- **The identification string never changes.** The BootstrapVersion at `0x30d064`, the one `rom_patches.cpp:692-693`
  tests, reads "NewWorld v1.0" from 1.1 to 10.2.1 (also `reference/dingusppc/machines/romidentity.cpp:142-192`). A file's
  real identity is its NanoKernel's version.
- **The parcels.** Files from 2.3.1 on are parcels (`rom_patches.cpp:122-142`, decoder added in 2002, `665c64b4`).
  - Their NanoKernel is still inside the 4 MB image at `0x310000`; no file has a separate `krnl` parcel.
  - Gwenolé Beauchesne generalised the patches into signatures during "ROMTYPE_PARCELS experiments", which ended with
    "There is no improvement either" (`ae8c08b2`, 2003). The decoder's comment still reads "Probably a MacOS 9.2.x ROM
    image" (`rom_patches.cpp:170`).

## Why 9.1 stops

- **SheepShaver keeps NanoKernel 1.** Mac OS 8.6 and later carry a version 2 in the System file (`krnl` 0) and swap it
  in at startup. SheepShaver removes that code from `boot` 3: "Don't replace nanokernel" (`rsrc_patches.cpp:157`). It
  then patches the version 1 kernel where it touches the hardware:
  - page tables faked so that virtual equals physical (`rom_patches.cpp:1450`);
  - the decrementer, suspend and the exception tables (`:1305-1480`);
  - virtual memory switched off in each System it knows (`rsrc_patches.cpp:212-237`);
  - Kernel Data written at version 1 offsets, `0xb80` to `0xf6c` (`main.cpp:168-194`).
- **9.1's System refuses the old ROM files.** The refusal is the boot alert `dsOldSystem` (102, "System is too old for
  this ROM", `reference/supermario/base/SuperMarioProj.1994-02-09/Interfaces/CIncludes/Errors.h:673`), whose text is "This startup disk will not
  work on this Macintosh model".
  - The same alert appears on our desktop host with 7.5.3 on ROM 1.6 (`compat-assets/probes-os9/runs/shot-1.6.png`).
  - Users report it for 9.1 ("DSError(102)", WinWorld, 2012) and for 9.2.2 (E-Maculation `t=11454`).
  - Blue's bring-up records 9.1 refusing the 1.x file with that text, and needing the ROM file from its own CD, 6.1,
    whose Multiprocessing Services "want a NanoKernel 2 underneath" (`docs/bring-up.md:169-188`).
  - No ROM file's 68k code contains `moveq #102,d0` followed by `_SysError`, so the check is in the System. `boot` 3
    is where SheepShaver's own `vers` check calls the same `SysError` (`rsrc_patches.cpp:172-177`).
- **The version 2 kernel lays out its data differently.** Of about 250 fields the kernel reads relative to `r1` (its
  data page), 141 are common to v1.02 and v2.28. Version 2 no longer reads two of the fields SheepShaver writes:
  `0xb98` (the OpenPIC base) and `0xc24` (the RAM size).
- **Version 2 does not use the MMU more than version 1.** Each kernel holds the same counts of `mtsr` (16), `mtsdr1`
  (4) and `tlbie` (6); what changes is the system above it.
- **AltiVec state is saved by version 2 only.** Kernels from v2.05 on hold 68 to 133 `lvx`/`stvx` and `mfvrsave`; v1.02
  holds none, so under SheepShaver nothing saves the vector registers across task switches.
- **`sc` with r0 = −3**, present in v2.24 to v2.28 (9.2.1 and later), is private to the kernel. Its instruction
  emulator (FDP) drops to user mode to emulate loads and stores and uses this call to return to supervisor mode
  (`IntSyscall`, `NanoKernel/NKInterrupts.s:2939-2962` in elliotnunn/powermac-rom). An emulator that runs Apple's
  version 2 must deliver it; one that replaces the kernel never sees it.

## The MMU question

| Who | NanoKernel | Guest MMU | 9.1–9.2.2 |
|---|---|---|---|
| Classic (Mac OS X 10.0–10.4) | replaced by a user-space PseudoKernel in TruBlueEnvironment | none: Mach owns it | yes |
| Blue (mcbridet/Blue) | replaced, both versions, natively | none, identity mapping | 9.1 and MacOS9Lives 9.2.2 at the Finder, reported |
| Mac-on-Linux | Apple's | virtualised (SDR1, BATs, hash table writes intercepted) | yes |
| QEMU, DingusPPC | Apple's, from firmware | emulated | yes; Infinite Mac starts 9.1 and 9.2.2 on DingusPPC |
| SheepShaver | Apple's version 1, patched | none, V = P | no |

- **Classic, from Apple's source** (xnu-792):
  - **Setup.** `enable_bluebox` (`osfmk/ppc/PseudoKernel.c:219`), reached through PowerPC calls `0x6005` to `0x6007`
    (`osfmk/mach/ppc/syscall_sw.h:60-62`), registers a table of 16 `twi` traps plus vectors for traps, `sc` and
    interrupts.
  - **Calls redirected.** While `bbNoMachSC` is set, every `sc` goes to the PseudoKernel (`hw_exception.s:326`). The
    fast traps `0xFFFFFFFF` and `0xFFFFFFFE` are named "MKIsPreemptiveTask" and "MKIsPreemptiveTaskEnv"
    (`lowmem_vectors.s:665-666`).
  - **NanoKernel 2's interface, point for point.** NanoKernel 2's own kernel-call table has 16 slots; its `sc −1`/`−2`
    mean the same; its interrupt posting uses the same CR2 masks (powermac-rom, `NKInterrupts.s`).
  - **Tasks.** Mac OS 9's preemptive tasks are Mach threads.
  - **Memory.** Nothing lets a Blue Box thread set SDR1, BATs or segment registers. Memory and VM services went to the
    host through the Blue Abstraction Layer, 602 calls reached by trap `$FE22` or `BlueAbstractionLayerLib`, among them
    `BALVMWriteProtect` and `BALCreateFileMapping` (elliotnunn/BlueBoxDocs).
- **Blue** (mcbridet/Blue at `10e5791`, AGPL-3.0-only, C, AArch64 and x86-64 JITs):
  - **Kernels.** It implements NanoKernel 1 for 8.5 to 9.0.4. For files with parcels it implements NanoKernel 2's
    Multiprocessing Services: tasks, queues, semaphores, critical regions, event groups, notifications, areas, timers,
    the page ager and the CPU plugin. The blue process has ID 1, which the ROM checks (`docs/architecture.md:147-191`).
  - **No MMU.** `VMDispatch` runs with VM off. BAT, segment and `tlbie` writes are kept without effect, and RAM is
    mapped by identity (`:95-109`).
  - **8.6 to 9.0.4.** It reports NanoKernel 2.28 with the multiprocessing fields empty, so those Systems keep the
    running kernel rather than swap in `krnl` (`docs/bring-up.md:157-167`): no `boot` 3 patch is needed.
  - **9.1.** The parcels' libraries (MotherBoardHAL, TimeManagerLib, NVRAMServicesLib, RTCServicesLib,
    NativePowerMgrLib, StartLib) have to be placed in a device tree, as the Trampoline would place them, with an NVRAM
    device, a Cuda RTC and `/chosen`'s `bootpath` (`:169-290`).
  - **AltiVec** is not implemented (`docs/architecture.md:76`); the machine it presents is a 1998 iMac.
  - Its 9.2.2 is the MacOS9Lives CD with a modified 10.2.1 ROM file; Apple's own 9.2 and 9.2.2 CDs are untried.
  - These are its documents, not runs of ours.
- **What is lost without an MMU:** Mac OS's virtual memory, file mapping (new in 9.1, TN2010), no-access guard pages,
  and truly parallel MP tasks, unless the host gives them threads.

## What 9.1 and 9.2.2 expect of the machine

From Blue's `docs/architecture.md` and `docs/bring-up.md` (`10e5791`, identical on `main` at `1dfa89a`). This is what a
native NanoKernel 2 has to present, beyond the kernel calls listed above.

- **One native kernel for both interfaces.** Blue runs no Apple kernel, not even for 8.5 to 9.0.4. Apple's 68k
  emulator, from the ROM, runs unchanged as the NanoKernel 1 "System context", native code as the "alternate context".
  The kernel itself handles:
  - native calls: `ReturnFromException`, `RunAlternateContext`, `ResetSystem`, `VMDispatch` with VM off,
    `PrioritizeInterrupts`, `RTASDispatch`;
  - privileged instructions, done in supervisor mode entered through Gary Davidian's `ResetSystem` key (r3 `'Gary'`,
    r4 `0x05051956`);
  - interrupts, delivered the way the NanoKernel's Heathrow handler (kind 10) does: `PendingInts` in HWInfo, the 68k
    level at EmulatorData `+0x70`, the CR post and clear masks (`architecture.md:87-119`).
- **The ROM file comes from the startup disk.** Like a New World Mac's firmware, Blue starts the `tbxi` file of the
  blessed System Folder, so ROM and System always match. The Startup Disk control panel of 9.1+ chooses the next one
  through Open Firmware's `boot-device` in NVRAM (`bring-up.md:40-107`).
- **The parcels' ROM needs a Trampoline's work** (`bring-up.md:169-290`, `:291-351`):
  - **Startup disk.** `/chosen`'s `bootpath`, or 9.1's Start Manager waits 25 s before starting from any other drive.
    Disk drivers then answer `DriverGestalt` (`nmrg`, `intf` `scsi`, `dvrf`, `ofpt`).
  - **Clock and NVRAM.** An `nvram` node: without it NVRAMServicesLib fails, RTCServicesLib never runs, and the clock
    stays at 12:00 AM. The clock is the Cuda's RTC.
  - **Interrupts.** `AAPL,interrupt-index` in every node with interrupts, or 9.2.2 has no sound, USB or Ethernet
    interrupts.
  - **Info records.** NanoKernel 2.28's for 9.2.2: HWInfo `0x0108` with CascadeInfo at `+0xA8`, ProcessorInfo
    `0x0112`, SystemInfo `0x0107`. With the shorter record, startup read past the end of RAM.
  - **9.2.2's further calls.** Multiprocessing Services calls 62, 44, 45 and 132, and CacheDispatch (kernel call 7)
    selector 4, answered −2.
  - **9.2.2's `accu` task** reads a KeyLargo counter at Mac I/O `+0x15038`, which must read as zeros.
- **Drivers are NDRVs in the device tree.** Blue generates PEF native drivers whose code is a loop around a host call,
  with the logic in C (`architecture.md:198-212`). SheepShaver instead patches the ROM's own drivers in place
  (`rom_patches.cpp`, `InstallDrivers`, e.g. the `PCFloppy` `ndrv` of New World 1.6), which a parcels ROM no longer
  holds the same way.
- **Clocks.** 9.1 and later convert AbsoluteTime with Gestalt's bus clock, assuming a timebase of a quarter of it
  (`architecture.md:271-274`). Okapia's values already satisfy it: 100 MHz bus, 25 MHz timebase
  (`main_okapia.cpp:69-71`).
- **Stores to the ROM are dropped,** not faulted, because ConfigInfo maps it read-only (PP 3), and the NanoKernel counts
  them in `QuietWriteCount`. 8.5's own ROM file writes into itself when it registers its sound component
  (`architecture.md:336-340`, `bring-up.md:109-117`). Upstream SheepShaver write-protects the ROM area once it is
  patched (`Unix/main_unix.cpp:1157-1161`) and skips the faulting stores. Okapia's ROM area sits in the Mac's block,
  unprotected, so such a store lands, which is not checked yet.
- **The quick system calls cost.** Mixed Mode asks `sc −1` about a million times per billion instructions, so Blue
  answers `sc −1`/`−2` inside generated code: 3.3 of 4.5 million calls never leave it. Devices are brought up to date
  every 20,000 instructions (`architecture.md:121-131`, `bring-up.md:199-205`). The 9.1 CD reaches the Finder in about
  a billion instructions.
- **Idle.** `_SynchIdleTime` is caught at the 68k emulator's dispatch-table entry and, for code the ROM's dynamic
  recompiler has translated, at the recompiler's A-line entry, with `r24` pointing at the trap word. Stopping at every
  trap cost 30% (`architecture.md:223-238`).
- **Floating point.** NaN results follow the 750 on every host: the first NaN of frA, frB, frC, quieted, never negated
  by `fnmadd`/`fnmsub`, cut to single precision by single-precision operations (`architecture.md:74-82`). This is a
  check to make against kpx and the PowerPC translator.

## For 9.0.x on the current engine

Blue's bring-up of 9.0 names three causes of a slow or failing startup that are independent of the NanoKernel version
(`bring-up.md:119-155`):

- Mac OS 9 waits up to 10 s at "Starting Up…" for USB root hubs; an empty USB controller ends the wait.
- The input component of 9.0's sound driver (`sind` `awgc`) has a bug in its close routine: it writes through a pointer
  into globals that an allocation may have moved, which corrupts the system heap's free list depending on its layout
  (an address error or a hang). Blue declares output-only sound hardware on 9.0.x. SheepShaver already patches over the
  native sound input driver (`DRVR` −16501 and −16500, `rsrc_patches.cpp:520`) and renames the output component `sdev`
  `sing` to `awgc` (`:491-502`). Whether 9.0's `sind` `awgc` component still registers under it is not checked.
- AppleTalk on Ethernet with nobody else on it waits out 5 s for a node address and a router, and Apple Remote Access
  3 s for its name.

## Other projects

- **kanjitalk755** (`external/macemu`): New World fixes in 2020 (sound, `bootdriver`), nothing past 9.0.4; no issue on 9.1
  or 9.2.
- **gbeauche's history**:
  - 9.0.4 cost two System patches (`2224cc63`, 2004);
  - AltiVec emulation and the 7400 came in 2004 (`313cddee`, `546f65a3`);
  - New World files are refused below 8.1 (`7cc1bbc7`, 2005).
- **Infinite Mac** (`src/defs/machines.ts`, `disks.ts` on `main`, 2026-11-30): 9.0.4 runs on SheepShaver (G3 Blue &
  White, a New World file); 9.1 and 9.2.2 run on DingusPPC (G3 Beige, its Gossamer ROM). It went around SheepShaver
  rather than through it.
- **rcarmo/macemu-jit**: nothing on New World.
- **NewSheep** (allaboutken.com, August 2026): a SheepShaver fork that reports a 9.2.x desktop through the New World
  path with a partial hardware layer and an ARM64 JIT. Its repository is private, so the claim is unverified.
- **Elliot Nunn's CDG5**:
  - NanoKernel 1 sources (elliotnunn/NanoKernel);
  - NanoKernel 2.28 sources (elliotnunn/powermac-rom);
  - tools to dump and rebuild ROM files (`tbxi`, `tbxi-patches`).

## AltiVec

- **kpx decodes the whole vector set**, with a test suite since 2004, and Okapia presents a 7400 (`main_okapia.cpp:68`).
  No System that the old ROMs start publishes Gestalt `ppcf` (measured on 7.6.1 and 8.6 in the PowerPC JIT study,
  `docs/notes/research/jit-ppc.md` on the `jit-ppc` branch), so no application chooses a vector path there.
- **With a version 2 interface of our own**, vector registers, VRSAVE and VSCR must be saved with each task's state.
  Blue saves GPRs, FPRs, CR, LR, CTR, XER, FPSCR and PC only, and Classic left it to Mach's save areas.

## Routes (none chosen)

1. **Service the NanoKernel 2 interface natively in the PowerPC engine, as Classic and Blue do.** kpx keeps running
   Apple's code, with AltiVec. The work is the following, each item documented by Blue's notes and NanoKernel 2's
   sources:
   - start ROM files with parcels, laying out the address space ourselves, since their ConfigInfo no longer
     describes it;
   - build the device tree with the parcels' libraries;
   - implement Multiprocessing Services with the blue task as ID 1, `sc −1`/`−2` and kernel call 8;
   - provide NVRAM and the clock;
   - start the ROM file from the startup volume's System Folder, so ROM and System match;
   - provide drivers as NDRVs in the device tree rather than patching the ROM's;
   - write the 15 lost signatures, or replace the patches that the native kernel makes unnecessary.

   For 8.6 to 9.0.4, reporting a version 2.28 with empty MP fields replaces the `krnl` patch.
2. **Run Apple's version 2 for real.** This takes an MMU in kpx (hash table, BATs, segments), the `sc −3` above and the
   hardware its kernel expects. It is costly on a Pi, and the translator would have to carry a TLB.
3. **Another engine** (DingusPPC, or Blue ported): a third CPU core, contrary to the shape of the project. Blue's code is
   AGPL-3.0-only: reading it is fine, copying it is a licensing decision.

## Pitfalls

- **Every `<CHRP-BOOT>` file is called usable, but the engine refuses most of them.** `scripts/check-rom.py` prints
  "usable by SheepShaver" for 6.1. `src/common/okapia_rom.cpp:60-72` marks every New World file usable and
  recommended, "Mac OS 8.1 to 9.0.4". From 1.7.1 on, the engine stops at "Unsupported ROM type". The NanoKernel
  version (above) is what tells them apart.
- **An `engine` line could not name a volume whose path has a space.** At the time of this study,
  `okapia_menu.cpp:168-180` cut the line at the first space, so `/System 7.5.3 PPC.dsk` started the 68k engine (fixed on
  a separate branch since). The test volume was renamed `/ppc753.dsk`.
- **A desktop work folder inside the card folder copies itself into itself.**
- **Okapia's ROM area is writable by the guest**, where upstream write-protects it and a real NanoKernel drops the stores
  (see above): not observed to matter yet, not checked.

## Open questions

- Which ROM image Classic loaded, and how it was patched; no primary source was found.
- Apple's reason for making 9.1 the floor for Classic.
- Whether Apple's 9.2 and 9.2.2 CDs accept the machine a native kernel would present: Blue used MacOS9Lives' modified
  ROM file.
- What a version 2 interface costs on a Pi 4.

## References

- SheepShaver: `rom_patches.cpp:122-199`, `:671-731`, `:1305-1480`; `rsrc_patches.cpp:118-241`;
  `emul_op.cpp:426-433`; `main.cpp:166-224`; commits `665c64b4`, `ae8c08b2`, `2224cc63`, `313cddee`, `7cc1bbc7`.
- ROM files: [sentient06/MacROMan](https://github.com/sentient06/MacROMan/tree/master/TestImages/New%20World%20ROM);
  `reference/dingusppc/machines/romidentity.cpp:128-196`; [tbxi](https://github.com/elliotnunn/tbxi)
  (`lowlevel.py` ConfigInfo and parcels, `powerpc_dump.py`).
- NanoKernel: [elliotnunn/NanoKernel](https://github.com/elliotnunn/NanoKernel),
  [elliotnunn/powermac-rom](https://github.com/elliotnunn/powermac-rom) (2.28, `4de6504`).
- Classic: [xnu-792](https://github.com/apple-oss-distributions/xnu/tree/xnu-792) `osfmk/ppc/PseudoKernel.{c,h}`,
  `hw_exception.s`, `atomic_switch.s`, `lowmem_vectors.s`, `PPCcalls.h`; Amit Singh, *Mac OS X Internals*,
  [§6.7](https://flylib.com/books/en/3.126.1.72/1/); [BlueBoxDocs](https://github.com/elliotnunn/BlueBoxDocs);
  [TN2010](https://developer.apple.com/library/archive/technotes/tn/tn2010.html);
  [Q&A OV03](https://developer.apple.com/library/archive/qa/ov/ov03.html) (`bbox`).
- [Blue](https://github.com/mcbridet/Blue) (`10e5791`; both documents identical at `1dfa89a`):
  [`docs/architecture.md`](https://github.com/mcbridet/Blue/blob/main/docs/architecture.md),
  [`docs/bring-up.md`](https://github.com/mcbridet/Blue/blob/main/docs/bring-up.md), `docs/nk2-reference.md`; not yet
  read: `docs/findings.md`, `docs/devices.md`, `docs/jit.md`.
- [Mac-on-Linux](https://github.com/threader/Mac-On-Linux_ppc) (`d833c88`): `src/kmod/emulation.S`, `emu.c`.
- [Infinite Mac](https://github.com/mihaip/infinite-mac) `src/defs/machines.ts`, `disks.ts`, `CD-ROMs/System Software`.
- Reports: [WinWorld, 9.1 and DSError(102)](https://forum.winworldpc.com/discussion/comment/124357); E-Maculation
  [t=5086](https://www.emaculation.com/forum/viewtopic.php?t=5086),
  [t=11454](https://www.emaculation.com/forum/viewtopic.php?t=11454),
  [t=9098](https://www.emaculation.com/forum/viewtopic.php?t=9098); [NewSheep](https://www.allaboutken.com/posts/20260810-newsheep-sheepshaver-mac-os-9-2-apple-silicon-jit/).
- [PowerPC engine](../../topics/engine-powerpc.md), [infinite-mac](infinite-mac.md).
