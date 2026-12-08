# The NanoKernel 2 route's PROBE_ switches, sorted (2026-12-06)

> Done the same day: patch 0034 became patches 0049 to 0053 (see *Outcome*). The tables below are the sorting as it
> was decided, with the line numbers of 0034.

Patch 0034 and the Okapia side read 203 distinct `PROBE_*` switches. A run
from the PowerMac workspace launcher sets 18 of them, and the Trampoline stage
sets 19 more for its child process. Every other switch is at its default in
every run that reaches the Finder. The rule follows from that: **each switch
keeps the value the working configuration gives it, and its other branch
goes**.

| | Category | Count | What becomes of it |
|---|---|---:|---|
| A | Set by the launcher: the route itself | 18 | No longer a switch. Always on once `nk2_version != 0` |
| B | Set by the code for the Trampoline child | 19 | Internal protocol, renamed `OKAPIA_TRAMPOLINE_*`, or command-line options of the child |
| C | Knobs: kill switches for a fix, forced values | 8 | The fix or the default stays; the switch goes |
| D | Diagnostics that have proved useful | 20 | Compiled only with `PPC_DIAGNOSTICS` / `OKAPIA_DIAGNOSTICS`, renamed `OKAPIA_DIAG_*` |
| E | One-off experiments | 138 | Deleted; their conclusions are in macos9-nanokernel2.md, the code in git |


## A — the route (launcher)

| Switch | Read at |
|---|---|
| `PROBE_BOOTDEV_CD` | cdrom.cpp:1163 |
| `PROBE_BOOTDEV_DISK` | disk.cpp:459 |
| `PROBE_DRVR_BOTH` | rom_patches.cpp:2375 |
| `PROBE_EGRET_POWER` | rom_patches.cpp:2469 |
| `PROBE_HEATHROW_MASK` | probe_of.cpp:776 |
| `PROBE_HEATHROW_NO18` | ppc-execute.cpp:1527 |
| `PROBE_HEATHROW` | rom_patches.cpp:2870 |
| `PROBE_LIVE` | kernel_ppc.cpp:211 |
| `PROBE_NO_T68` | ppc-cpu.cpp:721 |
| `PROBE_PATCH_BYNAME` | rom_patches.cpp:332 |
| `PROBE_QUIET` | emul_op.cpp:145 |
| `PROBE_RSRC_OFF` | rsrc_patches.cpp:143 |
| `PROBE_SHIM_HOOK` | ppc-cpu.cpp:885 |
| `PROBE_SND_IRQACK` | probe_of.cpp:744 |
| `PROBE_SND` | probe_of.cpp:1084 |
| `PROBE_VBL` | ppc-execute.cpp:1525 |
| `PROBE_VSL_EMULOP` | emul_op.cpp:96 |
| `PROBE_XPRAM_NOVIDEO` | xpram_okapia.cpp:80 |

## B — Trampoline stage protocol

| Switch | Read at |
|---|---|
| `PROBE_GEN` | main_desktop.cpp:611 |
| `PROBE_GRAFT` | kernel_ppc.cpp:325 |
| `PROBE_LIVE_GRAFTED` | kernel_ppc.cpp:214 |
| `PROBE_LIVE_NOCACHE` | kernel_ppc.cpp:283 |
| `PROBE_OF_ADB` | probe_of.cpp:287 |
| `PROBE_OF_BOOTDEV` | kernel_ppc.cpp:294 |
| `PROBE_OF_CUDA` | probe_of.cpp:283 |
| `PROBE_OF_NVRAM` | probe_of.cpp:291 |
| `PROBE_OF_PM11` | kernel_ppc.cpp:298 |
| `PROBE_OF_RTC` | probe_of.cpp:290 |
| `PROBE_OF_SOUND` | probe_of.cpp:298 |
| `PROBE_REBOOT_ARGS_` | main_desktop.cpp:614 |
| `PROBE_ROMPPC` | kernel_ppc.cpp:267 |
| `PROBE_TRAMP_DUMP` | kernel_ppc.cpp:293 |
| `PROBE_TRAMP_NKSTOP` | kernel_ppc.cpp:297 |
| `PROBE_TRAMP_RAMSIZE` | kernel_ppc.cpp:296 |
| `PROBE_TRAMP_SPARSE` | probe_of.cpp:574 |
| `PROBE_TRAMP` | kernel_ppc.cpp:292 |
| `PROBE_WATCHDOG` | ppc-cpu.cpp:749 |

