# Systems before 6.0.8 in the 68k engine: the Mac II ROM, the SE ROM as a fallback

> Probe, 2026-11-29, on the desktop host and under QEMU (Pi kernel); **integrated on 2026-11-30**:
> `patches/macemu/0037` to `0044` and Okapia's own code (the ROM chosen by the System, the compacts' map and screen,
> the old ROMs' mouse). Goal: run System 6 and everything before it in `uae_cpu_2021`, the engine Okapia already
> has, with no third engine. The probe's scripts and captures stay outside the tree
> (`compat-assets/probes-63591/`).

## Where it stands

Every System from 1.0 to 6.0.8 reaches the Finder in `uae_cpu_2021` with the 24-bit mask of
[System 6 in 24-bit](system6-24bit.md): from 3.0 on the Mac II ROM, before it on the SE ROM.

| System | Mac II ROM `9779D2C4` | SE ROM `B2E362A8` |
|---|---|---|
| 6.0.8, 6.0.7, 6.0.5, 6.0.4 | Finder, 256 colours, Command-O opens the disk | 6.0.8: Finder |
| 6.0.3, 6.0.2, 6.0 | Finder, 256 colours, Command-O | — |
| 5.1, 5.0, 4.1, 4.0 | Finder, Command-O | — |
| 3.3, 3.2, 3.0 | Finder, Command-O | Finder, Command-O |
| 2.1, 2.0, 1.1, 1.0 | the desktop, then a loop in QuickDraw's region code (`$235BC`, `$235F6`) | Finder (MFS, see below) |

