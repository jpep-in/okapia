# Systems before 6.0.8 in the 68k engine: the Mac II ROM, the SE ROM as a fallback

> Probe, 2026-11-29, on the desktop host and under QEMU (Pi kernel). **Nothing of it is in the repository**: the
> changes live in a scratch copy, saved as a diff outside the tree (`compat-assets/probes-63591/macii-se-probe.diff`,
> with the scripts that drove the runs). Goal: run System 6 and everything before it in `uae_cpu_2021`, the engine
> Okapia already has, with no third engine.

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
pulls down), the keyboard (Command-O opens the startup disk), the disk. **Sound: none** ([below](#not-done)).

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
install table (`lea 4(pc),a0; rts; dc.l 0`), and the ROM's ADB, patched by Basilisk, stays.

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

## The SE ROM fallback

`patch_rom_classic()` and `main.cpp`'s classic case already exist; `CheckROM()` refuses the ROM in direct addressing.
The probe accepts it with the 24-bit mask, a 256 KB ROM, RAM capped at 4 MB, the ROM at `$400000`, and the compact
Mac's own screen: 512×342 in one bit at `MemTop - $5900` (shown at 2×), with a black-and-white palette, since no video
driver sets one. `SETUPTIMEK` (`$41C`, `MacSEROM.map`) needs the same fixed timings as on the Mac II. The SE ROM takes
the 68040 core for a 68020 (its `MOVEC` test at `$3EE`-`$41A` passes); that turned out harmless.

## What the probe found in the engine

- **ExtFS calls Gestalt unconditionally** (`extfs.cpp`, `InstallExtFS()`): Gestalt came with System 6.0.4, and the
  call is an unimplemented trap before it, system error 12 with the Finder on screen. Okapia shares a folder by
  default, so every System before 6.0.4 stopped there, on any ROM. Fix: no ExtFS when `SysVersion` (`$15A`) is below
  `$0604` (ExtFS needs System 7's File System Manager anyway). An upstream candidate; unreachable today, since no
  System before 6.0.4 starts on a `$067C` ROM.
- **A relative branch escapes the 24-bit mask**: `m68k_incpc()` adds a displacement to `pc_p` as it stands, so a branch
  past 16 MB (or the processor running off the end) leaves the block and the host faults. The probe re-masks the PC
  when it leaves the 16 MB, per instruction, which is only a probe's price.
- **MFS volumes are invisible to the card inventory** (libhfs reads HFS only): the boot menu opens on "Nothing to
  start". The probe lets the start go on with the `disk` line as written.
- **The Mac II reads its extended PRAM itself**: `ReadXPRam` (`$DD78`) and `WriteXPRam` bit-bang the RTC through
  `$DD52` rather than `ClkNoMem`, so those reads are not emulated (XPRAM `$81` came back `$08`). The default video and
  depth are forced instead; settings kept in XPRAM (startup disk, mouse, sound volume) are not.
- **32-Bit QuickDraw** re-reads the device base from the Slot Manager; with the card in slot E it is right.

## Not done

- **Sound**: Basilisk plays through a Sound Manager 3 component, which needs System 7's Component Manager; System 6
  writes samples to the Apple Sound Chip's FIFO (`$50F14000`) itself. It needs an ASC emulation or a patched Sound
  Driver; nothing plays today, on any ROM, under System 6.
- **1.x and 2.x on the Mac II**: they patch QuickDraw for the 64K and 128K ROMs' fixed addresses; the SE ROM runs them.
- **The 24-bit layout for a `$0178` or `$0276` ROM** is still chosen by `addressing24` (System 3.3 has no `vers`
  resource, so detection cannot): the layout is set before the ROM is read.
- **The PRAM path above**, the mask on relative branches, restarts, and everything on a real Pi.

## References

- Apple's ROM maps: `reference/supermario/bin/MPW-3.2.3/ROM Maps/MacIIROM.map`, `MacIIciROM.map`, `MacSEROM.map`.
- Slot Manager: `reference/supermario/base/SuperMarioProj.1994-02-09/OS/SlotMgr/SlotMgrInit.a` (`VerifySlot`,
  `GetByteLane`), `Interfaces/AIncludes/SysErr.a` (`-309` `smBLFieldBad`, `-344`), `Interfaces/AIncludes/SysEqu.a`
  (`SInfoPtr` `$0CBC`).
- The SE ROM's cursor task, `CrsrCore.s` in [mac_rom](https://github.com/jonathanschilling/mac_rom/tree/main/se):
  why an absolute mouse does not move the cursor before System 4.1 (`MTemp - RawMouse`).
- [System 6 in 24-bit](system6-24bit.md), [68k engine](../../topics/engine-68k.md).