## C — knobs

| Switch | Read at |
|---|---|
| `PROBE_AWAC` | rsrc_patches.cpp:564 |
| `PROBE_GRAFT_NODAVFIX` | rom_patches.cpp:2890 |
| `PROBE_IMAC` | main_okapia.cpp:98 |
| `PROBE_NO_EMU_SWI` | rom_patches.cpp:3034 |
| `PROBE_NVPARTS` | probe_of.cpp:145 |
| `PROBE_ROMFFC` | probe_of.cpp:474 |
| `PROBE_SCSI_D0_ONLY` | emul_op.cpp:513 |
| `PROBE_SND_LEAD_MS` | probe_of.cpp:868 |

## D — diagnostics kept

| Switch | Read at |
|---|---|
| `PROBE_APNAMES` | cpu_ticks_okapia.cpp:798 |
| `PROBE_CLOCK` | guest_clock.cpp:81 |
| `PROBE_DIV0` | cpu_ticks_okapia.cpp:525 |
| `PROBE_FREEZE_DUMP` | probe_of.cpp:733 |
| `PROBE_INPUTLOG` | input_okapia.cpp:490 |
| `PROBE_JIT_COLDHIST` | ppc-jit-arm64.cpp:3865 |
| `PROBE_JIT_PCHIST` | ppc-jit-arm64.cpp:3875 |
| `PROBE_JIT_XLATE` | ppc-jit-arm64.cpp:3867 |
| `PROBE_PULSE` | cpu_ticks_okapia.cpp:859 |
| `PROBE_SND_TRACE` | probe_of.cpp:850 |
| `PROBE_SND_WAV` | probe_of.cpp:1087 |
| `PROBE_SPEED` | probe_of.cpp:974 |
| `PROBE_TRACEPC_ARM` | ppc-cpu.cpp:760 |
| `PROBE_TRACEPC_MEM` | ppc-cpu.cpp:763 |
| `PROBE_TRACEPC_MINTICKS` | ppc-cpu.cpp:759 |
| `PROBE_TRACEPC` | ppc-cpu.cpp:757 |
| `PROBE_TRAMP_STOP` | ppc-execute.cpp:151 |
| `PROBE_TRAPS` | cpu_ticks_okapia.cpp:352 |
| `PROBE_WATCH_APNAME` | ppc-jit-arm64.cpp:3564 |
| `PROBE_WD_DUMP` | ppc-cpu.cpp:774 |

## E — deleted, by file

