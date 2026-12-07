# The NanoKernel 2 route on the Raspberry Pi

> Study, 2026-12-06. No code changed, no emulator run, nothing built. Read against branch `system9` with the
> uncommitted patches 0049 to 0053. Okapia paths are from the repository root. macemu paths are those of a tree with
> patches 0001 to 0053 applied (`SheepShaver/src/...`). Background: [Mac OS 9.1 to 9.2.2](macos9-nanokernel2.md),
> [the switches' triage](nk2-switches-triage.md).

## In short

- **Three things keep the route on the desktop**: the Trampoline stage runs in a child process; the parent and the
  child speak through the environment; and the stage ends, or fails, with `exit()`. Everything else, the device models,
  the graft, the kernel bank, is already compiled into every Pi kernel, and idle there.
- **Required: the stage runs inside the kernel, then the board resets.** A card can be made by hand from a release's
  zip, with no desktop app ever involved, so the Pi must make its own products. One cache format serves both hosts: a
  card on which the desktop already started a volume has its products, as a bonus.
- **The child process was a convenience, not a necessity.** It is the probe's two manual runs automated, and a free
  reset of everything the Trampoline leaves behind ([why](#why-a-child-process-on-the-desktop)). On the Pi the same
  reset is a board reset.
- **Memory is not the obstacle.** The route's addresses are routed in software by `vm.hpp`; Circle's MMU never sees
  them. It costs 5.8 MB of `.bss` that every Pi kernel already carries.
- **Speed is the biggest risk.** Interpreted, a Pi 4 is a Power Mac 6100/60. 9.1 should start in one to two and a half
  minutes on a Pi 4, about half that on a Pi 5; 9.2.2 wants the translator, which has never run on a Pi.

## What keeps the route desktop-only

| Dependency | Where | On the Pi today | What the Pi needs |
|---|---|---|---|
| The Trampoline stage is a child process: `_NSGetExecutablePath`, `posix_spawn`, `waitpid`, success is exit status 5 | `src/kernel/kernel_ppc.cpp:248-339` (`:268`, `:318`, `:325`, `:329`) | Not compiled (`#ifdef OKAPIA_HOSTED`, `:64`) | No processes. The stage in the kernel, then a reset ([option B](#option-b-the-stage-in-the-kernel-then-a-board-reset)) |
| Parent and child speak through the environment: `OKAPIA_TRAMPOLINE`, `_DUMP`, `_BOOTDEV`, `_RAMSIZE`, `_ROM`, `_PRODUCTS`, `_GRAFTED`, `_NOCACHE` | `kernel_ppc.cpp:137-150`, `:236-237`, `:263`, `:280-284`, `:335`, `:411`, `:508`; `open_firmware.cpp:254`, `:466`; `sheepshaver_glue.cpp:220`, `:1076`; `rom_patches.cpp:1698`, `:2832`, `:2916` | The macemu side is compiled and reads `getenv`, which answers nothing | Circle's newlib has `setenv`/`getenv`, empty at power-on; `JitPpcPrepare` already fills it (`src/hosts/circle/jit_ppc_circle.cpp:76-99`). The comment at `kernel_ppc.cpp:81` ("neither posix_spawn nor an environment") overstates it. A first port could `setenv`; the clean form is a small C interface (`nk2_products_path()`, a stage flag) |
| The stage ends with `exit(5)`, fails with `exit(1)`, `exit(3)`, `_exit(9)` | `ppc-cpu.cpp:809-817`, `:803`; `open_firmware.cpp:407`, `:424`; `rom_patches.cpp:2922` | On Circle `exit()` ends in `_exit()`, which is `halt()`: a silent stop (`external/circle-stdlib/libs/circle-newlib/libgloss/circle/_exit.cpp:12-16`) | The stage's end as a function that writes the products then resets the board; each failure logged and back to the firmware ("no silent stubs") |
| The child runs on a throwaway copy of the card (`--work-dir` in `TMPDIR`) | `kernel_ppc.cpp:274-277` | No copy is possible | A stage that opens nothing for writing: no `DiskInit`, no `XPRAMExit`, no sound claim ([below](#option-b-the-stage-in-the-kernel-then-a-board-reset)) |
| The startup volume's ROM file is copied to `trampoline-cache/rom-<hash>.rom` so that `MacROMLoad` and the child can open it by name | `kernel_ppc.cpp:200-231`; `open_firmware.cpp:424-425` | `HfsReadRomFile` is shared code (`src/common/hfs_volume_okapia.cpp:1402`), already used on the Pi (`main_okapia.cpp:351-389`) | Read the file into memory; `trampoline_load` takes a buffer, not a path. No ROM copy on the card |
| The products are a sparse file of 0x5780000 bytes (87.5 MB) for about 1.5 MB of data; the cache check is its size | `open_firmware.cpp:464-495` (`:493` `ftruncate`); `kernel_ppc.cpp:262` | FAT32 has no sparse files: Circle's `ftruncate` (`libgloss/circle/io.cpp:725`) extends with real clusters | A compact file of three parts (4 KB, 4 KB, 1.5 MB) with a header; tree version 4. On a FAT card the desktop writes the same 87.5 MB today |
| The volume's own ROM first | `kernel_ppc.cpp:503-512` (hosted); `src/common/okapia_menu.cpp:121-126` (`bVolumeRomFirst`) | `romppc` first, then the volume's file, which is refused if it carries NanoKernel 2 (`main_okapia.cpp:378-385`) | The desktop's order. `MacROMLoadFromVolume` accepts a version 2 file when products exist and does `MacROMLoad`'s NanoKernel 2 setup (`main_okapia.cpp:310-330`) |
| `romppc` naming a version 2 file | `main_okapia.cpp:310-330` sets `nk2_version` whatever the host | **A hazard today**: the route starts with no products, so no tree segment (`rom_patches.cpp:2832`) and boxFlag 61 (`:1698`). Untried | Refused without products, as `MacROMLoadFromVolume` refuses |
| Back to the boot menu after a Restart | `main_okapia.cpp:527-531` (`OKAPIA_REBOOT_TO_MENU`) | `reboot()` goes through the firmware anyway | Nothing |
| Diagnostics, flight recorder, fast start, a 2^18 translator table | desktop Makefile (`OKAPIA_DIAGNOSTICS`, `PPC_JIT_BLOCK_BITS=18`); `kernel_ppc.cpp:358-382`; `src/common/guest_clock.cpp:202` | Off or absent | Not needed to run. Fast start would want a preference, not `getenv` |

`open_firmware.cpp`, `heathrow.cpp` and `burgundy.cpp` reach the Pi kernel through `#include` at the end of
`sheepshaver_glue.cpp` (`:1421-1423`), not through the Makefile. The triage's "the Pi kernel builds and boots 7.5.5"
covers them.

## The Trampoline's products: who makes them

### What they are

- **Three regions of RAM at the NanoKernel's entry**: the page the Trampoline maps at logical `0x68fef000` (interrupt
  tables, group table), its HWInfo, and its tree segment, 0x180 pages at logical `0x64000000`
  (`open_firmware.cpp:464-495`). The graft reads exactly these three (`rom_patches.cpp:2916-2926`).
- **Their key**: an FNV-1a 64 of the ROM file, the boot device (`cd:<entry>`, `disk:<entry>` or `disk`, the entry being
  the first `Apple_HFS` of the partition map), the Mac RAM in MB, and `TRAMPOLINE_TREE_VERSION` 3
  (`kernel_ppc.cpp:177-221`).
- **No host value in them.** The fake tree (`open_firmware.cpp:133-290`) depends on the RAM size and the boot path only;
  the cpu node's 1 GHz and the clocks are constants. Products made on the desktop should graft on the Pi unchanged, if
  both run the same `open_firmware.cpp`. Whether two stages give the same bytes (RTAS `get-time-of-day` is answered
  from the host clock, `:512`) is unchecked.

### Why a child process on the desktop

A convenience that history made, not something the Trampoline requires.

- **It began as two manual runs.** The probe ran the Trampoline in one run that dumped RAM at the NanoKernel's entry
  (`PROBE_TRAMP`, `PROBE_TRAMP_DUMP`), then started the Mac in a second run that grafted the dump (`PROBE_GRAFT`)
  (`compat-assets/probes-os9/nk2-loader-design.md:361-362`, `:450-451`). For a while the products were frozen files.
- **The adaptive route automated those two runs** by starting the same executable on itself (`:3038-3044`): "the stage
  ends by dumping and exiting, so it cannot share the engine's start".
- **What the process buys, for free:**
  - **A way out.** kpx's `execute()` never returns while the Mac runs. The stage's end is `exit(5)`
    (`ppc-cpu.cpp:809-817`); in one process it would need its own exit from the CPU loop.
  - **A clean slate.** The child ran a whole start: `InitAll`, the ROM decoded and patched, Mac RAM written over by
    the Trampoline, `SheepMem` reserved, and statics set once (`trampoline_stage`, the fake tree, Heathrow, the
    watchdog's clock, `nk2_version`). None of it is built to run twice in one process: SheepShaver has no restart path
    upstream (`kernel_ppc.cpp:610-624`), and a 9.x Restart is a fresh process for the same reason
    (`nk2-loader-design.md:1745-1756`). Ending the process undoes all of it.
  - **The card untouched.** The child works on a throwaway copy of the card (`kernel_ppc.cpp:274-277`), so its disks
    and PRAM write nothing real.
  - **A contained failure.** A Trampoline that hangs dies on its watchdog (`ppc-cpu.cpp:710`, `:803`) without the
    parent.
- **Without a process**, each of these is work: an exit from `execute()`, a reset of every static and of RAM and ROM,
  a stage that opens nothing for writing. Possible, but it is exactly the "goes round more than once" risk
  ([below](#going-round-more-than-once)). On the Pi a board reset gives the same clean slate the process gives on the
  desktop, which is why option B resets.

### Option A: the desktop app makes them for the card

- **Half of it exists.** The desktop app can take an SD card as its workspace, and the Mac then runs from the card as on
  the board ([Desktop](../../topics/desktop.md), "An SD card as the workspace"). The route writes `trampoline-cache/`
  through `CardPath` (`kernel_ppc.cpp:200`): starting a 9.x volume once from the app leaves its products on the card.
- **What it lacks.** A deliberate step: *Prepare the Card* installs Okapia and runs no Mac OS. The compact format: today
  each products file is 87.5 MB on FAT. The same key on both hosts: the desktop picks CD or disk from `OKAPIA_BOOT` or
  `bootdriver` (`kernel_ppc.cpp:153-160`), the Pi from its chooser (`CardBootVolume`, `kernel_ppc.cpp:524`), and the
  boot menu may change the RAM in memory only (`:409-414`).
- **Its limit is the card's life.** The Pi changes what the key covers. Installers write ROM files: 9.1's puts 6.1,
  9.2.2's update puts 8.7 ([installers](macos9-nanokernel2.md#the-rom-and-system-matrix-the-retail-installers-probe-2026-12-05-to-06)).
  A volume copied later, a RAM change, a release with a new tree version: each is a miss. On a miss the Pi cannot start
  the volume, and a Pi owner without a Mac never can.
- **And it is not always there.** Okapia can be put on a card by hand, from a release's zip: no desktop app ever sees
  that card. A cannot be the route; it is at most a cache the desktop happened to leave.

### Option B: the stage in the kernel, then a board reset

1. The firmware chooses a volume. The kernel reads its ROM file, computes the key, finds no products.
2. Stage mode: Mac RAM at logical 0 (`MacROMLoad`'s setup), the CPU, the Trampoline loaded from the buffer, the
   interpreter (the translator stays off for the stage, as on the desktop, `sheepshaver_glue.cpp:218-223`).
3. At the NanoKernel's entry (`ppc-cpu.cpp:1016-1020`): the products written as `.part`, flushed, renamed; then the
   board resets, as a Mac Restart does (`main_okapia.cpp:520-534`).
4. The next start finds them and grafts.

**Why a reset, not a second start in the same boot.** The PowerPC engine never starts twice in one boot on the Pi:
every end is `QuitEmulator()`, which halts or reboots and never returns (`main_okapia.cpp:472-538`), and `Run()` returns
`OkapiaReboot` after `emul_ppc` (`kernel_ppc.cpp:610-624`: "a second InitAll() over a torn-down nanokernel is
untested"). The stage leaves RAM written over, a decoded and patched ROM, `nk2_version` set, and the statics listed
[below](#going-round-more-than-once). A reset costs about seven seconds of the Pi's firmware
([Startup](../../topics/startup-and-shutdown.md#restart-from-mac-os)), once per ROM file, boot device, RAM size and
tree version.

**What it needs.**
- A stage flag in place of `OKAPIA_TRAMPOLINE`, and `trampoline_load` from a buffer.
- A minimal start. The desktop child runs the whole `InitAll`, which on the Pi would open the volumes read-write, claim
  the sound device for a guest that will not use it, and start the video. What the Trampoline needs is the CPU, Mac RAM
  and the decoded ROM. Which part of `InitAll` it really needs is to be measured on the desktop first.
- The watchdog: 90 s of wall clock (`ppc-cpu.cpp:710`), then `_exit(9)`. Fine on the desktop's 2.3 s
  ([adaptation](macos9-nanokernel2.md#the-route-adapts-to-the-startup-volume-probe-2026-12-02)); unknown on a Pi.
- A line on the firmware's screen while it runs, and the same startup after the reset without asking again.

**Its cost.** The desktop's 2.3 s include a process, `InitAll` and the Trampoline's LZSS decompression of the toolbox,
interpreted. Scaled by the ratio below, 10 to 40 s on a Pi 4. The stage's instruction count is not measured.

### Compared

| | A: the desktop makes them | B: the kernel makes them, then resets |
|---|---|---|
| Works on a Pi alone | No | Yes |
| Follows the card's life (installers, RAM, releases) | No: a miss is a volume that cannot start | Yes: a miss costs one stage and one reset |
| Pi code | Key and graft only | Key, graft, stage mode, minimal start, reset |
| `exit()`, environment, process | None on the Pi | The stage's end made a function |
| First start of a volume | As fast as any | 10 to 40 s more (estimate), plus about 7 s of reset |
| Data safety | The desktop writes the card | The Pi writes `trampoline-cache/` before any volume is open |

**B is required, since a card made by hand never meets the desktop; A's cache comes with it.** One key function in common code, one compact file. Then whatever the
desktop already wrote on a card is used, and the Pi makes the rest.

### The key on the Pi

| Part | On the Pi |
|---|---|
| ROM file hash | `HfsReadRomFile` into memory, FNV-1a there: no copy |
| Boot device | The partition map's first `Apple_HFS` entry (`HfsVolumeEntry`, today a hosted static, `kernel_ppc.cpp:114-127`), and CD or disk as the chooser answered. Both hosts must call one function |
| RAM | `ramsize` as allocated, 16 to 256 MB (`main_okapia.cpp:318`) |
| Tree version | A constant in `open_firmware.cpp` itself, not in `kernel_ppc.cpp`, so that the side that builds the tree names it |

A host test (`tests/host`) can then check that both hosts name the same file for the same card.

## Memory

- **The layout is the same on both hosts**: `MacLayoutPlan`, RAM at guest `0x10000000`, the ROM area after it, Kernel
  Data banked ([PowerPC engine](../../topics/engine-powerpc.md#memory-layout)). The route then shows that RAM at logical
  0 (`main_okapia.cpp:324-329`).
- **Every route address is a software route, not a mapping.** `vm_do_get_real_address` (`vm.hpp:256-293`) sends logical
  `[0, nk2_ram_size)` to the block's RAM, `[0x68fb0000, 0x69400000)` to `gKernelBank`, `0x64000000` to `gGraft64`,
  `0x5fffe000`/`0x5ffff000` to the InfoRecord and EDP pages, Heathrow and Burgundy (`0xf3000000` +) to their register
  arrays, `0x68000000` and `0xffc00000` to the ROM. None of them is ever a host address; Circle's translation tables
  are untouched. The only MMU change Okapia makes is the translator's PXN bit (`src/hosts/circle/execmem_circle.cpp`).
- **256 MB at most**, enforced (`main_okapia.cpp:318-322`): logical RAM must stay below the block at `0x10000000`. That
  is the settled 256 MB.
- **Mac RAM is still allocated first** (`kernel_ppc.cpp:427`, before USB at `:432`). The stage would add an 8 MB read
  buffer for the ROM file (`kernel_ppc.cpp:100-101`) and the Trampoline's vectors, at start, outside any hot path.
- **`.bss`: 5.8 MB in every Pi kernel**, route or not: `gKernelBank` 0x450000 (`main_okapia.cpp:91`, was 8 KB of
  `gKernelData` before 0049) and `gGraft64` 0x180000 (`open_firmware.cpp:26`). Against `KERNEL_MAX_SIZE` 16 MB
  (`scripts/build-libs.sh:49`, checked at `src/kernel/Makefile:733-741`): the 2026-11-30 kernel ended 3.9 MB above
  0x80000 with its `.bss`, so about 9.7 MB now. It fits.
- **The 4 MB image**: 3.39 MB on 2026-11-30, before the route. 0049 to 0052 add about 2,800 lines, 0053 another 800
  with `OKAPIA_JIT_PPC=1`. To measure; it may be close.
- **1 GB**: the block is `ramsize` + 24 MB (`src/common/mac_ram_okapia.h:29`). The translator at 2^18 is 64 MB of code,
  16 MB of table and 8 MB of source words; at 2^17 half that (`ppc-jit-arm64.cpp:911-915`, `:3912`). Either fits.
  **But the code arena is sized by its first claimant** (`execmem_circle.cpp:73-90`, "the first claim must be the
  largest"): after a hand-over from the 68k engine, whose translator took 16 MB, a larger PowerPC claim is refused. The
  arena must be sized for both at the first claim.
- **Found on the way: 0049 lengthened every memory access on SheepShaver's own route.** Before it, two tests came
  before the block's own; now about ten (0049's `vm.hpp` hunk): that route's RAM is at `0x10000000`, so every access
  falls through the route's tests. Memory already costs the Pi's interpreter 24 %
  ([PowerPC engine](../../topics/engine-powerpc.md#cpu-kpx_cpu-interpreted)). Measure 7.6.1 on a Pi 4 before and after;
  if it shows, one `nk2_version` branch in front of the route's tests.

## Devices

| Device | How it runs | On the Pi |
|---|---|---|
| Heathrow interrupts | Registers modelled on the guest's loads and stores, serviced from the CPU's interrupt check; state in statics (`heathrow.cpp:16-19`, `:101-106`) | All in the CPU thread: no interrupt context, no Circle device. Works as is |
| Burgundy and DBDMA | Frames pushed by `AudioWriteFrames` from the CPU thread (`burgundy.cpp:154`, `src/common/audio_okapia.cpp:295-316`), the DMA advanced every 500 µs of host time (`burgundy.cpp:228-234`, called at `ppc-execute.cpp:1526-1527`) | The device is claimed at `AudioInit` (`audio_okapia.cpp:148`) and the guest does use it on this route: the rule holds. **The lead is 90 ms (`burgundy.cpp:28`) against a 100 ms Circle queue (`audio_okapia.cpp:39`)**, and what does not fit is dropped (`:290-293`). Tuned on CoreAudio: to be heard on a Pi |
| Cuda power commands | `nk2_egret` → `QuitEmulator()` (0052, `rom_patches.cpp`) | Shut Down halts through `BoardPowerOff`; Restart is a board reset (`main_okapia.cpp:520-538`). No in-place restart on this route, on any host ([why](macos9-nanokernel2.md#shut-down-and-restart-cudas-power-commands)) |
| VBL task `OKVB` | `OP_IRQ`'s work from a 60 Hz VBL task, in the Mac's interrupt context, in the CPU thread (`emul_op.cpp:76-123`) | Input is recorded at USB interrupt time and drained at the seam, then `ADBInterrupt` runs here: neither `adb.cpp` nor the card is touched from an interrupt. **It services ADB, audio and serial, not `INTFLAG_ETHER`** (`OP_IRQ` does, `emul_op.cpp:393-396`): the network on 9.x is unserviced, desktop included |
| Boot-device answers | `nmrg`/`dvrf`/`ofpt` from `disk.cpp`/`cdrom.cpp` (0052); the bootpath is baked into the products | Host-free. The Pi's key must name the same boot device the products were made for |
| XPRAM display reset | `src/common/xpram_okapia.cpp:85`, on `nk2_version` | `MacROMLoad` sets `nk2_version` before `InitAll` reads the PRAM. Works as is |
| The 60 Hz tick | `TriggerInterrupt()` from the tick handler; `HandleInterrupt` returns at once on the route (`sheepshaver_glue.cpp:1113-1116`) | One wasted visit a tick, as on the desktop. The "Ticks 15 % slow" rearm (side session `ticks-slow-ppc`) is not on this branch; when it lands it needs `if (nk2_version) return` |
| Idle | `MSR[POW]` calls `GuestClockIdle` only (`ppc-execute.cpp:161`) | No host wait: the core spins at idle, as on SheepShaver's route |

## Speed

**What is known.**
- On the desktop the interpreter runs the route at 100 to 177 MIPS (`macos9-nanokernel2.md:564`).
- A 9.1 start without waits executes about 1.5 G instructions interpreted (side session `nk2-jit`); Blue counts about
  a billion for the 9.1 CD (`macos9-nanokernel2.md:926-929`).
- Single-core, a Pi 4 is 6.3× behind an M4 on Speedometer's CPU, interpreted 68k, and 12.45× in Geekbench
  ([Benchmarks](../../contributing/benchmarks.md#raspberry-pi-4-against-the-macbook-pro-m4)). The Pi 4's interpreted
  PowerPC engine scores as a Power Mac 6100/60 (benchmarks, rev2); a Pi 5 about twice a Pi 4
  (`engine-powerpc.md:418`).

**Estimate.** The route at 10 to 30 MIPS on a Pi 4, 20 to 60 on a Pi 5. 9.1 to the Finder: 35 to 150 s of CPU on a Pi 4,
half on a Pi 5; on a slow host the clock waits that pace the desktop overlap the work. Each Restart adds about 7 s of
reset. Officially 9.1 still ran on 601 machines like a 6100; 9.2 asked for a G3. So: 9.1 usable but slow on a Pi 4,
fair on a Pi 5; 9.2.2 below its own requirements without the translator.

**What the translator needs.**
- **The table.** 2^16 slots is 32 K translations (`BLOCK_MAX`, `ppc-jit-arm64.cpp:920-921`), against about 118 K to the
  Finder: six or seven flushes. On the desktop 37 to 42 % of translations were redone, and translating took 0.45 s
  against 0.19 s with no flush (`macos9-nanokernel2.md:602-608`; side session `nk2-jit`): a few seconds on a Pi 4,
  not a failure. 2^17 halves the flushes for 44 MB.
- **The arena**, sized for both translators at the first claim ([memory](#memory)).
- **The series on a Pi at all.** jit-ppc has never run on a Pi ([PowerPC JIT](jit-ppc.md), 2026-11-30: "Not done:
  everything on the Pi 4"). That comes first, on SheepShaver's route.
- On the desktop the JIT runs 2.0 to 2.45 G instructions a second; a sixth to a twelfth of that is G3 territory.

## Going round more than once

- **On the Pi the PowerPC engine starts once per boot.** So the route's process-lifetime state is safe there, as it is
  in a desktop process: `vbl_task` (`emul_op.cpp:76`), Heathrow's `hw_*` and its static constructor
  (`heathrow.cpp:18`, `:101-106`), Burgundy's channels, `rtas_nvram` (`open_firmware.cpp:499`), `trampoline_stage`,
  the watchdog's start time (`ppc-cpu.cpp:710-716`), `nk2_version`, which nothing clears (`main_okapia.cpp:324`),
  `gKernelBank`, cleared only in `MacMemoryAllocate` (`:212`), and the graft's `SheepMem` reservations.
- **What would break it:**
  - **Option B without a reset.** All of the above, plus the decoded and patched ROM and RAM written by the
    Trampoline. Hence the reset.
  - **The other engine.** A hand-over from the 68k engine leaves the PowerPC half fresh (its first start this boot), but
    the shared half carries over: the sound device (board-owned, fine), the Mac block (claimed once for either engine,
    fine), **the translator arena (sized by the 68k engine: breaks a larger PowerPC claim)**.
  - **A Restart from 9.x** is a board reset: it must come back to the same startup, and find the products cached rather
    than stage again.
- **Five restarts in a row** on the Pi are five board resets: each must start without a stage line in the log.

## Plan

| Stage | What | Proves | Headless test |
|---|---|---|---|
| 0, desktop only | Compact products (tree version 4), the key in common code, `trampoline_load` from a buffer, the stage's end as a function (the child still exits), a minimal start for the stage | Format, key, minimal start; the stage's instruction count | `tests/host` for the key; 9.0, 9.1, 9.2.2 and the 9.2.2 CD to the Finder headless; old and new products compared |
| 1, Pi grafts | The Pi reads `trampoline-cache/` with the shared key, the volume's own ROM first; a version 2 file without products refused | The graft, NanoKernel 2, Heathrow and the drivers on Circle | QEMU `raspi3b` with products copied from the desktop: `screenshot.sh` to the Finder (long timeout), `run-test.sh` on a copy of an installed 9.1 disk |
| 2, Pi stages | Stage mode, products written `.part` then renamed, board reset, same startup | A Pi alone starts 9.x | QEMU: a card with no cache, stage, reset, Finder; a kill during the stage leaves no products and stages again; the next start uses the cache |
| 3, hardware | Pi 4 and Pi 5 | Sound (the user listens), Shut Down, five Restarts, keyboard and mouse, shared folder, network (expected to fail) | QEMU cannot: no sound output, no speed |
| 4, speed | `perfreport` MIPS and time to the Finder, interpreted; then the translator after its own Pi validation, arena sized for both, 2^16 against 2^17 | Whether 9.x is usable, and on which board | On hardware only |

Independent of these, and first: 0049's `vm.hpp` cost on SheepShaver's route, Speedometer on a Pi 4 before and after.

## Open questions

- How many instructions the stage runs, and so its time on a Pi.
- Which part of `InitAll` the Trampoline needs.
- Whether two stages of the same file give the same bytes (`get-time-of-day` is answered from the host).
- How long QEMU `raspi3b` takes to bring 9.1 to the Finder interpreted: it sets the tests' timeouts.
- Whether the route logs the first idle (`idle_wait`), or the tests must judge by the screen.
- How the Pi's firmware comes back to the same startup after the stage's reset and after a 9.x Restart.
- Whether a 90 ms lead into a 100 ms Circle queue plays whole on a Pi.
- Ethernet on the route: `OKVB` does not service `INTFLAG_ETHER`.
- The Startup Disk control panel choosing another volume: the next start has another key.
- Whether a desktop step that prepares products for a card is still worth a button once the Pi makes its own.