Checked: 6.0.8 and 3.3 under QEMU (Pi kernel, raspi3) on the Mac II ROM, both to the Finder in 256 colours; on the
desktop, the mouse (moved, then held on the Apple menu of 6.0.8 and 4.1 on the Mac II, of 1.0 on the SE: the menu
pulls down), the keyboard (Command-O opens the startup disk), the disk, the sound (the Mac II's Apple Sound Chip and
the SE's sound buffer, [Sound before Sound Manager 3](sound-before-sm3.md)), Shut Down and Restart. Integrated
(2026-11-30), checked again on the desktop: 6.0.8 on the Mac II ROM and 3.3 on the SE ROM to the Finder, a beep on
each, Shut Down switching off cleanly on both, Restart back through the firmware to the Finder on the Mac II.

Images: Infinite Mac's `Images/` (1.0 to 6.0.8), stored outside the repository; the two System 1.0 images are Disk
Copy 4.2 files (84-byte header, 12 bytes of tags a sector) and were stripped to 400 KB.

## The Mac II ROM

The Mac II's 256 KB ROM (version `$0178`, 1987) is the ancestor of the `$067C` family and almost none of
`patch_rom_32()`'s byte patterns occur in it. But Apple's ROM maps cover it (`reference/supermario/bin/MPW-3.2.3/ROM
Maps/MacIIROM.map`, 1,522 symbols; `MacIIciROM.map` for the IIci), and its trap table has the same compressed format
at `$22` (`find_rom_trap()` finds `ClkNoMem` at `$DDD6`, the map's `CLKNOMEM`). A patcher written against the map,
each blocker found by sampling the PC once a second:

| ROM | What it does there | Patch |
|---|---|---|
| `$94` | `reset` | `nop` |
| `$2A14` `StartTest` | power-on tests, then the Test Manager (`$2EE4`, serial commands) when one fails | leave as they do when all pass: stack at the top of RAM, `d7` clear, `bra $2B88` (vectors copied, `STARTINIT1`) |
| `$A2`, `$A6` | `bsr INITIWM`, `bsr INITSCSI`: wait on the chips | removed; Basilisk's drivers replace both |
| `$560` `SETUPTIMEK` | calibrates on a VIA timer with interrupts unmasked; our 60 Hz tick lands in the early exception table | fixed `TimeDBRA`, `TimeSCCDB`, `TimeSCSIDB`, as Basilisk at `$800` on the IIci. This made the runs repeatable |
| `$6096` `LVL1INT` | reads the VIA's IFR and IER | the source is always the 60 Hz one (`moveq #2,d0`) |
| `$6182` `VBLINT` | identical to the IIci's `$A296` byte for byte | Basilisk's IRQ patch as is, `rts` at `$6180` |
| `$DCE` `INITIOMGR` | `_Open` of `.Sound` | `EMUL_OP_INSTALL_DRIVERS`, as `$1142` on the IIci |
| trap `$A053` | `ClkNoMem` | `EMUL_OP_CLKNOMEM` |
| resources | a classic resource map 4 bytes past the pointer at `$1A`, data offsets absolute (the linked list came later) | `find_rom_resource_ii()`: `.Sony` (`DRVR` 4) at `$2D72C`, `SERD` at `$2AB58`; Basilisk's Sony, disk, CD and serial drivers there |
| traps | `ADBOp`, Time Manager, `SCSIDispatch`, `PowerOff` | Basilisk's replacements, found through the trap table |
| `$6D80` `InitADB` | bus reset on VIA shift-register interrupts, waited for at `$6DD8` | neither started (`$6DCC`) nor waited for |
| `$15EA` `WaitForInternal` | 20 s for an internal SCSI disk | skipped (`$15F8` `bne` to `bra`) |
| `$13078` | `move.l $7F0,a0; jmp (a0)`, before `VCHECKLOAD`, as `$1B8F4` on the IIci | Basilisk's `vCheckLoad` hook, so resources can be patched |
| `$3A8A` `_SwapMMUMode` | switches the HMMU | an emulator operation: the mode is the mask ([video](#video-in-slot-e)) |
| `$928` `OPNVIDDEFLT` | the default video from XPRAM `$80`-`$81` | slot E, sResource `$80` |
| `$9F6` `GETDEFVIDMODE` | with no valid mode in the slot's PRAM, `$80` (1 bit) | `$83`, 256 colours |

And one System resource: **System 6's `ptch` 34** (loaded by `PTCH 376`, the Mac II's patches) replaces the ADB
Manager with one that drives the VIA by hand and waits on its state bits. `CheckLoad()` makes its init return an empty
install table (`lea 4(pc),a0; rts; dc.l 0`), and the ROM's ADB, patched by Basilisk, stays. Only 6.0.5, 6.0.7 and
6.0.8 have a `ptch` 34 (4.1 to 6.0.4 none, nor 7.0.1 and 7.5.5), the same in all three where it counts: `'ptch'`, ID
`$0022` at +4 and `movea.l (ADBBase).w,a3` at +24, which `CheckLoad()` asks for before touching it (2026-12-08).
The check found a second one: **32-Bit QuickDraw's `ptch` 34**, 200 bytes with no header (`move.w $0B22,d0`
first), loaded after the System's on 6.0.5 to 6.0.8 when the INIT is installed. Until then it was emptied too;
kept, the 20 desktop starts on the Mac II ROM (4.1 to 6.0.8, with and without `jit`) reach the Finder.

### Video in slot E

The Mac II has no built-in video; its Slot Manager scans slots `$9`-`$E` and reads each card's declaration ROM **in
32-bit mode**, at `$FsFFFFFF`, the slot in the high byte. A fixed 24-bit mask folds every slot onto `$FFFFFF`.
`SFindDevBase` (`$40FC`) gives `$Fss00000` + minorBase, `$FEE00000` for slot E, whose low 24 bits are slot E's 24-bit
window. So one address serves both modes **if the mask follows the mode**: `$00FFFFFF` in 24-bit mode, `$0FFFFFFF`
in 32-bit mode, set by the replacement `_SwapMMUMode`. Basilisk's declaration ROM (built by `InstallSlotROM()` at
the end of the main ROM, then put back) goes to the top of both views of slot E (`$EFFFxx` and `$0EFFFxxx` in the
block), minorBase 0, the frame buffer at `$E00000` (modes up to 960 KB); `video.cpp`'s mode switch writes the
declaration ROM through `Mac2HostAddr()` wherever it is, minorBase relative to the slot.

Tried and left: slot 0 at the end of the main ROM (the 1987 ROM describes a slot 0 there, `$3FF38`, and its Slot
Manager reads it, but puts no slot-0 sResource in its table: `SRsrcInfo` fails with `-344` at boot); a fixed
`$0FFFFFFF` mask (the card is found, but a 24-bit `$FEE00000` no longer reaches the frame buffer).

**The CPU is a 68020 with its 68881** (2026-12-07). With the 68040 core the guest saw no FPU: Gestalt said `cpu 3`
and `fpu 0` under 6.0.8, and OkapiaBench skipped its floating-point tests. The ROM sets `HWCfgFlags` to `$DC00`
(`$32A`), FPU bit included, but its CPU test takes any later processor for a 68020 (`CPUFlag` 2). Gestalt then asks
`FSAVE` which FPU it is, accepting only the 68881's and 68882's idle frames (`$1F18`, `$3F18`, `$1F38`, `$3F38`;
`GestaltGlue.a`, `getFPUType`), and the 68040's `$41` frame is none of them. `InitAll()` sets `CPUType` 2 for this ROM
(`0039`): the 68020 and the 68881 a Mac II had. A 68030 would want its PMMU set up (`PMOVE`), which Basilisk does not
emulate.

## The SE ROM fallback

`patch_rom_classic()` and `main.cpp`'s classic case already exist; `CheckROM()` refuses the ROM in direct addressing.
The probe accepts it with the 24-bit mask, a 256 KB ROM, RAM capped at 4 MB, the ROM at `$400000`, and the compact
Mac's own screen: 512×342 in one bit at `MemTop - $5900` (shown at 2×), with a black-and-white palette, since no video
driver sets one. `SETUPTIMEK` (`$41C`, `MacSEROM.map`) needs the same fixed timings as on the Mac II. The SE ROM takes
the 68040 core for a 68020 (its `MOVEC` test at `$3EE`-`$41A` passes); that turned out harmless, the SE having no FPU
to lose (the Mac II's case is [above](#the-mac-ii-rom)).

## Which ROM for which System

**Before 4.1, the SE ROM; from 4.1, the Mac II ROM.** 4.1 is the first System for the Macintosh II, and its System
file says so: `PTCH` 376 (the patches for ROM `$0178`), synthesizers and sounds appear in it, where 4.0 and 3.x carry
only `PTCH` 105, 117 and 630 (the 64K, Plus and SE ROMs) and no `'snth'` or `'snd '`. On the Mac II ROM 3.0 to 4.0
reach the Finder, coloured by the ROM's Color QuickDraw, but `SndPlay` answers `-204` and nothing plays; on the SE ROM
they have the beep and the Sound Driver ([Sound before Sound Manager 3](sound-before-sm3.md)). The Mac II colour
belongs to 4.1 and later. Okapia applies the rule at every start (`ChooseRom`, `kernel.cpp`; `RomForSystem`,
`okapia_rom.cpp`, held by `tests/host/check_rom.cpp`): the SE's and the Mac II's ROMs are found on the card (`romse`,
`romii`, or the first of each in the card's root), the version from the boot volume, and a System whose ROM is
missing gets the next that starts it.

**From 7.0, the Quadra ROM** (decided 2026-11-30): announced as a IIci (model 5) before Mac OS 8, as today. System
6 stays on the Mac II ROM, though it also runs on the Quadra ROM in 24-bit mode ([System 6](system6-24bit.md)): there
it is silent (`SndPlay` `-201`), its `PTCH $67C` patches target the IIci ROM's layout, which `F1ACAD13` does not
share, and a larger screen gains nothing, since in 24-bit mode both ROMs put the frame buffer in slot E's 1 MB
window. The 24-bit path on the Quadra ROM remains for a card without a Mac II ROM.

The Systems before 3.0 are MFS volumes, which the SE ROM reads (it carries both file systems) and the card inventory
does not (libhfs). Copied onto an HFS volume (`mfs2bin.py`, in the probe's folder, reads MFS), they start from it on
the SE ROM: 1.1 and 2.1 reach their Finder (2.1's Finder 5.0 came with the Hard Disk 20, the first HFS disk), 2.0's
Finder 4.1 runs off into memory; all three run an application set as the shell.

## What the probe found in the engine

- **The Finders' Special menus, measured** (2026-12-20, the Finder's menus logged at `_DrawMenuBar`): menu 5 from
  1.0 to 3.3, menu 15 in 4.0. 1.0: Clean Up, Empty Trash, Erase Disk; 1.1 adds Set Startup; 2.0 to 3.3: Clean Up,
  Empty Trash, Erase Disk, Set Startup, Use MiniFinder…, a separator, Shut Down; 4.0 ends on Restart and Shut Down.
  What `finder_menu_okapia.cpp` adds is decided from that shape alone ([Startup and
  shutdown](../../topics/startup-and-shutdown.md#shut-down)).
- **The System 2.0 volume asks for minor repairs at every start**, with or without Okapia's Shut Down: repaired, then
  shut down cleanly or with the plug pulled, it asks again. A property of that image or of its Finder, not of
  the shutdown; 2.1, 3.x and 1.x come back without it.
- **ExtFS calls Gestalt unconditionally** (`extfs.cpp`, `InstallExtFS()`): Gestalt came with System 6.0.4, and the
  call is an unimplemented trap before it, system error 12 with the Finder on screen. Okapia shares a folder by
  default, so every System before 6.0.4 stopped there, on any ROM. Fix: no ExtFS when `SysVersion` (`$15A`) is below
  `$0604` (ExtFS needs System 7's File System Manager anyway). An upstream candidate; unreachable today, since no
  System before 6.0.4 starts on a `$067C` ROM.
- **A relative branch escapes the 24-bit mask**: `m68k_incpc()` adds a displacement to `pc_p` as it stands, so a branch
  past 16 MB (or the processor running off the end) leaves the block and the host faults. The probe re-masks the PC
  when it leaves the 16 MB, per instruction, which is only a probe's price.
- **MFS volumes are invisible to the card inventory** (libhfs reads HFS only): the boot menu opens on "Nothing to
  start". The start goes on with the `disk` line as written.
- **Every XPRAM byte after the first went to `$01`**: `ReadXPRam` (`$DD78`) and `WriteXPRam` (`$DD82`) do go through
  `ClkNoMem` (`$DD52` jumps through its vector, `$54C`), one byte a call, and keep the next byte's command in `d0`
  across it (`$DDB4`: `ori.b #$80`, `addq.w #4`, `ori.w #$3800`). Basilisk's `CLKNOMEM` clears `d0`, so the second
  byte's command became `$3884`, XPRAM `$01`, and so did every one after it: settings of more than one byte were lost
  (System 6's alert sound among them: every beep the same), and XPRAM `$81` came back `$08`. The SE (`$A29E`) and
  IIci (`$B1C2`) ROMs have the same loop. The real `ClkNoMem` (`$DDD6`) leaves `d0` alone; the probe does too on
  these two ROMs (2026-11-30). Basilisk also masks the volume out of XPRAM `$08` on every ROM but `$067C`, so the
  Sound control panel opened at 0; the probe keeps it when a sound model is on. The default video and depth stay
  forced.
- **The mouse's acceleration is the Macintosh's own setting**: `SPVolCtl` bits 3 to 5 choose the `'mcky'` table
  (`Mouse.a`), and the Mouse control panel sets them. Measured on 6.0.8 (2026-11-30): with the workspace's `$09`
  (table 1), a move of 2 or 5 per report goes through as it is, 10 to 40 come out doubled; with bits 3 to 5 at 0
  (the slowest setting) every move goes through as it is.
- **32-Bit QuickDraw** re-reads the device base from the Slot Manager; with the card in slot E it is right.
- **No `'vers'` before 6.0, so the boot menu says "No system"**: `HfsSystemVersion()` reads only `'vers'`. Every System
  from 1.0 to 5.1 on hand states its version in `'STR '` 0 instead: "Version 3.2   2-Jun-86" up to 4.0, then
  "Macintosh System File Version 4.1". That is the System file's version, not the package's: System Software 1.0
  carries System .97, 5.0 and 5.1 carry 4.2 and 4.3; `'vers'` gives the package's from 6.0 on. `HfsSystemVersion()` falls
  back on `'STR '` 0 and reports the package's (1.0, 5.0, 5.1).
- **The boot menu and the card inventory stop at 8 volumes** (`CHOOSER_MAX`, `okapia_chooser.h`; `MAX_VOLUMES`,
  `card_okapia.cpp`): a ninth is not listed, and when it is the `disk` to start, the start falls to "Nothing to start".
  Both are 16 now; the test workspaces hold nine and eleven.
- **The Mac II's cursor stood still** while clicks worked: the ADB handler updates `MTemp` and the button, but only
  the cursor task draws, and `DoVBLTask` runs it for the main screen's queue alone (`VerticalRetraceMgr.a:384`).
  Basilisk calls `DoVBLTask(0)` for the 32-bit ROMs' slot 0; a real card calls it from its slot interrupt, which
  nothing raises here. `emul_op.cpp` calls it for slot `$E` at 60 Hz (`0039`).
- **The SE's pointer was far too fast**: the host's points were Mac pixels at a 2x scale, and these ROMs accelerate
  at the VBL, from `MTemp - RawMouse` (`Mouse.a:170`), with no Cursor Device Manager to be told the resolution. `InputDrain()`
  divides the moves by the compositor's scale on the `$0276` and `$0178` ROMs. Basilisk's absolute mode writes
  `MTemp` and `RawMouse` together, so on these ROMs it moves nothing: their cursor task adds the move to `Mouse` and
  never copies `RawMouse` there, as the 32-bit ROMs' `DoPin` does (`Mouse.a`). The desktop's `--mac-at` writes
  `Mouse` too on them (2026-12-20), which opened the SE's Special menu under 1.1 and 3.0 and placed the Mac II's
  pointer under 6.0.8.
- **Switching off an SE**: it has no soft power. System 4.0's Shutdown Manager ends in `_SysError` 42,
  `shutDownAlert` ("you may now switch off", `ShutDownMgr.a:634`); 3.0 to 3.3's Finder unmounts every volume and
  restarts through the ROM; 2.1's Finder 5.0 does nothing from a hard disk; 1.x has no Shut Down. The probe quits on
  that `_SysError` and on a warm start (`$40`, `'WLSC'` at `$CFC`) that follows
  finds the volume queue empty unless the last `_ShutDown` asked for `sdRestart` (the last selector counts: a Shut Down
  an application cancels, then a Restart, restarts; until 2026-12-07 a stale `sdPowerOff` turned that Restart into a
  quit). A crash's Restart finds the volumes mounted and still restarts. Measured on 3.0, 3.2, 3.3 and 4.0 by driving the Special menu.
- **Switching off a Mac II**: it has soft power, so the Shutdown Manager calls `_PowerOff` once the volumes are
  unmounted (`ShutPower`, `ShutDownMgr.a`). Basilisk turns the ROM's `_PowerOff` into a quit, but System 5 and 6
  replace it with one that drives VIA2: 6.0.4 and 6.0.8's returns, and the Shutdown Manager goes on to its alert,
  which hung; 6.0's waits for the power to fail, with the watch cursor. The probe quits on the `_PowerOff` trap itself
  on the `$0178` and `$0276` ROMs, and on the alert after it. Integrated as one hook: the core reports
  the A-line traps to `ShutDownTrap()` while `WatchShutDownTraps` is set (`0042`), no stub in the ROM. Measured on 5.0,
  5.1, 6.0, 6.0.4 and 6.0.8. System 4.1's Finder 5.5 does nothing on Shut Down (no `_ShutDown`, back to its event
  loop), like 2.1's on the SE.
- **A restart from Mac OS never reached the boot menu on these ROMs**: Okapia hears of one through
  `M68K_EMUL_OP_RESET` (`emul_op_hook_okapia.cpp`), which only the 32-bit ROMs' patches place. The SE's cold and warm
  entries meet at `$40`, the Mac II's at `$90`; an opcode there (`EMUL_OP_WARMSTART`, `0042`; the Mac II's replaces
  `RESET` at `$94`) counts as one, so the second in a run is a restart and goes back to the firmware, which shows the
  menu when it is asked for or Option is held. The RAM block outlives the run, `'WLSC'` and an empty volume queue
  with it, so the switch-off test skips a run's first.
- **The second start after a restart hung in `ExtFSInit`** (System 4.0 on the SE): `MacIsExecuting()` stayed true
  once the interpreter had run, so the encoding converter asked the Macintosh its script by running 68k code before
  the new one had started, in the last one's RAM. On the Quadra the answer is cached from the first run, once the
  shared volume has been used; a 68k run that never asked (a System that cannot mount it) was followed by the same
  hang. Fixed in the repository on 2026-11-30: `mac_executing_okapia.cpp`, cleared in `kernel.cpp` when
  `Start680x0()` returns, held by `tests/host/check_encoding.cpp` ([Shared folder](../../topics/shared-folder.md#pitfalls)).
- **A System 7 or 8 Finder spoils a System 6 volume it mounts**: Mac OS 8.1, started with 6.0.8's volume mounted,
  cleared its blessed folder (`drFndrInfo[0]` 19 to 0) and moved its desktop into a new Desktop Folder; the volume
  no longer starts. Likely because System 6's System file is `ZSYS` and a System 7 Finder looks for `zsys`. The test
  workspace leaves 6.0.8 unmounted beside 7.x and 8.1; a card that mixes them would need the same care.

## Not done

- **1.x and 2.x on the Mac II**: they patch QuickDraw for the 64K and 128K ROMs' fixed addresses; the SE ROM runs them.
- **MFS volumes in the boot menu**: the card inventory reads HFS only, so an MFS boot volume is not listed; it is
  recognised by its signature to choose the SE ROM, and starts when it is the `disk` the preferences name.
- **The mask on relative branches**: a branch past 16 MB leaves the 24-bit space; the block now spans 256 MB, so it
  lands in it rather than faulting, but nothing re-masks it.
- **The welcome page** names an SE or Mac II ROM it is given (`romse`, `romii`) but shows rows for the 68k and
  PowerPC ROMs only.
- **Everything on a real Pi**, restarts and sound included.

## References

- Apple's ROM maps: `reference/supermario/bin/MPW-3.2.3/ROM Maps/MacIIROM.map`, `MacIIciROM.map`, `MacSEROM.map`.
- Slot Manager: `reference/supermario/base/SuperMarioProj.1994-02-09/OS/SlotMgr/SlotMgrInit.a` (`VerifySlot`,
  `GetByteLane`), `Interfaces/AIncludes/SysErr.a` (`-309` `smBLFieldBad`, `-344`), `Interfaces/AIncludes/SysEqu.a`
  (`SInfoPtr` `$0CBC`).
- The SE ROM's cursor task, `CrsrCore.s` in [mac_rom](https://github.com/jonathanschilling/mac_rom/tree/main/se):
  why an absolute mouse does not move the cursor before System 4.1 (`MTemp - RawMouse`).
- [System 6 in 24-bit](system6-24bit.md), [68k engine](../../topics/engine-68k.md).
