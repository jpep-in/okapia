# Mac OS 9.1 to 9.2.2: the NanoKernel 2, not an MMU

> Study, 2026-11-30; no code changed. Goal: every Mac OS from 9.0 to 9.2.2 in the PowerPC engine. Method: SheepShaver's
> history and patches, a differential of the 44 New World ROM files against `rom_patches.cpp`, boots of five of them
> on the desktop host, and how Classic (Mac OS X 10.0–10.4), Blue, Mac-on-Linux and the low-level emulators run 9.1 and
> later. The probe's scripts, results and runs stay outside the tree (`compat-assets/probes-os9/`).
>
> Updated 2026-12-01: Apple's 9.1 CD on the current engine, and a probe that runs Apple's NanoKernel 2.21 from ROM 6.1
> under kpx, with no MMU, as far as the System's `boot` 3. The probe's code is a set of diffs outside the tree
> (`compat-assets/probes-os9/nk2-probe/`); nothing in the repository changed.
> Later the same day: Apple's own Trampoline behind a fake Open Firmware, its products grafted onto the identity
> layout, and a Heathrow interrupt model; every library of the ROM's start initialises.
> That evening: **9.1 at the Finder** on that route, after three fixes; a DingusPPC oracle; the System's `krnl` 0
> cold-started on the 9500's ROM. The five ways a Mac OS reaches its kernel are drawn in
> [Boot paths](macos9-boot-paths.md).
> 2026-12-02: the screen through SheepShaver's own video driver, after an inventory of every SheepShaver patch on that
> route; Blue as a second oracle. Later that day: 9.1 in use (input, Shut Down, Restart, the shared folder, sound
> through 9.1's own driver on a modelled Burgundy, no startup-disk wait), installed from its CD onto a disk; and, as
> experiments, the jit-ppc translator and a boot-time fast clock on that route.
> That evening: **9.2.2 at the Finder on its own ROM file 8.8**, and the route made to adapt to the startup volume (its
> own ROM file, Apple's Trampoline run once per file, patches found by name); the probe committed on the research
> branch `nk2-probe` (5c487a5), not for `main`.
> 2026-12-03: 9.2.2's freeze at its first sound and 9.1's short holes fixed; an AltiVec interpreter bug that tore 9.2.2's
> menus at 32 bits per pixel fixed (patch 0045); the G4 said to run at 1 GHz; a Restart back to the boot menu; any Mac
> RAM size up to 256 MB.
> 2026-12-04 and 05: **Mac OS 9.0 at the Finder on ROM files 3.0 and 3.7** (NanoKernels 2.11 and 2.13); sound
> whole on 8.5 to 9.2.2; the installers' activeTime race fixed from 8.5 to 9.2.2, JIT included; an interrupt
> SheepShaver cannot take yet stays pending; the probe's work folded into one patch on branch `system9`.
> 2026-12-06: that patch, 0034, rewritten as patches 0049 to 0053 (4,875 lines down to about 3,600). Of its 203
> `PROBE_*` switches the route's became unconditional, the Trampoline's protocol `OKAPIA_TRAMPOLINE_*`, 20
> diagnostics `OKAPIA_DIAG_*` in a diagnostics build only, and the rest went ([triage](nk2-switches-triage.md)).
> The dated entries below keep the research names; the [names table](nk2-switches-triage.md#names) gives today's.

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
- **Apple's own version 2 runs without an MMU too** ([the probe](#apples-nanokernel-221-under-kpx-the-probe)): with
  the records a Trampoline passes, physical equal to logical, and one translation routine answered by identity, NanoKernel
  2.21 starts the 68k emulator and 9.1 boots from its CD as far as `boot` 3.
- **Apple's own Trampoline runs too**, behind a small fake Open Firmware, and its products grafted onto that layout
  initialise every library of the ROM's start ([hybrid](#apples-trampoline-behind-a-fake-open-firmware-probe-2026-12-01)).
- **9.1 reaches the Finder** on that hybrid, 3 runs out of 3, after three fixes, two of them in SheepShaver's own code
  ([Finder](#91-at-the-finder-probe-2026-12-01)). Since 2026-12-02 the screen is SheepShaver's own driver, in
  1280×800, and 13 of SheepShaver's ROM patch sites and 3 of its resource patches are enough
  ([video and inventory](#the-video-and-sheepshavers-patches-probe-2026-12-02)).
- **9.1 is usable on that route** since the evening of 2026-12-02: keyboard and mouse, Shut Down and Restart, the
  shared folder, sound through 9.1's own `.DAVAudio` on a modelled Burgundy codec, and no 25 s startup-disk wait. 9.1
  installs from its CD onto an empty disk and boots from it. The CD reaches the Finder in 20 s with the interpreter;
  the installed disk in 9 s with the jit-ppc translator and a boot-time fast clock (experiments)
  ([in use](#91-in-use-input-power-sound-startup-disk-probe-2026-12-02), [speed](#speed-the-jit-and-a-fast-start-experiments-2026-12-02)).
- **9.2.2 reaches the Finder on its own ROM file**, 8.8 (NanoKernel 2.27), since the evening of 2026-12-02, after five
  walls, each a probe assumption written for 6.1 ([9.2.2](#922-on-its-own-rom-file-88-probe-2026-12-02)).
- **The route adapts to the startup volume** as a New World Mac does: it reads that volume's own ROM file, runs Apple's
  Trampoline on it once and caches what comes out, and reads what differs between kernels from the kernels' own code.
  9.2.2 boots with every ROM file from 8.8 to 10.2.1 (NanoKernels 2.27 and 2.28)
  ([adaptation](#the-route-adapts-to-the-startup-volume-probe-2026-12-02)).
- **Since 2026-12-03** sound is whole on both Systems, 9.2.2's menus are right at 32 bits per pixel, the Mac sees a G4 at
  1 GHz, a Restart goes back to the boot menu, and Mac RAM can be anything up to 256 MB
  ([since](#sound-the-display-the-g4-restart-256-mb-probe-2026-12-03)). Until 2026-12-07 the route needed a desktop host:
  the Trampoline stage ran in a child process, which Circle cannot start. It now runs in the engine's own process
  before `InitAll`, on both hosts, and 9.0 to 9.2.2 reach the Finder under QEMU `raspi3b`
  ([on the Pi](nk2-on-pi.md)).
- **Since 2026-12-04, 9.0 too**, from its CD (ROM file 3.0) and from a disk carrying 3.7, after two fixes for their older kernels; the
  installers of 8.5 to 9.2.2 run to the end, JIT included, and sound has no hole left
  ([9.0](#mac-os-90-on-rom-files-30-and-37-sound-whole-the-installers-probe-2026-12-04-to-05)).
- **Since 2026-12-06** the retail CDs of 8.5, 8.6, 9.0, 9.1 and 9.2.2 install onto a blank disk, each puts its own ROM
  file there (9.2.2's update puts 8.7), and each installed disk starts on it. Across 46 ROM files and 12 volumes, the
  pairs that fail are pairs a real Mac does not meet, or kernel 2.05's files, which start nothing
  ([matrix](#the-rom-and-system-matrix-the-retail-installers-probe-2026-12-05-to-06)).

Okapia itself has recorded Mac OS 8.6 at the Finder ([Desktop](../../topics/desktop.md), 2026-11-21), and 8.5, 8.6,
9.0, 9.1 and 9.2.2 since 2026-12-04: 8.5 and 8.6 on SheepShaver's route, 9.0 to 9.2.2 on the probe's. No 9.0.4 System has
been run: the CD long called "9.0.4" here holds 9.0 (its System's `vers`, checked 2026-12-06).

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
- **9.1's System stops on the old ROM files** with the boot alert of `dsOldSystem` (102, "System is too old for this
  ROM", `reference/supermario/base/SuperMarioProj.1994-02-09/Interfaces/CIncludes/Errors.h:673`), whose text is "This
  startup disk will not work on this Macintosh model". The error underneath is another one
  ([below](#the-91-cd-on-the-current-engine)).
  - The same alert appears on our desktop host with 7.5.3 on ROM 1.6 (`compat-assets/probes-os9/runs/shot-1.6.png`).
  - Users report it for 9.1 ("DSError(102)", WinWorld, 2012) and for 9.2.2 (E-Maculation `t=11454`).
  - Blue's bring-up records 9.1 refusing the 1.x file with that text, and needing the ROM file from its own CD, 6.1,
    whose Multiprocessing Services "want a NanoKernel 2 underneath" (`docs/bring-up.md:169-188`).
  - No ROM file's 68k code contains `moveq #102,d0` followed by `_SysError`: the 102 comes from the ROM's `SysError`
    handler, which shows 98 and 99 as 102. 9.1's `boot` 3 raises 99, `dsBadPatch`.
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

## The 9.1 CD on the current engine

Apple's Mac OS 9.1 CD (its "Mac OS ROM" file is 6.1), started on the desktop host with the TNT ROM or New World 1.6,
2026-11-30. The volume was cloned (APFS) for each test; addresses are offsets in the CD's `boot` 3.

- **Where it stops.** `SysError` 99 at `boot` 3 + `0x424`, from the routine at `+0x7ab2`, which prepares the System's
  core native libraries through `_CodeFragmentDispatch`: 11 entries of 72 bytes (on an Old World machine the table is
  at `fp−1008`; flags at `+70`, type at `+64`, ID at `+68`), then calls `MPSecondaryInitializeAPI` in MPLibrary
  (`+0x79ac`). Any failure becomes 99.
- **Identity is checked later**, so it is not what stops 9.1 here: `gusd` 1 (the Gestalt machine table), and, for
  machine type 406 only, `btbl` 0 against the device tree's `compatible`, which SheepShaver's device tree lacks.
- **Bisection by entries**, with `+0x79ac` replaced by `moveq #0,d0; nop` and entries switched off by zeroing their
  flags word:
  - entries 0 to 4 (DebugLib, Math64Lib, BootStdCLib, InterfaceLib `nlib` 51, MPSharedGlobals), in order, pass;
  - adding entry 5, **MPLibrary** (`nlib` 2), fails;
  - alone, MPLibrary fails, and so do the three that import it, directly or not: MixedMode (`sfvr` 1) and InterfaceLib
    (`fovr` 50) import MPLibrary, PrivateInterfaceLib (`fovr` 6) imports MixedMode.
- **9.1's MPLibrary is a façade on NanoKernel 2.** It holds no `twi` kernel call and 118 `li r0,N; sc` stubs, one per
  Multiprocessing Services call numbered 0 to 129, with no fallback. Its imports resolve on all three ROMs; what fails
  is the kernel behind `sc`. Which call fails first was not established on the version 1 kernel.
- **9.2.2** (Apple's CD image) was not started yet.

## Apple's NanoKernel 2.21 under kpx: the probe

On the user's method: rather than make 9.1 run on a ROM that never ran it, run the ROM that 9.1 ships (6.1, NanoKernel
2.21) and move SheepShaver's patches onto it. The probe is a clone of the checkout with a tolerant `PatchROM()`, a
Trampoline-like entry and changes to kpx, 2026-12-01. Design, results and diffs:
`compat-assets/probes-os9/nk2-loader-design.md`, `nk2-probe/`.

**Result.** NanoKernel 2.21 initialises completely and starts the 68k emulator from the ROM. The 68k Start Manager
runs, with Mixed Mode, Multiprocessing and VM calls, interrupts and Time Manager ticks, waits 25 s for a `bootpath`,
starts from the CD and loads `boot` 3. Every MP call made up to there succeeds. It stops at `boot` 3 + `0x424` again,
but on the first library, **DebugLib, whose init fails with `cfragInitFunctionErr` (−2821)**. DriverServicesLib (ROM
`nlib` −16401) had already failed the same way in the ROM's start code.

**The entry a Trampoline makes** (pmrom `NanoKernel/NKInit.s:11-40`):

- r3 ConfigInfo, r4 ProcessorInfo (`0x0112`), r5 SystemInfo (`0x0107`), r6 DiagInfo, r7 `'RTAS'`, r8 an RTAS entry,
  r9 HWInfo (`0x0108`, `'Hnfo'`), MSR `0x1040` (data translation off). **r7 must be `'RTAS'`**: 2.21 copies HWInfo
  into its data page only on that branch (ROM `+0x3105d4`).
- **Memory.** Mac RAM is bank 0 at physical 0, logical equal to physical: the kernel builds its page list in bank order
  and the blue area takes the bottom pages. The kernel's bank is exactly its reserved area, `[0x68FD4000, 0x69200000)`:
  2.21 adds `0xB001` pages' worth to the HTAB (2.28 `0xC001`), so for 128 MB its data page (KDP) is at `0x68FFE000`,
  HTABORG `0x69000000`. A larger bank would put pages above `RAMSize` into the logical space.
- **ConfigInfo** is patched in place: emulator and dispatch table addresses, `PA_RelocatedLowMemInit` 0 (the kernel
  clears 8 KB there and applies the LowMemInit list), and a page map at ConfigInfo `+0x400`. **Each segment's list of
  page map entries must end on a whole-segment entry of a non-zero kind** (`0xA00`/`0xA01`), or the walk runs into the
  next segment and the kernel stops in `SpacePanicIsland`.

**What had to change, in order of the blockers met:**

1. The entry above (without it, a `Thud` with r1 = 0 while the kernel builds its ID index).
2. kpx read SDR1 as `0xDEAD001F`: the kernel wrote its page table into device space (524 309 stray accesses). kpx now
   keeps SDR1, the segment registers, SPRGs and MSR, and delivers `rfi`, `sc` and `tw` through the ROM's vector table.
3. The page map terminator (above).
4. **SheepShaver's patch of the KernelTrapTable** redirects the emulator's kernel calls (ReturnFromException,
   RunAlternateContext, VMDispatch, MPDispatch...) into version 1 glue. Skipped on version 2.
5. **SheepShaver's drivers overwrote the ROM's header**: 6.1 has no `DRVR` 4 nor `PCFloppy` `ndrv`, so `sony_offset`
   was 0. The probe hosts them in another `ndrv`.
6. Version 1 memory-layout 68k patches (BootGlobs, top of memory, boot stack, page size) put the system heap at
   `0x10000000`. Skipped: version 2's start code builds BootGlobs from SystemInfo.
7. **No MMU, so no page table is ever filled**, and the kernel's address translation refused RunAlternateContext's
   context block. `PagingL2PWithoutBATs` (ROM `+0x314FBC`) answers by identity. This is the only kernel routine the
   probe replaces.
8. **A moved signature corrupted 68k code**: `tm_task`'s pattern is found 0x250 bytes into the ROM and its fixed
   offset wrote over a `bsr.l` displacement. A tolerant search is unsafe for any patch that writes at an offset from
   its signature; the other moved ones are not reviewed.
9. `_InsTime` and the other Time Manager traps are empty in ROM 6.1's trap table (TimeManagerLib is a parcel): given
   SheepShaver's existing stubs.
10. The blue task idled forever in `MPDelayUntilSys`: the decrementer and external interrupts are now delivered, the
    latter through 2.21's New World handler (kind 6), level-triggered and checked when `rfi`/`mtmsr` enable them,
    because the idle task dozes inside PowerDispatch.
11. `_PowerDispatch` is empty too (the Power Manager is a parcel): a stub answers 0.
12. **Open: the parcels.** ROM 1.6 holds MotherBoardHAL in its image (`nlib` −16408); 6.1 does not. The Trampoline
    prepares the "AAPL,CodePrepare" libraries (MotherBoardHAL, TimeManagerLib, NVRAMServicesLib, RTCServicesLib, in
    "AAPL,prepare_order"), registers the "AAPL,CodeRegister" ones (NativePowerMgrLib, EtherPrintfLib, StartLib) and
    publishes `prop` parcels per device (cuda, pmu, nvram, mac-io...). SheepShaver's `decode_parcels` keeps only the
    `rom ` parcel. Solved by the next section: Apple's own Trampoline prepares them.

**Not done:** video (the screen is a RAM buffer, screenshots are black); translations other than identity (MP areas
mapped onto free pages); FP and AltiVec unavailable exceptions (FP-unavailable since 2026-12-06, see
[pitfalls](#pitfalls)); run-to-run timing moves the failure point.

## Apple's Trampoline behind a fake Open Firmware (probe, 2026-12-01)

Rather than rebuild the Trampoline's work by hand, the probe ran **Apple's own Trampoline**, from the 9.1 ROM file,
behind a fake Open Firmware client interface, and grafted what it produces onto the identity layout above. Details,
runs and diffs: `compat-assets/probes-os9/nk2-loader-design.md`, sections "Trampoline probe" to "Nested Mixed Mode
call".

### Where the Trampoline lives

On a New World Mac the motherboard ROM holds only Open Firmware. The "Mac OS ROM" file is a `<CHRP-BOOT>` file: a Forth
boot script, the Trampoline (an ELF, real mode, entry with r5 = the client-interface entry), and the compressed
parcels, among them the 4 MB toolbox image. One Trampoline serves every Mac in the file's `<COMPATIBLE>` list; what
differs between Macs is the device tree Open Firmware built, from which it picks the parcels by node name,
`device_type` and `compatible`.

### The fake Open Firmware

- **The boot script's work** (checks, the parcel blob copied to `rom-phys`, `/rom/macos`'s `AAPL,toolbox-image,lzss`,
  the ELF loaded and started) is done natively in about 40 lines. No Forth interpreter.
- **The client interface it needs is small**: 686 calls to a dozen services (`getprop`, `getproplen`, `nextprop`,
  `parent`/`peer`/`child`, `finddevice`, `claim`/`release`, `call-method`, `open`, `canon`, `instance-to-package`,
  `write`, `quiesce`) and four methods (`claim`, `map`, `translate` on the mmu, `claim` on `/memory`,
  `instantiate-rtas`). Everything is IEEE 1275 except `quiesce` and `instantiate-rtas` (CHRP), checked against
  FirmWorks' Open Firmware (`reference/openfirmware`, `ofw/core/ofwcore.fth:4036-4520`, `clntmem1.fth`).
- **Fatal without**: `/chosen bootpath`, RTAS or NVRAM/RTC plug-ins, an interrupt controller node, a VIA.
- **Chips touched**: three interrupt-mask writes, harmless. Every `translate` is answered by identity.
- **What it produces**: complete records for the kernel, and a flattened device tree holding the prepared parcels as
  PEF containers: MotherBoardHAL, TimeManagerLib, NVRAMServicesLib, RTCServicesLib, NativePowerMgrLib, StartLib,
  EtherPrintfLib and the ndrvs.
- **NanoKernel 2.21 then initialises from Apple's own records.** But Apple's layout is not identity (ROM logical
  `0xFFC00000` at physical `0x00C00000`, the tree at logical `0x64000000` in physical `0x05600000`, Mac RAM with
  holes), so following it to the end would need a software MMU in kpx.

### The hybrid: Apple's products, our layout

- **Run the Trampoline once, keep its products**, and start the kernel from the hand-built identity entry.
- **No pointer is relocated.** The tree and the universal tables live at fixed logical addresses (`0x64000000`, 0x180
  pages). In an identity layout they are placed *physically* there: one more region in kpx's `vm.hpp` routing and one
  identity page map entry. A scan of the used 0x27200 bytes found no pointer that needed fixing.
- The interrupt lookup and mask tables go to SheepMem, and HWInfo points at them.
- **The tree had to learn three things**, each one unblocking a library:
  - `compatible "cuda"` on the VIA, so that the `cuda` parcel attaches PowerMgrPlugin. Without it DriverServicesLib
    fails: it imports NativePowerMgrLib, which imports PowerMgrPlugin. This was the real cause of the
    `cfragInitFunctionErr` above.
  - an NVRAM node with `size`/`seek`/`read`, so the Trampoline creates its `APL,MacOS75` partition and the processor
    clocks it computes are sane;
  - an RTC node under the VIA, after which the Trampoline "tosses RTAS", as on a real Heathrow/Cuda Mac.
- **Result**: every library of the ROM's start initialises for the first time: MPLibrary, PowerMgrPlugin,
  NativePowerMgrLib, StartLib, MotherBoardHAL (with `InterruptTreeNew`), TimeManagerLib, NVRAMServicesLib,
  RTCServicesLib. Glue: about 35 lines of graft, 1 routing line, 1 page map entry; the tree's content is where the
  remaining work lives.

### Identity: one byte, then a Blue & White G3

- **Gestalt `'mach'` read 67 because of SheepShaver.** Its `universal_info` patch (`rom_patches.cpp:1509-1520`)
  rewrites the ROM's UniversalInfo "like the PowerMac 9500", boxFlag `0x3D` (61, so `'mach'` 67). MotherBoardHAL
  then looks for `InterruptTreeTNT`, which ROM 6.1 lacks. `powermac_id` no longer matches on 6.1.
- **Fix: keep the patch but not its boxFlag byte.** 6.1's own value (400) gives `'mach'` **406**
  (`gestaltPowerMacNewWorld`, shared by every New World Mac). Dropping the whole patch is worse: the ROM then talks
  to the Cuda directly and waits forever. The rest of SheepShaver's UniversalInfo is what keeps it off raw hardware.
- **The tree presents `PowerMac1,1`, the Blue & White G3**, rather than an iMac: the first iMac has no ADB port, while
  SheepShaver's input is high-level ADB. The B&W G3 has the same chips as the fake tree (Grackle, Paddington,
  Heathrow-style interrupts, Cuda) plus ADB and USB. The parcels matched are unchanged.

### SheepShaver's patches on ROM 6.1, reviewed

On 6.1 (kernel patches off): 50 searches, 15 in their window, 20 moved, 15 missed. Every moved patch lands on the same
routine, shifted; only `tm_task` hit unrelated code, and it was already skipped. Resource patches fire on neither ROM
before the stop. The table, with a verdict per patch, is in the probe's design document: the map for a future port.
SheepShaver's hosted drivers moved out of the USB OHCI `ndrv` (−20776) into the PowerBook PC Card one (−20181), which
removed a `SysError 25`.

### Apple's interrupt handler on a Heathrow model

- The probe's shortcut in the New World handler was replaced by a minimal **Heathrow/Paddington interrupt controller**
  (mac-io `+0x10..+0x2F`: events, mask, clear, levels in two banks, little-endian; layout from DingusPPC's
  `devices/ioctrl/macio.h:66-73`, read, not copied). The kernel runs **its own Heathrow handler (kind `0x0A`)**
  unmodified, except one address: it reads a table at physical `0x3F40`, the Trampoline's page on a real Mac and the
  system heap here.
- **The Trampoline leaves the controller in 68k mode** (mask bit 31). Without it, the handler's acknowledge clears
  nothing and the same interrupt repeats forever.
- SheepShaver's interrupt sources drive the level of IRQ 18, the VIA's. About 90 lines in all.

### Where 9.1 stood at that point

All ROM-start libraries initialised, and the 68k then spent the run in a Memory Manager walk: the heap overrun
[below](#91-at-the-finder-probe-2026-12-01).

**A false trail, withdrawn.** For several runs the probe saw a 68k fetch at `0x41454E44` ('AEND') and built on it: a
smashed frame, `r24` leaking from native code, a nested Mixed Mode call returning early. All were wrong. The probe's
own 68k tracer read guest memory at `r24` while the emulator's transition code still held a native value there.
Without the tracer the address is never touched; the nested call works (the kernel's call 0 leaves `0xFF` in the
flags, the emulator reads it through EDP `+0x710` and runs the routine). Kept from that trail: SheepShaver's emulator
copy at `+1 MB` differs from 6.1's only in dead version 1 glue and its private opcode entries.

## 9.1 at the Finder (probe, 2026-12-01)

On the hybrid above, Apple's 9.1 CD reaches the Finder: menu bar, clock, the CD's window with Mac OS Install, no error
for the 240 s of a run (Ticks 14 000), 3 runs out of 3. Three fixes got it there, each found by the probe's watches.
Two are bugs in SheepShaver itself, latent under NanoKernel 1 only because nothing there took those paths. Details,
runs and diffs: `compat-assets/probes-os9/nk2-loader-design.md`, sections "Memory Manager walk" to "the root of
SysError 3".

### 1. SheepShaver's fake SCSI Manager reports success in the block (heap overrun)

- **Symptom:** the Memory Manager's free-space search (ROM `+0x37DAE..+0x37E78`) walks forever: a free block of
  SysZone has the odd size `0x3FF`, and the walk steps out of the heap.
- **Writer**, found once the watches saw every store path (`dcbz`, FP and vector stores, `vm_memcpy`): **StartLib**, a
  6.1 parcel. It sends a SCSI Manager 4.3 `SCSIBusInquiry`, reads `scsiResult` (pb `+0x0A`), sees 0, takes an I/O block
  size of 0 from the reply, allocates 0x12 bytes and writes 0x7A into them.
- **Cause:** `OP_SCSI_ATOMIC` (`SheepShaver/src/emul_op.cpp:421`, behind the "Fake SCSI Manager" patch,
  `rom_patches.cpp:2047`) returns `scsiFunctionNotAvailable` (−7887) in `d0` only and never writes `scsiResult`. Any
  SCSI Manager 4.3 client that reads the block, as Apple's code does, is told "success".
- **Fix:** also store −7887 in `scsiResult` when `a0` points at a plausible parameter block. StartLib then uses its
  default size (0xC2). **Worth an upstream patch**; a small app that zeroes a `SCSIBusInquiryPB`, calls `SCSIAction` and
  prints `scsiResult` reproduces it.

### 2. A null hook at ExpandMem + 0x294 (USB shims)

- **Symptom:** SysError 10 (line-F) early in some runs, `boot` 3 + `0x424` (DebugLib −2817) in the others, depending on
  timing.
- **Cause**, first shown by the [oracle](#a-dingusppc-oracle): ROM 6.1's USB shims for keyboard and mouse
  (`usbs` −20781/−20782) call, through `CallUniversalProc`, the routine at ExpandMem `+0x294`, and chain their own in
  front of it. Nothing in ROM 6.1 writes that field, and under SheepShaver's high-level ADB it stays 0: the 68k runs at
  PC 0, reads `0xFFC1`, and stops.
- **Fix (placeholder):** when a shim first finds 0 there, the probe installs a harmless 68k routine (`moveq #0,d0;
  rts`). 9.1 then passes `boot` 3, and USBFamilyExpertLib and DebugLib succeed. **The right owner of that hook is not
  known**: an ADB hook that SheepShaver's ADB emulation should provide, or shims that should not load without a USB
  controller.

### 3. A null TVECT in `NQDMisc` (wild execution)

- **Symptom:** the menu bar with its clock, then SysError 3 (illegal instruction), with the 68k stack (a7) in low
  memory at `0x3020` and an interrupt `rte` to a heap queue header.
- **Chain:**
  1. The 68k calls SheepShaver's native op `NATIVE_VIDEO_INSTALL_ACCEL` (the `gfxaccel` preference).
  2. It calls `NQDMisc` (`SheepShaver/src/video.cpp:100-103`) through `nqdmisc_tvect`. That TVECT is looked up only when
     SheepShaver's video driver opens (`video.cpp:1074`). Under NanoKernel 2 the driver never attaches, so it is 0.
  3. A call through TVECT 0 loads code and TOC from low memory 0 and 4. The PowerPC runs the 68k ROM as code, slides
     through unmapped space up to the ROM's header, and there loads `r1 = 0x3020`.
  4. NanoKernel 2 keeps `r1` as the 68k emulator's a7. The 68k resumes on a stack in low memory, and the next
     interrupt frame collides with low-memory globals.
- **Fix:** `NQDMisc` returns, with a log line, when the TVECT is 0. The acceleration hooks target SheepShaver's frame
  buffer, so nothing is lost while the offscreen driver draws. Every `CallMacOS` in `video.cpp` through a lazily found
  TVECT has the same weakness upstream.
- **Not a context-switch bug.** `HandleInterrupt`'s NanoKernel 1 paths (`sheepshaver_glue.cpp:960-1030`) were
  suspected and checked: under NanoKernel 2 the probe returns before them.

### What remains on this route

- ~~The display~~: solved the next day ([video](#the-video-and-sheepshavers-patches-probe-2026-12-02)).
- 9.2.2 (ROM file 8.8, NanoKernel 2.27) on the same route.
- The owner of ExpandMem `+0x294`; the CPU identity (the tree says G3 750, ProcessorInfo and `mfpvr` say G4 7400);
  translations other than identity.

## A DingusPPC oracle

DingusPPC runs Apple's ROM code from the reset vector, deterministically, so it shows what a real machine does at an
address the probe reaches. A local build (`compat-assets/oracle/`, read-only clone, hooks that log low memory and keep
a ring of PowerPC instructions until `DSErrCode` 10) gave:

| Machine in DingusPPC | ROM | 9.1 CD | 9.2.2 CD |
|---|---|---|---|
| `pmg3nw`, Blue & White G3 (no USB controller in its model) | 1 MB boot ROM + Mac OS ROM 6.1 | SysError 10 in the USB shim (above) | — |
| `pm9500`, PowerPC 604 | 9500 (TNT) | Finder | — |
| `pm9500`, PowerPC 750 | 9500 (TNT) | hangs in the ROM's start | — |
| `pmg3dt`, Beige G3 | Gossamer v3 (`78F57389`) | Finder | Finder |

The DingusPPC code is read, not copied; the oracle is a probe, not part of Okapia.

**A display node, as firmware makes it.** A dump of the Beige G3's RAM at the Finder shows its built-in ATI node in the
Name Registry, in creation order:
- **From Open Firmware and the card's FCode:** the PCI properties, then `width`, `height`, `depth`, `linebytes`,
  `device_type "display"`, `reg`, `assigned-addresses` and `AAPL,address` (the frame buffer).
- **Added by Mac OS:** the driver (69 KB), `driver-descriptor`, `driver-ptr` and `driver-ref` −50.
- **Apple's ATI ndrv has `driverRuntime` 6**, the same as SheepShaver's.
DingusPPC emulates real video chips (ATI Rage and Mach64, Apple's onboard ones) and runs the real drivers. A PCI card
therefore needs a dump of the card's ROM: without one, Open Firmware finds no FCode and Mac OS has no driver. Its Blue &
White G3 and its 9500 with a Rage Pro have no picture for that reason.

### Blue as a second oracle

Blue (`reference/Blue` at `a5096bf`, AGPL-3.0: read and run, never copied) builds with `make` on macOS. It boots Apple's
9.1 CD to the Finder in 2.4 s headless (`blue boot --headless --cdrom … --dump-ram`), with ROM 6.1 from the CD but its
own iMac tree and its own NanoKernel 2.
- **Its display** is a PCI node `/pci/display` with PCI identity, a 16 MB BAR0 on the frame buffer, `AAPL,address` and
  `address`, the VBL interrupt (22, with `AAPL,interrupt-*`), `width`/`height`/`depth`/`linebytes`, and its own ndrv
  (runtime 6). Mac OS installs it as `driver-ref` −52 and gives it the main GDevice; `/chosen` holds only `bootpath`.
- **Its trace shows which ROM code installs that driver**, at Ticks 188, before any startup disk is chosen:
  1. the start code at ROM+0x0B78 (`move.w #$2EB,d0; _ABEB`) leads to ROM+0x5BA40, the boot display-driver loader;
  2. the loader searches for `device_type "display"`, and installs and opens the node's own driver for every match
     without `driver-ref`, through `InstallDriverFromFragment` (ROM+0x65D50) and `CallNativeDriver` (ROM+0x646C0);
  3. nothing on that path tests `driverRuntime`.

## The System's `krnl` 0 on an Old World ROM

**On an Old World Mac the System brings NanoKernel 2.** The motherboard ROM holds the toolbox, the 68k emulator and a
version 1 kernel; from 8.6 on, `boot` 3 loads `krnl` 0 from the System file and swaps it in
(`NKReplacementInit`, which takes the old kernel's data through `sprg0`). The "Mac OS ROM" file is not used there.

| System | `krnl` 0 | NanoKernel | Size |
|---|---|---|---|
| 9.1 | from the CD's System | 2.21 | 95 968 bytes |
| 9.2.2 | from the CD's System | 2.27 | 104 768 bytes |

Same versions as the CDs' ROM files (6.1, 8.8). SheepShaver removes the swap: its resource patch turns the
`GetResource('krnl')` in `boot` 3 into no-ops ("Don't replace nanokernel", `SheepShaver/src/rsrc_patches.cpp:156-160`).

**A cold start of NanoKernel 2 on the 9500's ROM** (probe): `krnl` 0 of 9.1 laid over the ROM's kernel at `+0x310000`
and entered by its builtin init, with no handover from version 1.
- **The ROM's ConfigInfo is enough.** Every field the builtin init reads is filled in the 9500's ROM (page map, segment
  maps, BATs, low-memory init), where ROM 6.1's record leaves them to the Trampoline. Interrupt handler kind 2 (TNT).
- **NanoKernel 2.21 comes up** ("Hello from the builtin multitasking NanoKernel. Version: 0221") and runs the 9500's
  68k start, once the VIA's interrupt is unmasked in a Grand Central register model (probe-grade glue).
- **9.1 picks the CD, then SysError 12 at Ticks ≈ 130**, before `boot` 3 ends: MPLibrary calls trap `$AA6B`, which
  nothing has installed yet. Who installs it on a real 9500 is the next question; the oracle can show it.

## The video, and SheepShaver's patches (probe, 2026-12-02)

**9.1 reaches the Finder on SheepShaver's own video driver**: the main GDevice is `Display_Video_Apple_Sheep` on
SheepShaver's frame buffer, 1280×800 at 16 bits per pixel, in about 40 runs since. The work took three steps.
Inventory, runs and diffs: `compat-assets/probes-os9/nk2-loader-design.md` (sections from "SheepShaver's video driver
under NK2" on) and `runs/patch-inventory-2026-12-02.txt`.

### What did not work, and why

- **SheepShaver's video node was there, in a second tree.** The ROM had imported the grafted tree before SheepShaver's
  Name Registry hook ran. `RegistryCStrEntryCreate(0, "Devices:device-tree")` then made a sibling with the same name
  instead of failing (`SheepShaver/src/name_registry.cpp:84-350`).
- **A display node shaped like the Beige's or Blue's**, put in the fake Open Firmware, was accepted, but its driver was
  never installed either.
- **Forcing `driverRuntime` from 6 to 7** got the driver loaded by another ROM loader. It is not how a real Mac does
  it, since Apple's own display drivers have 6 too, and it was dropped.

### The cause: one patch replaced the ROM's driver installer

`rom_patches.cpp:2177`, "Patch driver install routine", looks for `_NewPtr,Sys,Clear; move.l a0,UTableBase; rts` (the
end of the routine that allocates the unit table) and writes `EMUL_OP_INSTALL_DRIVERS; rts` 8 bytes after it.
- **On ROM 6.1 that address, ROM+0x9FE, is the first instruction of the ROM's own driver installer.** It is also the
  only way into the start code at ROM+0x0B78, and so into the display loader at ROM+0x5BA40 that the Blue trace shows.
  Replacing it installs SheepShaver's drivers but drops the display driver's installation.
- **The patch should not have applied at all.** Its window is 0xB00–0xD00; on 6.1 the signature is at 0x9F6, and only
  the probe's tolerant search found it there.
- **The fix in the probe runs both installers.** A 16-byte stub runs `EMUL_OP_INSTALL_DRIVERS`, then the two
  instructions it displaced, then returns into Apple's routine. The ROM's loader then finds SheepShaver's video node
  and opens its driver at Ticks 140 (Blue: 188).

### Inventory: apply a patch only if we know what it does and need it

Every SheepShaver patch on this route was logged: its search, where it lands on ROM 6.1, and each byte range it writes,
with the bytes before and after (1 854 ranges). Each patch was then switched off alone, in groups, and all the
unneeded ones together, in runs of 200 s that must reach the Finder with the picture.
- **15 searches miss on ROM 6.1 and write nothing.**
- **Not needed to boot, removed together:**
  - 28 ROM patch sites: among them the jump-table relocation (1 696 ranges), UniversalInfo, the Time Manager, the VIA
    interrupt handler (dead under NanoKernel 2, where OP_IRQ never runs), the clipboard, serial, PowerOff, and the
    hardware avoidance for RESET, NVRAM, SCC, caches, Cuda and the ADB wait;
  - 4 resource patches: `gpch` 999, `nsrd` 1, `sift`, `thng`.
- **Needed, each with the failure seen without it** (lines in Okapia's tree):

| Patch | `rom_patches.cpp` | Without it |
|---|---|---|
| The 68k emulator's kernel calls (`twi` overwritten) | 1062 | hangs at Ticks 0 |
| One of the three VIA initialisations via UniversalInfo | 1572 (the second of its three searches) | hangs at Ticks 0 |
| SysZone at the start of Mac RAM | 1786 | DSErrCode 20011 at Ticks 0 |
| Name Registry hook | 2039 | no video, no Finder |
| SCSI Manager (three sites; one proven alone) | 2048, 2076 | stalls at Ticks 2076; SysError 12 as a group |
| `vCheckLoad`, which carries the resource patches | 2125 | no Finder |
| SheepShaver's drivers (disk, CD…) | 2141 | no Finder |
| The driver installer, in the form that runs both | 2177 | video but no Finder |
| ADBOp | 2205 | no Finder |
| Egret Manager | 2230 | hangs at Ticks 0 |
| NVRAM routines → SheepShaver's XPRAM (added back later the same day) | 1610 | boots, but PRAM reads blank and is never saved: a 25 s startup-disk wait at every boot ([below](#the-25-s-startup-disk-wait)) |
| Resources `boot` 3 (the `krnl` no-op, the boot stack), `citt` 45, `ltlk` 0 (AppleTalk) | `rsrc_patches.cpp` | SysError 3, stall at Ticks ≈ 3475, SysError 4 |

- **Not checked yet**, because the runs are headless: shutdown, a change of resolution in Monitors, the clipboard,
  serial ports, Time Manager accuracy.

## 9.1 in use: input, power, sound, startup disk (probe, 2026-12-02)

The probe's card became a Mac one can use, in a window on the desktop host. Each item below was proven by a scripted
headless run, then by the user's hands: a 9.1 installed from its CD onto an empty 300 MB disk, booted from that disk.
Runs, logs and screenshots: `compat-assets/probes-os9/runs/card-use-2026-12-02.txt`, design notes sections from
"Step: using the card" on.

### Input: a VBL task does `OP_IRQ`'s work

Under NanoKernel 2, SheepShaver's level-1 interrupt routine (`OP_IRQ`, `SheepShaver/src/emul_op.cpp:312-352`) never
runs, and everything hung from it stops: ADB (mouse and keyboard), the video VBL, disk and CD polling, sound, serial,
Ethernet. The probe installs, with `_VInstall`, a 60 Hz VBL task whose code calls an EMUL_OP marked `'OKVB'`. The hook
does `OP_IRQ`'s work in the Mac's own interrupt context. A nested VBL from the timebase hook and a stub in the level-1
vector were tried first: the first hangs the boot, the second is never called.

### Shut Down and Restart: Cuda's power commands

9.1 never calls `_PowerOff` here. It sends Cuda pseudo-commands through `_EgretDispatch` (A092): 0x0A to power
down, 0x11 to restart. SheepShaver's "Disable Egret Manager" (`rom_patches.cpp:2230`) answers every call noErr and does
nothing, so the Mac waited for a power cut. The probe routes that answer through a hook:
- power down → `QuitEmulator()`, Okapia's normal stop (disk closed);
- restart → the same, then a fresh start of the program (chime, firmware window, Option for the boot menu).

A restart in place is not possible: the kernel was started from a grafted image and needs a cold start. About forty
other Cuda commands at boot (PRAM, time) still get an empty answer.

### Sound: 9.1's own driver on a modelled Burgundy

- **SheepShaver's trick does not apply.** It renames the System's generic sound output component (`sdev/sing`) to
  `awgc` and replaces its code (`rsrc_patches.cpp:491-520`). 9.1 has its own `sdev/awgc`, and its Audio extension
  unregisters the System's copy at startup and installs a hardware set (`sdev`, `sind`, `soph` `awgc`) that drives the
  chip through DBDMA.
- **Both oracles play 9.1's sound through Apple's driver on a modelled chip.**
  - Blue models a Burgundy codec behind `mac-io/davbus/sound` (`src/bootinfo.c:360-390`). At startup 9.1 makes 371
    codec register writes and runs the output DBDMA channel.
  - DingusPPC models a Screamer on its Beige G3 and a Burgundy on its B&W G3. On the Beige, 9.1 programs the codec,
    the amplifier over I2C and the output channel.
  - The probe's tree had no sound node, so 9.1 found no hardware.
- **The probe's model.**
  - A `davbus@14000` node with its `sound` child, as Apple's Open Firmware 3.1.1f4 builds it on DingusPPC's B&W G3
    (`compatible "burgundy\0awacs"`, `model "343S0177"`).
  - The codec's registers, and the output and input DBDMA channels, served from the guest's accesses and the host
    clock, into Okapia's audio output.
  - 9.1 loads `.DAVAudio` and `.AppleSoundInput` on them.
  - One Trampoline fault had to be corrected: it gives mac-io's children a wrong `AAPL,address` base (0xD4C0135E +
    `reg`). It was rewritten for davbus only; root cause not found.
- **Choppy, then whole.** The first beeps were complete but choppy. A profile showed the guest at 8–14 MIPS, the
  emulation thread spending about 80 % in `getenv()`: the probe's diagnostic switches were tested on every block. With
  them cached, the interpreter runs 100–177 MIPS, and alert beeps play whole, in real time (243 ms runs, no gap over
  2 ms).
- **Sound stopped for good after an underrun, fixed the same day.** The Heathrow model dropped a DMA interrupt once
  the dispatcher had looked at it, and the dispatcher sometimes looked without calling the handler. Two half-buffer
  interrupts lost, the ring ran into its end STOP and the driver, still waiting for them, never restarted it. A DMA
  interrupt now stays pending until the handler's CLEAR names its bit (`PROBE_SND_IRQACK=1`); SndTest plays to the end
  in 3 runs out of 3, where it froze in 4 out of 4.

### The 25 s startup-disk wait

Every boot on this route waited 25 s in ROM 6.1's Start Manager. There were two waits, and each needed its own fix:
- **`WaitForPollDrive`** (68k ROM+0x38E0). It returns at once when PRAM says not to wait (byte $01, bit 7);
  otherwise it polls the ROM's SCSI Manager until the timeout (PRAM 0 means 25 s). SheepShaver's "Replace NVRAM
  routines" patch (`rom_patches.cpp:1610`) had been removed from the allowlist as "not needed to boot". Without it,
  PRAM reads blank and never persists. With it, SheepShaver's default XPRAM already says "don't wait".
- **The search loop.** It accepts only the drive 9.1's StartLib matches to Open Firmware's `/chosen bootpath`, until
  the same timeout. StartLib asks each driver DriverGestalt `nmrg` (its node's RegEntryID), `intf`, `dvrf` (the unit)
  and `ofpt` (the partition). Blue answers them and documents why (`src/disk.c:546-570`, `src/bootinfo.c:440-465`).
  The probe's bootpath named a node that did not exist.
  - The probe now adds `okapia,cd@3` and `okapia,disk@4` under PCI, with a compatible no Apple driver claims. It points
    `bootpath` and `boot-device` at the one Okapia boots, with the CD's partition map entry 9, as on a real B&W G3:
    `…/mac-io@5/ata-3@20000/disk@0:9,\\:tbxi`, read from DingusPPC.
  - SheepShaver's disk and CD drivers answer the four selectors, with `intf` = `scsi` as in Blue.
  - The real ATA names were not used: they would wake 9.1's ATA driver on a chip nobody models.

StartLib now matches at Ticks 48 instead of 1527. The CD reaches the Finder in 20 s instead of 40, the installed disk
in 40 s instead of 70 (interpreter, the probe's runs on a loaded host; the table below was measured separately).

## Speed: the JIT and a fast start (experiments, 2026-12-02)

A separate session put the `jit-ppc` translator under this route: `jit-ppc` with the probe's diffs and the
adaptations below, in a worktree, not committed. Write-up: design notes, "PowerPC JIT on this route" and following.
Diffs: `compat-assets/probes-os9/nk2-jit/`.

- **What the translator had to learn.**
  - Mac RAM seen at address 0, and a second direct window for the ROM and the frame buffer.
  - Every store outside RAM goes through the probe's device functions: Heathrow, Burgundy, DBDMA, VIA.
  - `rfi`, `mtmsr`, `sc`, `tw`/`twi` (the NanoKernel calls) and the probe's opcodes end the block through the probe's
    handlers. The jit-ppc series decoded `tw`/`twi` as ordinary instructions, which would run past a NanoKernel call.
- **The translator is not where the boot time goes.** Translating and linking cost 0.4 s of CPU to the Finder, 3–5 %
  of the boot; the ROM's share is a quarter of that. A persistent cache of translated ROM code would save at most
  0.1 s.
  - The table held 32 768 blocks against about 92 000 formed by a 9.1 boot, so 37–42 % of translations were redone
    after flushes. At 131 072 blocks there are no flushes, and translation drops to 0.19 s. The cost is about 90 MB
    of host memory instead of 25.
  - Blocks average 7.7 instructions against Blue's 10.4. 74 % end on an unconditional `b`.
- **The boot waits on the clock.** Under the JIT the guest runs 2.0–2.45 G instructions per second in tight loops,
  above Blue's 1.2 G. Yet it executes 6.4 G instructions to reach a point the interpreter reaches with 1.5 G: the
  rest is spinning until timers expire.
- **Blue's answer is its clock**, not its translator. From power-on until the Finder idles, guest time runs 10× the
  host's (`src/nk.c:1966-2200`).
  - The prototype `guest_clock` does the same in Okapia's own layer. Every guest clock already reads one host counter
    through Okapia's code: the timebase (`GetTicks_usec`), `Microseconds`, the Time Manager, the 60 Hz and 1 Hz ticks,
    and the rate at which the CPU takes interrupts. The date stays on the host's real clock.
  - It ends when the Finder idles, at the first input, after a time limit, and never while sound plays. Opt-in,
    `OKAPIA_FASTSTART=10`.

| Time to the Finder (M3, headless) | JIT, fast start | JIT | Interpreter, fast start | Interpreter |
|---|---|---|---|---|
| 9.1, installed disk | **9 s** | 14 s | 26 s | 29 s |
| 9.1, CD | **4 s** | 9 s | 14 s | 20 s |
| 7.6.1, 9500 ROM (NanoKernel 1), first idle | 3.2 s | 4.0 s | 15.7 s | 11.3 s |

- **After a fast start**, all of these behaved as without one:
  - the keyboard, three whole beeps, Shut Down, Restart (fast start again), the shared folder;
  - the menu bar's clock, which showed the real time with Ticks 60 s ahead;
  - the boot-time calibrations, identical with and without.
- **On NanoKernel 1 it does not pay**: little gain with the JIT, and the interpreter slows down, taking ten times the
  interrupts for the same work.
- **Its known risk**: a program that times itself before the fast start ends sees a clock running 10× too fast. On the
  7.6.1 image, a benchmark in Startup Items kept the Finder from idling until the time limit.

## 9.2.2 on ROM 6.1 (one try)

The 9.2.2 retail CD on the 9.1 card's configuration, with 9.1's ROM file 6.1 (NanoKernel 2.21): the chime, "Mac OS
9.2", the extension parade, then a **Segment Loader error** (SysError 15) after four icons. The CD carries its own
ROM file, 8.8 (file version 8.8f1, NanoKernel 2.27), which is what a real Mac would load. Running it needs the
Trampoline run and the graft for that file: [next section](#922-on-its-own-rom-file-88-probe-2026-12-02). Evidence: `compat-assets/probes-os9/runs/os922-rom61-*`.

## 9.2.2 on its own ROM file 8.8 (probe, 2026-12-02)

The 9.2.2 Update CD's file is version 8.8f1, byte-identical to the collection's `nw-8.8.rom`. Apple's Trampoline from
that file passes on the fake Open Firmware once the probe reads its other payload form (uncompressed parcels,
`AAPL,toolbox-parcels`, where 6.1 has an LZSS image). NanoKernel 2.27 then greets, builds its address spaces, hands
over to the 68k emulator, and loops. Five walls followed; none needed bisecting SheepShaver's patches, each was named by
reading what the failing code expected, and each was a probe assumption written for 6.1 and 2.21:

1. **The kernel bank was one page short.** `InitBuiltin` sizes the kernel's reserved area from the RAM size plus a
   constant, `ori r10,r10,0xb001` in 2.21, `0xc001` in 2.27, then searches the banks backwards for one that holds it.
   The probe's bank was exactly 2.21's size, so 2.27 fell back to the top of the RAM bank: its system context was
   elsewhere, and `ReturnFromException` resumed the emulator's entry forever.
2. **ConfigInfo's LowMemInit list moved** (`+0xb0`: 0xfd4 in 6.1, 0xff4 in 8.8). The probe wrote the 68k reset vector
   at a fixed offset; it now walks the list and sets key 4.
3. **The InfoRecord page lives in the IRP under 2.27**, not in the kernel data page. The 68k start code looks for
   HWInfo's 'Hnfo' there before it takes the New World path.
4. **The USB shim hook was keyed to 6.1's addresses.** The shims' PEF containers are now found by name
   (`USBShimKeyboard`, `USBShimMouse`) and the do-nothing routine by its bytes (`7000 4e75`).
5. **A G3 thermal sensor, then a CPU plug-in's nap.** An extension polls THRM1 for a reading kpx never gave; it now
   answers a steady 45 °C. After the Finder, the idle task naps with `mtmsr` (POW and EE) and `b *`; kpx checked for
   interrupts only when EE rose, so it never woke. `mtmsr` now also checks when POW is set.

Then the Finder, about 21 s after launch, headless, with mouse, keyboard, Shut Down, Restart, the shared folder and
sound. The sixth wall was sound: the Trampoline gave mac-io's children another wrong base than under 6.1, which led to
its root cause (below).

## The route adapts to the startup volume (probe, 2026-12-02)

Until then the probe carried a frozen ROM file, frozen Trampoline products and a list of SheepShaver patch sites by
source line, all made for 6.1. Behind `PROBE_LIVE=1` and `PROBE_PATCH_BYNAME=1` it now does what a New World Mac's
firmware does, at each start of the PowerPC engine (`kernel_ppc.cpp`, `ProbeLiveGraft`):

1. **The startup volume**: the CD or disk the boot menu chose.
2. **Its ROM file**: the file of type `tbxi` in the blessed folder, whatever its name, read with libhfs on HFS volumes
   and with a small HFS+ reader on HFS+ ones (an installed 9.1 disk is HFS+ inside an HFS wrapper, where libhfs sees
   only the wrapper's placeholder files).
3. **The boot device**: the first `Apple_HFS` entry of the partition map (9.1 CD: 9, 9.2.2 CD: 8, a plain disk: none).
4. **The cache key**: FNV-1a over the ROM file, plus the boot device, the RAM size and the version of the fake
   tree. `probe-cache/` on the card held the decoded ROM and the products (`trampoline-cache/` since 2026-12-06).
5. **The Trampoline stage**, when nothing is cached: until 2026-12-07 the same executable, in a child process, on a
   throwaway copy of the card (2.3 s); since then in the engine's own process before `InitAll`, on a CPU of its own
   (0.3 s on the desktop, 8 s under QEMU, [on the Pi](nk2-on-pi.md)). It stops at the NanoKernel's entry and writes the
   three regions the graft reads, one compact file of 0x182000 bytes (0.02 s when cached).
   A ROM file with NanoKernel 1 skips the stage and takes SheepShaver's own route.

**What differs between kernels is read from the kernel, not from a table of versions:**

| adaptation | read from | 6.1 / NK 2.21 | 8.8 / NK 2.27 |
|---|---|---|---|
| the kernel bank, exactly the kernel's area | `InitBuiltin`'s constant and HTAB shift, found by their neighbours | `0xb001` | `0xc001`; 2.11/2.13 shift `0x00ff`, not `0x01ff` |
| the 68k reset vector | ConfigInfo+0xb0, key 4 of the list | CI+0xfd4 | CI+0xff4 |
| the InfoRecord page | the kernel's `EWA.PA_IRP` (KDP − 0x20), at each use | 0: the KDP page | the IRP |
| the USB shim hook | the shims' PEF names, a `7000 4e75` | +0x22d5c0 | +0x224c80 |

A bank larger than the kernel's area is not harmless: 9.1 stops at once when the pages below it become RAM the probe
does not model. Hence "exactly". A version gate was tried first and failed at once: NanoKernel 2.24 (ROM 7.9.1)
already keeps the InfoRecord in the IRP.

**The mac-io base, at its root.** The wrong `AAPL,address` of every mac-io child (0xD4C0135E + `reg` from 6.1's
Trampoline, 0xFD55FC20 + `reg` from 8.8's) came from the fake tree: its `mac-io` node had a `reg` with the
config-space entry only and absolute `ranges`. Apple's firmware publishes the BAR in `reg`, BAR-relative `ranges` and
the BAR's place in `assigned-addresses`. With that shape the Trampoline computes every child's address itself, and the
post-fixes are gone.

**SheepShaver's patches by name** (`rom_patches.cpp`, `probe_patch_names[]`). Every search and write site of
SheepShaver's patcher has a name, a purpose, a window of the ROM where a New World match is believable, and its fate on
this route: kept, or its bytes restored. A match outside its window is refused. The list is the same from 6.1 to
10.2.1, where the line lists had to be redone per ROM; on 6.1 and 8.8 it restores the same sites as they did. A refused
site must write nowhere: SheepShaver derives addresses from what a search returned, and an empty result once sent its
writes at random.

**The matrix** (each volume with its own file and with others forced, 60 s headless runs; superseded by the
[matrix of 2026-12-05](#the-rom-and-system-matrix-the-retail-installers-probe-2026-12-05-to-06)):

| volume | ROM files that reach the Finder | the others |
|---|---|---|
| 9.1 CD and installed 9.1 disk | **6.1, its own** | 6.7.1 to 10.2.1: "unimplemented trap" after "Welcome to Mac OS"; 2.5.1, 3.8: black |
| 9.2.2 CD | **8.8, its own**; 8.9.1, 9.0.1, 9.6.1, 10.2.1 | 6.1 to 8.6.1: Segment Loader error after four extension icons; 3.8: black |
| any | | 1.1 (NanoKernel 1): SheepShaver's route, and "This startup disk will not work on this Macintosh model", as on real hardware |

Every volume boots with its own file, and 9.2.2 with every file of its generation and later. The failures are pairs
a real Mac never meets: it always loads the startup volume's own file. Files 2.5.1 and 3.8 (NanoKernels 2.11 and 2.13,
the 8.6 and 9.0 generation) now get their kernel at the right place, but 28 of SheepShaver's sites fall outside the
9.x windows; measuring windows for that generation needs a volume of that generation.

**9.2.2's second start.** After a first start, 9.2.2 stopped before the Finder, its desktop drawn. The cause is the
display mode Mac OS saves in PRAM ($80–$8A, 1280×800 in millions of colours): opened in that mode from the start,
9.2.2 stops; a first start opens at 640×480 and switches after the Finder. `PROBE_XPRAM_NOVIDEO=1` forgets that mode
at each start. Root cause not chased.

## Sound, the display, the G4, Restart, 256 MB (probe, 2026-12-03)

- **9.2.2 froze at its first sound after the Finder: HWInfo+0xa8 was left 0.** ROM 8.8's 68k interrupt dispatcher
  looks up each source in an interrupt group table at `[HWInfo+0xa8]`; the probe builds its own HWInfo and had not
  copied that pointer. Until the Finder an unrelated low-memory byte happened to send the dispatcher down the classic
  path; an extension then changed it, the dispatcher took a "cascaded" entry made of cursor bits, called no handler and
  looped. The table is now copied from the Trampoline's products. 6.1's Trampoline leaves that field 0, so 9.1 is
  unchanged. Three whole beeps where every run froze before.
- **9.1's short holes: no lead in the host's queue.** The model handed the host frames just in time, and SDL pulls
  1024-frame buffers: the first pull after a start found less than one and played silence for the rest. Each sound
  now starts with up to 30 ms of silence queued (`PROBE_SND_LEAD_MS`): 9 alerts out of 9 whole, no hole.
  Superseded on 2026-12-05: the lead is 90 ms, and the holes that remained had another cause
  ([sound whole](#mac-os-90-on-rom-files-30-and-37-sound-whole-the-installers-probe-2026-12-04-to-05)).
- **9.2.2's menus torn at 32 bits per pixel: kpx's AltiVec.** 9.2.2's anti-aliased text blender is AltiVec code, and
  kpx's vector routines wrote vD element by element while still reading a source that vD may name (`vmrghb v17,v0,v17`):
  the text colour came out black, and white text on a highlight was blended toward black. Each affected routine now
  builds its result aside (patch 0045, for upstream too; jit-test's AltiVec vectors cover it). See [AltiVec](#altivec).
- **The G4 at 1 GHz.** PVR 0x000c0000 (MPC7400), and `CPUClockSpeed` and the fake tree's cpu node say 1 GHz. It is a
  label for Gestalt and Apple System Profiler: the Mac's clocks follow the timebase, unchanged.
- **Restart back to the boot menu.** On SheepShaver's route `ether_reset` shows the boot menu during the Mac's own
  reset. This route restarts on Cuda's restart command instead, so the desktop host's next process now opens the menu
  itself (`OKAPIA_REBOOT_TO_MENU`).
- **Any Mac RAM size up to 256 MB.** NanoKernel 2 sizes its HTAB from the RAM: 2 MB up to 256 MB, 4 MB above, and 256 MB
  plus the kernel's area is above. The kernel bank is now `[0x68fb0000, 0x69400000)`, so the kernel data stay at
  0x68ffe000. With 256 MB the Trampoline puts the device tree at 0x0ab00000, not 0x05600000: the stage finds it through
  ConfigInfo's page map. About This Computer shows 256 MB.

## Mac OS 9.0 on ROM files 3.0 and 3.7, sound whole, the installers (probe, 2026-12-04 to 05)

- **The two 9.0 volumes carry ROM files 3.0 and 3.7, NanoKernels 2.11 and 2.13**, older than any the route had met
  (2.21 to 2.28). The CD, whose image was named "Mac OS 9.0.4" until 2026-12-06, holds Mac OS 9.0 and its own 3.0;
  the disk holds 9.0 too, with 3.7, the 9.0.4 CD's file. Two assumptions written for 2.21 failed on them:
  - **The PIH's level table.** The Heathrow graft found the primary interrupt handler's load of its 68k level table
    (`lis rX,0; ori rX,rX,0x3f60`) through r25, which 2.21 and 2.27 use; 2.11 and 2.13 use r5. Without the graft 9.0
    read its levels from physical `0x3f60` and played nothing after the chime. The search now takes any register.
  - **A software interrupt taken from native code.** The 9.0 CD's USBServicesLib waits 600 Ticks for a hub, in a
    `TickCount` loop of native code. The Time Manager's software interrupt arrives as `cr2lt` plus a word in the
    emulator's ECB; 2.11's emulator, entered for an interrupt while blue runs native code, tests `cr2eq` only, so Ticks
    stopped for good. 2.21's emulator adds `cror cr7eq,cr7eq,cr2lt`: Apple's own fix. A stub in the emulator's free
    tail tests the ECB word (`PROBE_NO_EMU_SWI` keeps the ROM as it is). The patch is defined at the end of
    `rom_patches.cpp` and called on an existing line, because the by-name patch list keys its sites by `__LINE__`:
    moving a line above it gave SysError 25 on that CD.
- **Result.** The 9.0 CD reaches its Finder in about 12 s and its installer runs; the 9.0 disk boots on its 3.7. 8.5, 8.6, 9.1 and 9.2.2 are unchanged: neither fix matches their files.
- **The CD as a startup device.** StartLib matches the boot path against the CD only if the CD driver answers its
  DriverGestalt (`nmrg`, `dvrf`, `ofpt`), which it does with `PROBE_BOOTDEV_CD` set. Without it 9.1 and 9.2.2 waited
  about 20 s on a question-mark floppy; with it they reach the Finder in 7.5 s.
- **The installers' activeTime race** (macemu 0047). The Process Manager charges whole Ticks at each switch, and Mac OS
  Install waits until its engine's `processActiveTime` is above 0. On a fast machine a switch charges 0, and the
  installer waits forever at ColorSync's "Customized Installation…", which the JIT made reproducible. 8.5, 8.6 and 9.0
  carry the accounting in 68k (`scod` −16465, the A5 global at −$4A8, −$57E on 9.0): the patch masks that offset.
  From 9.1 on it is native PowerPC, run in place from RAM (9.1's System file, 9.2.2's ROM file), with no resource to
  patch: at the first idle of each start the same 12 words are found in RAM and rewritten into "charge the Ticks since
  the switch, and at least 1". With it, 9.1's installer runs to the end, and 9.2.2's runs until the volume is full.
- **Sound whole** (2026-12-05). On CoreAudio the probe's output had 16 to 34 holes a run at a 30 ms lead, and
  synchronous sounds lost 22 ms every other buffer; 9.0 came out in pieces. The DBDMA model was serviced from a filter
  that let one call in 64 through, written for a call per instruction; the interrupt check calls it about 1000 times a
  second, so the DMA advanced only at the 60 Hz VBL, in bursts of 12 to 17 ms. That overran 9.0's 24 ms ring past both
  half-ring interrupts, which coalesced, and the DMA met an unflipped STOP. Without the filter, 9.0, 9.1 and 9.2.2 play
  test tones with no gap and boot as fast. The lead is now 90 ms (holes in a 75 s test: about 40 with none, 1 or 2 at
  30, none at 90), and the interrupt acknowledgement stays. `PROBE_SND_TRACE` prints the DMA's timeline.
- **Interrupts SheepShaver cannot take yet** (macemu 0048). `TriggerInterrupt()` is an edge: `HandleInterrupt()` does
  nothing while an interrupt is nested, and nothing offered it again, so a tick merged into the next: Ticks ran about
  15 % slow on 8.6 under load. The three paths that drop it now keep it pending: 61 Ticks a second, against 41 before.
- **8.5 and 8.6 on their own New World file.** On SheepShaver's route a volume's own file (8.5 on 1.1.2, 8.6 on 1.4)
  starts under the iMac identity it was made for, its sound whole without a lead.
- **9.0 on the TNT file** boots too, with 9.0's own native output component handed to SheepShaver's sifter
  (`PROBE_AWGC_SHEEP`), and plays the tones whole: a fallback, not the route.

## The ROM and System matrix, the retail installers (probe, 2026-12-05 to 06)

The question before merging: does the route meet a System with a ROM file it was never tried on, and fail? A ROM file
goes with its System (the user's reading): each installer puts its CD's file, and from the next major version on, that
version's file replaces the one a machine shipped with. A file without its System tests the interface between them,
not a Mac anyone met. So the answer is the installers' table below; the matrix behind it (46 files, the 44 of
MacROMan's New World set, a damaged 1.2.1 and the TNT file, against 12 volumes: 552 headless runs, JIT on, each file
forced through the volume's own path with `PROBE_LIVE_ROM`) leaves three conclusions. Cell by cell, with screenshots
and scripts: `compat-assets/probes-os9/runs/matrix-2026-12-05/`.

- **Every volume starts on its own file**, and every disk a retail installer makes starts on the file it was given.
- **Mac OS refuses most foreign pairs itself**, as on a real Mac: "This startup disk will not work on this Macintosh
  model. Use the latest Installer to update this disk for this model." 8.5 refuses every version 2 file, 9.1 and 9.2.2
  every version 1 file and every file older than their own generation. A damaged file is not loaded ("Unsupported ROM
  type").
- **Where Okapia, not Mac OS, fails**, all on pairs no installer makes; the 34 such failures among the pairs the user
  listed give the same verdict on the interpreter, so the translator plays no part:
  - **Kernel 2.05 (files 1.7.1 and 1.8.1) starts no System**: Ticks stay 0, with accesses outside the RAM at
    `0x3D3D3D4F`. The oldest kernel the route had met was 2.11.
  - **8.6 on any version 2 file** hangs or stops instead of refusing it.
  - **9.1, and 9.0, on 6.7.1 and later**: "unimplemented trap" after "Welcome to Mac OS". Not the five traps the route
    stubs, which are the same on 6.1. Only 9.1 on 6.7.1 to 7.9.1 matches Macs sold with 9.1, and those came with their
    own restore CDs, not the retail one.
  - **The 9.2.2 CD on 6.1 to 8.7**: a Segment Loader error, while the same System installed starts on 6.1 to 10.2.1.

  A user meets these only when a volume has no file and `romppc` names a version 2 one. Replaying the Open Firmware
  boot script's checks would turn them into the refusal a real Mac gives ([open questions](#open-questions)). The
  patch sites outside the New World windows are not the cause: `init-resources` is refused on working pairs too.

**The retail installers, end to end.** Each CD was started with a blank 1 GB HFS volume (`hfs_format`). The installer
was driven by scripted clicks and Return keys (`--mac-at`, `--mac-button`, `--keys`, the screen checked by OCR at each
step): recommended installation, license accepted, JIT on. The run was stopped after "The installation process has
finished". The next start repaired the volume (`hfsrepair`) and reached the Mac OS Setup Assistant.

| CD | Program | "Mac OS ROM" it installs | Installed disk |
|---|---|---|---|
| 8.5 | Mac OS Install (Worldwide English) | 1.1.2, the CD's | Finder at 3.8 s, SheepShaver's route |
| 8.6 ("Internal Edition") | Install Mac OS 8.6 | 1.4, the CD's | Finder at 8.8 s, SheepShaver's route |
| 9.0 (image named "9.0.4") | Mac OS 9 Install | 3.0, the CD's | Finder at 13.1 s, kernel 2.11 |
| 9.1 | Mac OS Install | 6.1, the CD's | Finder at 12.1 s, kernel 2.21 |
| 9.2.2 | Install Mac OS 9.2.1, then Update to Mac OS 9.2.2 | 8.6.1, then **8.7**; the CD itself starts on 8.8 | Finder at 13.8 s, kernel 2.27 |

The copy takes 2 to 3 minutes for each. The workspace's "Mac OS 9.2.2.dsk", which carries 8.7, is such an install. The
9.0 CD's window holds an alias named "Mac OS 9.0.4 Update Install", the likely source of the image's name.

## The MMU question

| Who | NanoKernel | Guest MMU | 9.1–9.2.2 |
|---|---|---|---|
| Classic (Mac OS X 10.0–10.4) | replaced by a user-space PseudoKernel in TruBlueEnvironment | none: Mach owns it | yes |
| Blue (mcbridet/Blue) | replaced, both versions, natively | none, identity mapping | 9.1 at the Finder (run here, 2026-12-02); MacOS9Lives 9.2.2 reported |
| Mac-on-Linux | Apple's | virtualised (SDR1, BATs, hash table writes intercepted) | yes |
| QEMU, DingusPPC | Apple's, from firmware | emulated | yes; Infinite Mac starts 9.1 and 9.2.2 on DingusPPC |
| SheepShaver | Apple's version 1, patched | none, V = P | no |
| Okapia's probe (2026-12-01) | Apple's 2.21 from ROM 6.1, one routine replaced; Apple's Trampoline behind a fake Open Firmware; a Heathrow interrupt model | none, V = P | 9.1 to `boot` 3, then every ROM-start library |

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

Since 2026-12-04 9.0 starts on ROM files 3.0 and 3.7 through the probe's route
([above](#mac-os-90-on-rom-files-30-and-37-sound-whole-the-installers-probe-2026-12-04-to-05)); what follows is about
SheepShaver's route.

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
- **Mac OS 9.2.2 does use it**, without any application asking: its anti-aliased text blender is AltiVec code. That is
  how a kpx bug from 2004 showed: results written into vD while vD was still a source
  ([2026-12-03](#sound-the-display-the-g4-restart-256-mb-probe-2026-12-03), patch 0045).

## Which ROM file for which System

Recorded 2026-12-01, from the user's questions; partly checked, partly to test.

**Two floors.**
- **Any New World file needs Mac OS 8.1 or later**, version 1 kernels included: the New World Macs started with the
  iMac under 8.1, and earlier Systems do not know them. SheepShaver enforces it: `OP_CHECK_SYSV` returns
  `dsOldSystem` below 8.1 with a New World file (`SheepShaver/src/emul_op.cpp:425-432`, `7cc1bbc7`, 2005). Below 8.1
  the TNT file (NanoKernel 1) stays the only route.
- **Files with a version 2 kernel shipped from Mac OS 8.6 on** (1.7.1, the PCI G4 of 1999). Each file was made for the
  Systems it shipped with. A later file mostly does not start an earlier System: 9.2.2 starts on 6.1 to 10.2.1, but
  8.6, 9.0 and 9.1 stop on later files ([matrix](#the-rom-and-system-matrix-the-retail-installers-probe-2026-12-05-to-06)).
- **The kernel is not the limit.** Version 2 keeps version 1's interface for the 68k emulator and the blue task, which
  is how 8.6 to 9.x swapped it in on Old World Macs (`krnl` 0, loaded from `boot` 3:
  `reference/powermac-rom/NanoKernel/NKInit.s:14`). The pairing of ROM file and System is what limits.

**The files on the CDs** (extracted with `hfsx`, matched by checksum against the 44 files):

| CD | "Mac OS ROM" file | NanoKernel | The file its installer puts on the disk |
|---|---|---|---|
| Mac OS 8.1 (French retail) | none | | |
| Apple's Mac OS 8.5 | 1.1.2 | 1 | 1.1.2 |
| Apple's Mac OS 8.6 | 1.4 | 1 | 1.4 |
| Apple's Mac OS 9.0 | 3.0 | 2.11 | 3.0 |
| Apple's Mac OS 9.1 | 6.1 | 2.21 | 6.1 |
| Apple's Mac OS 9.2.2 | **8.8** | **2.27** | 8.6.1 (9.2.1), then 8.7 (the 9.2.2 update) |

So Apple's own 9.2.2 needs a 2.27 kernel, not 2.28: 10.2.1 (2.28) came with later machines' CDs, and is the file
MacOS9Lives and Blue use.

**Starting the System's own file, as a New World Mac does.** From 8.1 on, the ROM could come from the startup
volume's blessed System Folder (the file of type `tbxi`) instead of being supplied by the user, as a New World Mac's
firmware and Blue do. ROM and System then always match, and no ROM enters the repository: it is read from the user's
disk like the rest of their System.
- **Not every System has one.** The installer puts the file only on New World Macs: under the route's identities the
  installers of 8.5 to 9.2.2 put it (2026-12-06), while an 8.6 install under the 9500 identity left none
  (2026-12-03). The install CD has it, in its own System Folder, which is where the probe's 6.1 came from.
- **8.1 has none**: the first iMac shipped with its own 8.1, and the French retail 8.1 CD carries no file (2026-12-05).
- Version 1 files (1.x, 8.1 to 8.6) start on today's engine; version 2 files need the probe's route.

**For Okapia.** The 68k side already chooses its ROM by System (SE, Mac II or Quadra). The PowerPC side would take the
blessed System Folder's `tbxi` file when there is one, and fall back to the supplied file (TNT) otherwise. libhfs,
already in the tree, reads it. The probe does this since 2026-12-02, HFS+ included
([adaptation](#the-route-adapts-to-the-startup-volume-probe-2026-12-02)).

| Systems | Route |
|---|---|
| 7.5.2 to 8.0 | TNT file, NanoKernel 1 (the only route) |
| 8.1 to 8.6 | TNT or New World 1.x, NanoKernel 1 (8.5 on 1.1.2, 8.6 on 1.4, the volume's own) |
| 9.0 to 9.0.4 | a version 2 file, the probe's route (9.0 on 3.0 and 3.7; no 9.0.4 System run); TNT still works |
| 9.1 to 9.2.2 | the System's version 2 file, the probe's route |

## Routes

None is decided for the engine. The probe follows the second, the user's method of 2026-12-01: patch a ROM that ran
9.1 rather than make 9.1 run on one that never did.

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
2. **Run Apple's version 2, from the ROM file the System ships, on SheepShaver's V = P model.** The probe shows it
   needs no MMU: a Trampoline's entry records, SDR1/segment/SPRG state in kpx, the decrementer and interrupts, one
   translation routine answered by identity, and SheepShaver's patches moved or dropped. It keeps Apple's
   Multiprocessing Services and AltiVec save code. The parcels and device tree come from Apple's Trampoline run once
   behind a fake Open Firmware (about 700 lines with the tree) and grafted at their own logical addresses; interrupts
   go through Apple's Heathrow handler on a small register model; the moved signatures are reviewed. **9.1 reaches the
   Finder** this way, and **9.2.2** on its own file since 2026-12-02, with the route reading each volume's file and
   adapting to its kernel. 9.0 on ROM files 3.0 and 3.7 since 2026-12-04. Still to do: the `sc −3` above for 9.2.1,
   translations other than identity, the Pi on hardware (the stage runs in the kernel since 2026-12-07,
   [on the Pi](nk2-on-pi.md); QEMU only so far).
   - **Variant, Old World:** the same kernel taken from the System's `krnl` 0 and cold-started on the 9500's ROM, which
     Okapia already uses. No Open Firmware, Trampoline or graft: the ROM's ConfigInfo is complete, and SheepShaver's
     video, ADB and Name Registry stay as they are. It stops much earlier (trap `$AA6B`, before `boot` 3 ends), and 9.2
     officially wants a G3, which the 9500 never shipped with. Kept as the fallback.
   A real MMU in kpx (hash table, BATs, segments) remains possible for virtual memory, but is costly on a Pi, and the
   translator would have to carry a TLB.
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
- **A tracer that reads guest memory can invent symptoms.** The probe's 68k trail read memory at `r24` while it held a
  native value, and its read was taken for a 68k fetch ('AEND') through several runs. Judge the 68k by a PC sampler
  and address watches, never by a trail that reads guest memory.
- **A device-tree string without its NUL hangs the ROM.** A fake `compatible` two bytes short made the ROM's C-to-Pascal
  copy walk hundreds of megabytes. Real Open Firmware never produces such a property; a fake one must be checked.
- **A guest that never leaves `execute()` escapes any cap checked at the seam**, and a per-block watchdog misses a
  block that never ends. The probe's runs are killed from outside (`kill -9` at the deadline).
- **A tolerant signature search applies patches where they were never meant to go.** On ROM 6.1 it found
  "Patch driver install routine" outside its window and replaced the ROM's own driver installer, which hid the video
  for days; `tm_task` overwrote a `bsr.l` the same way. A patch is right only for the ROM it was written for: on a new
  ROM, check each one's target and prove it is needed.
- **Removing a SheepShaver patch wholesale can expose raw hardware**: without `universal_info`, ROM 6.1 drives the Cuda
  directly and waits forever. Change the byte that is wrong, not the patch.
- **A call through a null TVECT does not crash; it runs.** Low memory 0 and 4 hold a ROM address, so the PowerPC
  executes 68k code and data as instructions, and the damage (here a 68k stack in low memory) shows thousands of
  instructions and an interrupt later. Look for falls of `r1` and for fetches outside RAM and ROM, not at the faulting
  68k code.
- **"Needed to boot" is too narrow a test for a patch.** The allowlist dropped SheepShaver's PRAM patch because 9.1
  boots without it; it costs a 25 s wait at every boot and loses every PRAM setting. Judge a patch by boot time and by
  what persists too.
- **Headless timing misleads about sound.** A headless run reported a beep cut after 23 ms; in a window it was whole
  but choppy. Judge sound in real time, and count frames per wall second against the rate.
- **A beep test must ask for a sound.** Typing into SimpleText's read-only document brings up an alert whose first
  stage is silent; a click outside the alert beeps.
- **A diagnostic switch in a hot loop costs more than the emulation.** A `getenv()` tested on every block held the
  interpreter to a tenth of its speed.
- **A fake device tree must have Apple's shape, not just Apple's values.** A `mac-io` node with absolute `ranges` and
  no BAR in `reg` gave every child a wrong `AAPL,address`, a different one per ROM file; the post-fixes hid it until
  9.2.2's driver mapped its node.
- **A constant taken from one kernel version is a wall for the next.** The kernel bank, the reset vector's slot, the
  InfoRecord page and the USB shims' addresses were all right for 2.21 and wrong for 2.27. A version gate failed at
  once too (2.24 already behaves like 2.27): read the value from the kernel's code or data.
- **A cache must name everything its contents depend on.** The Trampoline's products depend on the ROM file, the boot
  device, the fake tree and the RAM size; each one left out once meant starting with stale products.
- **A structure the probe rebuilds must copy every pointer the ROM reads.** HWInfo+0xa8 left 0 worked by chance until
  an extension changed an unrelated low-memory byte.
- **NanoKernel 1 hid SheepShaver bugs.** The fake SCSI Manager's result and the null video TVECT were latent because no
  code on the usual ROMs took those paths. ROM 6.1's parcels and a driver that never opens take them.
- **A kernel that switches the FPU lazily needs FP-unavailable.** NanoKernel 2 saves a task's FPRs at a switch only
  if its MSR[FP] is set (`NKScheduler.s`, `Save_f0_f31`), clears the bit, and restores them in `IntFPUnavail`
  (`NKInit.s`, vector 0x800). kpx never raised it, so tasks shared FPRs: OkapiaBench's FPU checks changed from run to
  run on 9.0 to 9.2.2 and not on 8.x, a fault that boots, runs and only shows in results. Fixed in 0034, now 0049
  (2026-12-06; [PowerPC engine](../../topics/engine-powerpc.md#pitfalls)). The Trampoline then hung in a loop of 0x800
  exceptions: it uses the FPU without setting MSR[FP], because Open Firmware starts a client with it set, which the
  synthetic one (`open_firmware.cpp`) now does.

## Open questions

- Which ROM image Classic loaded, and how it was patched; no primary source was found.
- Apple's reason for making 9.1 the floor for Classic.
- Whether Apple's 9.2 and 9.2.2 CDs accept the machine a native kernel would present: Blue used MacOS9Lives' modified
  ROM file.
- What a version 2 interface costs on a Pi 4.
- Who fills ExpandMem `+0x294` on a real New World Mac, which ROM 6.1's USB shims chain onto.
- Why the second `Devices:device-tree` is still needed to boot, and whether the grafted tree's own display node can
  replace SheepShaver's.
- Why the second VIA initialisation and the Egret Manager still hang the boot without their patches.
- Who installs trap `$AA6B` on an Old World Mac before MPLibrary is prepared.
- Why kpx crashes when the emulator runs in place at ROM `+0x360000` rather than from the copy (a corrupt decoded-block
  entry): a kpx bug, reproduced in the probe's document.
- A 9.0.4 System: none has been run.
- Which trap is unimplemented when 9.1 or 9.0 starts on a newer ROM file (6.7.1 and later); it matters only for pairs
  a real Mac never meets.
- Why kernel 2.05 (files 1.7.1 and 1.8.1) starts no System, and why 8.6 stops on every version 2 file.
- Why the 9.2.2 CD stops at a Segment Loader error on files 6.1 to 8.7 when the same System, installed, starts on them.
- Whether to replay the Open Firmware boot script's checks (`<COMPATIBLE>`, and the Adler-32 from 6.1 on), which the
  route skips: a real Mac refuses a file not made for it before Mac OS starts.
- Why 9.2.2 stops when it opens the screen in the mode it saved in PRAM.
- Where SheepShaver's patch sites sit in the 8.6 and 9.0 generation's files (2.5.1, 3.8), measured against volumes of
  that generation.
- Why the Heathrow dispatcher sometimes looks at a pending DMA interrupt without calling its handler.
- Whether the Startup Disk control panel lists and selects the drives the probe presents.

## References

- SheepShaver: `rom_patches.cpp:122-199`, `:671-731`, `:1305-1480`; `rsrc_patches.cpp:118-241`;
  `emul_op.cpp:426-433`; `main.cpp:166-224`; commits `665c64b4`, `ae8c08b2`, `2224cc63`, `313cddee`, `7cc1bbc7`.
- ROM files: [sentient06/MacROMan](https://github.com/sentient06/MacROMan/tree/master/TestImages/New%20World%20ROM);
  `reference/dingusppc/machines/romidentity.cpp:128-196`; [tbxi](https://github.com/elliotnunn/tbxi)
  (`lowlevel.py` ConfigInfo and parcels, `powerpc_dump.py`).
- NanoKernel: [elliotnunn/NanoKernel](https://github.com/elliotnunn/NanoKernel),
  [elliotnunn/powermac-rom](https://github.com/elliotnunn/powermac-rom) (2.28, `4de6504`, local in
  `reference/powermac-rom`: `NanoKernel/NKInterrupts.s` `IntProgram`, `kcReturnFromException`,
  `kcRunAlternateContext`; `Internal/EmulatorPublic.a` EDP and ContextBlock).
- Open Firmware: [openbios/openfirmware](https://github.com/openbios/openfirmware) (FirmWorks, `d5cc657`, local in
  `reference/openfirmware`): `ofw/core/ofwcore.fth:4036-4520` (client interface), `clntmem1.fth`, `mmuops.fth`,
  `cpu/ppc/centry.fth`.
- Heathrow/Paddington interrupts: `reference/dingusppc/devices/ioctrl/macio.h:66-73`, `maciotwo.cpp`.
- Classic: [xnu-792](https://github.com/apple-oss-distributions/xnu/tree/xnu-792) `osfmk/ppc/PseudoKernel.{c,h}`,
  `hw_exception.s`, `atomic_switch.s`, `lowmem_vectors.s`, `PPCcalls.h`; Amit Singh, *Mac OS X Internals*,
  [§6.7](https://flylib.com/books/en/3.126.1.72/1/); [BlueBoxDocs](https://github.com/elliotnunn/BlueBoxDocs);
  [TN2010](https://developer.apple.com/library/archive/technotes/tn/tn2010.html);
  [Q&A OV03](https://developer.apple.com/library/archive/qa/ov/ov03.html) (`bbox`).
- [Blue](https://github.com/mcbridet/Blue) (`10e5791`; both documents identical at `1dfa89a`):
  [`docs/architecture.md`](https://github.com/mcbridet/Blue/blob/main/docs/architecture.md),
  [`docs/bring-up.md`](https://github.com/mcbridet/Blue/blob/main/docs/bring-up.md), `docs/nk2-reference.md`; not yet
  read: `docs/findings.md`, `docs/devices.md`, `docs/jit.md`.
- Blue, read for the sound, the startup disk and the clock: `src/bootinfo.c:268-300`, `:360-390`, `:440-465`;
  `src/disk.c:546-570`; `src/burgundy.c`; `src/nk.c:1900-2200` (guest time, fast start, idle).
- DBDMA: the CHRP I/O Device Reference; FreeBSD `sys/powerpc/include/dbdma.h`; QEMU `hw/misc/macio/mac_dbdma.c`
  and its Screamer series (Mark Cave-Ayland's `screamer-v9.1.0` branch).
- [Mac-on-Linux](https://github.com/threader/Mac-On-Linux_ppc) (`d833c88`): `src/kmod/emulation.S`, `emu.c`.
- [Infinite Mac](https://github.com/mihaip/infinite-mac) `src/defs/machines.ts`, `disks.ts`, `CD-ROMs/System Software`.
- Reports: [WinWorld, 9.1 and DSError(102)](https://forum.winworldpc.com/discussion/comment/124357); E-Maculation
  [t=5086](https://www.emaculation.com/forum/viewtopic.php?t=5086),
  [t=11454](https://www.emaculation.com/forum/viewtopic.php?t=11454),
  [t=9098](https://www.emaculation.com/forum/viewtopic.php?t=9098); [NewSheep](https://www.allaboutken.com/posts/20260810-newsheep-sheepshaver-mac-os-9-2-apple-silicon-jit/).
- [PowerPC engine](../../topics/engine-powerpc.md), [infinite-mac](infinite-mac.md).