- **audio.cpp**: `AUDIO_REFUSE` `AUDIO_VERSION` `HEADPHONE`
- **cdrom.cpp**: `DGLOG`
- **cpu_ticks_okapia.cpp**: `HLE_ALL` `HLE_FAKEACTIVE` `HLE_FINDACT` `HLE_FROM` `HLE_ONLY3A` `HLE_QUIET` `HLE_RET` `HLE_SLOW` `HLE_TICKS` `HLE_UNTIL` `HLE` `NATDUMP` `TIMEDBRA` `WATCH`
- **emul_op.cpp**: `AUDIOLOG` `CDTRACE_ALL_FROM` `CDTRACE` `GC_ARM` `NAMEREG_DUMP` `RAMDUMP` `TRAPDUMP_AT` `TRAPDUMP`
- **kernel_ppc.cpp**: `LIVE_LS` `LIVE_ROM`
- **main_okapia.cpp**: `KRNL` `NO_POLLWAIT`
- **name_registry.cpp**: `DLL` `NAMEREG` `NR_REUSE_NOETH` `NR_REUSE_NOROM` `NR_REUSE` `VIDEO_COMPATIBLE` `VIDEO_DISCOVERY` `VIDEO_NAME` `VIDEO_NODE_ONLY` `VIDEO_NODE`
- **ppc-cpu.cpp**: `68K_CALL` `68K_RANGE` `A7LOW_CTX` `A7LOW` `AT_DUMPFILE` `AT_PC` `C16` `CFMERR` `DS3_EXT` `DS3_MEM` `DS3_MINTICKS` `DS3_TARGET` `DS3_VAL` `DS3` `HEAPCHECK` `MACH` `MMWALK` `NRCODE_FILE2` `NRCODE_FILE` `NRLOG_FROM` `NRLOG` `R68_AT` `SHOT_DIR` `STACKPC` `USBSHIM` `VIDEO_EARLY` `WATCH478` `WD_GLUE`
- **ppc-execute.cpp**: `EXC_FROM` `FE0A_LOG` `KTRACE_500` `KTRACE_AEND` `KTRACE_ON` `KTRACE` `KT_MINTICKS` `KT_SRR0` `KT_VEC` `LATE_EXC` `NOIRQ` `RFI_EMU` `SC` `TW`
- **ppc-jit-arm64.cpp**: `JIT_DUMPAT` `JIT_HANDLERS` `JIT_INTERP` `JIT_NOWIN2` `JIT_NOWIN3`
- **probe_of.cpp**: `HEATHROW_BASE` `HEATHROW_LOGMAX` `OF_DEBUG` `OF_DISPLAY_DEV` `OF_DISPLAY_FB` `OF_DISPLAY_IRQ_LEVEL` `OF_DISPLAY_IRQ` `OF_DISPLAY_NODRV` `OF_DISPLAY_STDOUT` `OF_DISPLAY` `OF_MACIO_OLD` `OF_SOUND_COMPAT` `OF_SOUND_NOAAPL` `OF_SOUND_NOCHIP` `OF_SOUND_NOIRQ` `OF_USB` `SND_DUMP` `SND_IRQGATE` `SND_IRQLOG` `SND_LOG` `SND_NOABORT` `SND_PACE` `SND_POLL64` `SND_READLOG` `SND_YIELD` `VIA_LOG` `WATCH_68K` `WATCH_CODE` `WATCH_MAX` `WATCH_STK` `WATCH_TICKS`
- **rom_patches.cpp**: `EGRETLOG` `EMU_ORIG` `GRAFT_VECTORS` `HOST_OHCI` `PATCHLOG` `PATCHWRITE_RANGES` `PATCH_OFF` `PI_G3`
- **rsrc_patches.cpp**: `AWGC_ONLYFIRST` `AWGC_RENAME` `AWGC_SHEEP` `RSRCFIND` `RSRCLOG` `THNGLOG`
- **sheepshaver_glue.cpp**: `IRQSTAT` `IRQ_DROP_EXACT` `IRQ_DROP_MASK` `IRQ_DROP` `NK_RECDUMP`
- **video.cpp**: `VIDEO_CS70`

## Size

- `SheepShaver/src/audio.cpp` was a symbolic link to Basilisk II's. Patch 0034
  replaces it with a full copy (852 lines) for 20 lines of diagnostics, all of
  category E. Restoring the link removes all of it.
- About 170 lines name an E switch directly, and many of them are one-line
  blocks; the Okapia side adds about 560 lines under `OKAPIA_HOSTED` in
  cpu_ticks_okapia.cpp, most of them E.
- What remains is a New World Mac's own hardware and firmware: Open Firmware
  for the Trampoline, Heathrow, Burgundy and DBDMA, the processor's
  supervisor state, and the translator's windows. That is about 3,000 lines,
  to be cut into patches of 300 to 800.

## Names

| Now | Becomes |
|---|---|
| `kpx_cpu/probe_of.cpp` | `open_firmware.cpp` (client interface, device tree, graft), `heathrow.cpp` (interrupts, Cuda), `burgundy.cpp` (codec, DBDMA) |
| `probe_nk2`, `probe_nk2_ram/_rambase/_rombase` | `nk2_version`, `nk2_ram_size/_ram_base/_rom_base` |
| `probe_msr`, `probe_exception`, `probe_step_block` | `nk2_msr`, `nk2_raise_exception`, `step_block_fp_unavailable` |
| `probe_irp_page` | `nk2_inforecord_page` |
| `probe_imac()` | `newworld_is_imac()` |
| `ProbeLiveGraft/Stage` (kernel_ppc.cpp) | `VolumeRomLoad`, `TrampolineStage`; ProbeHfsPlusROM replaced by `HfsReadRomFile` |
| `PROBE_GETENV` | removed |

## Outcome

| Patch | What | Lines added |
|---|---|---:|
| 0049 `ppc-cpu` | The supervisor state NanoKernel 2 needs: MSR, SPRs, exceptions, FP-unavailable | 809 |
| 0050 `open_firmware` | Apple's Trampoline behind a synthetic Open Firmware; RTAS | 574 |
| 0051 `heathrow`, `burgundy` | A New World Mac's interrupt controller and sound chip, with DBDMA | 419 |
| 0052 `rom_patches` | The route's ROM patches, drivers and boot device; resource patches undone | 975 |
| 0053 `ppc-jit` | The translator on the route: windows, block bits, diagnostics | 809 |

About 3,600 lines against 0034's 4,875; about 430 of 0053's are diagnostics under `#if PPC_DIAGNOSTICS`. The five
build only as a whole. What changed besides the names:

- **A, gated on the route.** The VBL task, `DRVR_BOTH`, the Egret stub, the USB shim hook, the Heathrow and Burgundy
  registers (`vm.hpp`) and the XPRAM display reset depend on `nk2_version != 0`: SheepShaver's route (8.1 to 8.6) on
  the desktop runs as on the Pi again.
- **The ROM patcher.** A missed site still writes to `ROM_PATCH_SCRATCH` (was `PROBE_JUNK`) and is logged, but on
  SheepShaver's route the start then fails, as upstream's early returns did; the whole-image search stays everywhere.
- **0047.** The activeTime search runs from 9.1 on (SysVersion `$15A` >= 0x0910): on 8.6 and 9.0 the code is 68k
  `scod` and a scan of 256 MB found nothing three times per start.
- **B.** Seven `OKAPIA_TRAMPOLINE_*` variables between the parent and the stage's child, nothing else. The products
  cache is `trampoline-cache/`, tree version 3: a card's `probe-cache/` is not read and can be deleted.
- **D.** The 20 diagnostics as listed, under `OKAPIA_DIAGNOSTICS=1` (`make -C src/hosts/desktop
  OKAPIA_DIAGNOSTICS=1`, [Testing](../../contributing/testing-and-debugging.md)). A default build holds no
  `PROBE` or `OKAPIA_DIAG_` string.
- **Dead code found on the way**: `audio.cpp`'s copy (the link is back), the HFS+ reader of `kernel_ppc.cpp` (replaced
  by `HfsReadRomFile`), `cpu_ticks_okapia.cpp`'s HLE experiments, the audio peak pass, a second NanoKernel 2 detection
  in `main_okapia.cpp` (now `RomNanoKernel2()`, tested in `check_rom`), and `vsl_emulop`.

Checked headless on the desktop: 8.1, 8.5, 8.6, 9.0, 9.1, 9.2.2 and the 9.2.2 CD at the Finder; the same patch sites
missed (none on 8.x; 13, 14, 15 on 9.0, 9.1, 9.2.2); `check-ppc`, `check_rom` and the host tests pass. The Pi kernel
builds and boots 7.5.5 under QEMU; the route itself is desktop-only (`OKAPIA_HOSTED`).

Since 2026-12-07 (patch 0054, since folded into 0050) the stage of section B runs in the engine's own process on both hosts: no child, no
`OKAPIA_TRAMPOLINE`, `_DUMP`, `_BOOTDEV` or `_RAMSIZE` left; `trampoline_stage_here()` takes them as arguments
([on the Pi](nk2-on-pi.md)).
