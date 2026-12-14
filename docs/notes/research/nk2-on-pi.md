# The NanoKernel 2 route on the Raspberry Pi

> Study 2026-12-06; done 2026-12-07 as "option C": the Trampoline stage in the engine's own process, one path on both
> hosts (patch `0054`, since folded into `0049` to `0052`; `src/kernel/kernel_ppc.cpp`). Okapia paths are from the
> repository root; macemu paths are those of a tree with patches 0001 to 0053 applied. Background:
> [Mac OS 9.1 to 9.2.2](macos9-nanokernel2.md),
> [the switches' triage](nk2-switches-triage.md).

## In short

- **One path on both hosts.** At each start the PowerPC engine takes the startup volume's own "Mac OS ROM" file first.
  A file with NanoKernel 1 (8.5, 8.6) takes SheepShaver's route; one with NanoKernel 2 (9.0 to 9.2.2) takes the route
  through Apple's Trampoline. When its products are not cached, the Trampoline runs **in this process, before
  `InitAll`, on a CPU of its own**, then everything it touched is put back, and the start goes on. No child process, no
  board reset, no environment protocol.
- **Checked by a hash of the state the Mac's first instruction meets**: after a stage and from the cache, the same, on
  the desktop (byte for byte) and under QEMU `raspi3b`.
- **The child process was a convenience, not a necessity** ([why](#why-there-was-a-child-process)). A function that
  returns and a reset of a dozen statics replace it.
- **Memory is not the obstacle**: the route's addresses are routed in software by `vm.hpp`; Circle's MMU never sees
  them.
- **Physical Pi 4**: Mac OS 9.2.2 completed [both benchmark configurations](#physical-pi-4).
  The earlier [Pi kernel tests](#the-translator-on-the-pi-kernel) also cover 9.0 and 9.1 under QEMU.

## The start, as it runs now

`CKernelPPC::Run` (`src/kernel/kernel_ppc.cpp`), the same on both hosts:

1. `MacMemoryAllocate` (`:435`): Mac RAM first, as always.
2. `VolumeRomLoad` (`:129`, called at `:511`): the startup volume's `tbxi` file read (`HfsReadRomFile`), hashed
   (FNV-1a 64), copied to `/trampoline-cache/rom-<hash>.rom` when the copy is missing or of another size; the boot
   device (`cd:<entry>`, `disk:<entry>`, `disk`) and the products' name remembered. `OKAPIA_TRAMPOLINE_ROM` names the
   copy for the ROM load that follows.
3. `MacROMLoad` on that copy: decoded; a NanoKernel 2 sets `nk2_version` and Mac RAM at logical 0
   (`main_okapia.cpp:307-330`). Without a volume ROM, `romppc`, then `MacROMLoadFromVolume` (NanoKernel 1 only), then
   `rom`.
4. `TrampolineStage` (`:246`, called at `:542`): nothing for NanoKernel 1. For NanoKernel 2, the products
   `products-<hash>-<dev>-<MB>m-t<tree>-c1.bin` are taken if their size is `trampoline_products_size`; else
   `trampoline_stage_here(rom, <products>.part, bootdev)` (`sheepshaver_glue.cpp:1092`) runs the stage, the `.part` is
   renamed. `OKAPIA_TRAMPOLINE_PRODUCTS` names the file for the graft.
5. PVR, `InitAll` (`:569`): the disks open only now. `init_emul_ppc`: `nk2_setup` grafts the products
   (`rom_patches.cpp:2916-2932`).
6. `Nk2StateCheck` (`:303`, a test, off by default), then `emul_ppc`.

### The stage

- **Its own CPU.** `trampoline_here` is set before `new sheepshaver_cpu()`, so the translator stays off for it
  (`sheepshaver_glue.cpp:222`): the stage ends at the NanoKernel's entry, which only the interpreter's per-block hook
  sees. Its decode cache goes with the CPU.
- **Mac RAM nothing uses yet**: the Trampoline loads, decompresses and builds there, behind the fake Open Firmware.
- **A way out of `execute()`**: at the NanoKernel's entry `trampoline_nk_entry` writes the products and the loop leaves
  through `return_site` (`ppc-cpu.cpp:1040`). The Trampoline's own `exit` service sets `trampoline_quit`
  (`open_firmware.cpp:413`); the 90 s watchdog returns true (`ppc-cpu.cpp:726`); both leave the same way, with no
  products.
- **Then everything put back**: the CPU deleted, Mac RAM cleared, `trampoline_reset()` (`open_firmware.cpp:545`).

| What the stage touched | Put back by |
|---|---|
| The CPU, its decode cache | `delete` |
| Mac RAM (the Trampoline's work, the parcels) | `memset` of `RAMSize` |
| `trampoline_stage` (the per-block hook and the watchdog stay armed otherwise), `trampoline_stub`, `trampoline_quit` | `trampoline_reset` |
| The fake Open Firmware: nodes, instances, claims, counters, the LZSS address | `trampoline_reset` |
| RTAS's NVRAM partition | `trampoline_reset` |
| The watchdog's count and start time | `trampoline_watchdog_reset` (`ppc-cpu.cpp:717`) |
| The route's MSR, segment registers, SPRs (BATs, SDR1, SPRGs), decrementer, console line | `nk2_route_reset` (`ppc-execute.cpp:75`) |
| Heathrow: levels, events, mask, pulse, registers | `heathrow_reset` (`heathrow.cpp:30`): to `heathrow_init_`'s 68k mode, mask `0x80000000`, **not zero** |

The first version reset Heathrow's mask to zero: the state comparison found the one byte.

### The products file

One compact file of `0x182000` bytes whatever the RAM size: the page the Trampoline maps at logical `0x68fef000` at
+0, its HWInfo at +0x1000, its tree segment (logical `0x64000000`, 0x180 pages) at +0x2000
(`open_firmware.cpp:470`). Written straight through (FAT has no sparse files; Circle has no `ftruncate` worth the
name), closed, checked; on any failure removed. The sparse 87.5 MB `-t3.bin` before it is not read: `-c1` in the name.

### Failures

Each returns; the kernel logs it and halts (`kernel_ppc.cpp:542-547`), which leaves the message on the screen and the
card untouched. The cases: the ROM copy cannot be written (full card), the Trampoline's `exit`, the watchdog, a
product outside RAM, a write or a close that fails, a rename that fails, a NanoKernel 2 ROM named by `romppc` or `rom`
rather than by the startup volume (its products have no key). On Circle `exit()` is `halt()` with no word: no path of
the stage calls it any more.

### Data safety

- The stage runs **before `InitAll`**: no disk, no PRAM, no sound device is open. It writes `trampoline-cache/` only.
- Products are written as `.part`, then the old file is removed and the `.part` renamed. A stop at any instruction
  leaves at most a `.part` (rewritten from the start, `"wb"`, by the next stage) or no products: never a products file
  that is not whole, since the cache takes only the exact size.
- The ROM copy is taken only at the volume's file size; a copy cut short is written again.

## Why there was a child process

History, not a requirement. The probe ran the Trampoline in one run that dumped RAM at the NanoKernel's entry, then
started the Mac in a second that grafted the dump; the adaptive route automated those two runs by starting the same
executable on itself. The process gave a way out of `execute()` (`exit(5)`), a clean slate for every static, a
throwaway copy of the card and a contained failure, all for free. Circle has no process. The options were:

| | A: the desktop app makes the products | B: the kernel stages, then resets the board | C: the kernel stages, resets its own state, goes on |
|---|---|---|---|
| A card made by hand, no desktop | Cannot start 9.x | Works | Works |
| Follows the card's life (installers, RAM, releases) | No | Yes | Yes |
| First start of a volume | As fast as any | Stage + about 7 s of reset | Stage only |
| Paths | Two (desktop stages, Pi grafts) | Two (child on desktop, reset on Pi) | **One** |
| Cost | Nothing on the Pi | Reset and the same startup after it | A reset function per model the stage touches, and a test that proves it |

C, as a real New World Mac does it: Open Firmware runs the Trampoline in the machine's own memory and jumps into the
NanoKernel, with no restart between. Its risk is a static forgotten in the reset; the state hash is the answer.

## Tests

The state check ([Testing](../../contributing/testing-and-debugging.md#the-powerpc-diagnostics-stall-sampler-zero-divide-trap-and-the-nanokernel-2-route)):
`nk2statehash true` logs a hash of Mac RAM, the ROM area, SheepShaver's area, the screen, low memory, the kernel bank,
the graft, Heathrow, the route's registers and the GPRs at the first instruction, and each part's own;
`OKAPIA_STATE_DUMP` writes them on the desktop (`kernel_ppc.cpp`, `Nk2StateCheck`). A card with no products, stopped
at its hash, then the card that start left. Stopped at the hash, not later: a run that goes on to the Finder writes the
PRAM back, and the next start then meets another PRAM.

Desktop host (M-series Mac, `build/desktop/okapia --headless`, a fresh copy of each workspace volume):

| Volume | ROM file | Route | Stage | State, staged against cached | Finder |
|---|---|---|---|---|---|
| Mac HD 8.5 | 1.1.2 | SheepShaver's (NanoKernel 1) | none | (no NanoKernel 2) | yes |
| Mac HD 8.6 | 1.4 | SheepShaver's (NanoKernel 1) | none | (no NanoKernel 2) | yes |
| Mac HD 9.0 | 3.7 (NK 2.13) | Trampoline | 0.42 s | same, byte for byte | yes |
| The "9.0.4" CD (9.0) | 3.0 (NK 2.11) | Trampoline, `cd:8` | 0.54 s | same, byte for byte | yes |
| Mac HD 9.1 | 6.1 (NK 2.21) | Trampoline | 0.52 s | same, byte for byte | yes |
| Mac OS 9.2.2 | 8.7 (NK 2.27) | Trampoline | 0.51 s | same, byte for byte | yes |

QEMU `raspi3b`, the Pi kernel interpreted (`kernel8.img`, a 1 GB FAT card per volume, `nk2statehash true`):

| Volume | First start (no cache) | Staged against cached (each stopped at its hash) | To "Macintosh idle" | Screen |
|---|---|---|---|---|
| 8.5 | its own ROM 1.1.2, SheepShaver's route | (no NanoKernel 2) | 166 s, cached 456 s | Finder |
| 8.6 | its own ROM 1.4, SheepShaver's route | (no NanoKernel 2) | 223 s, cached 505 s | Finder |
| 9.0 | stage 5 to 22 s | same, `22b5a7ea…` | 1,173 s, cached 723 s | Finder |
| 9.1 | stage 5 to 19 s | same, `37aceb5c…` | 359 s, cached 297 s | Finder |
| 9.2.2 | stage 5 to 20 s | same, `59980acb…` | 163 to 1,748 s | Finder |

The times are those of a host running up to ten QEMUs at once; they say nothing about a Pi.

The other checks:

- **An abrupt stop in the stage** (QEMU, SIGKILL): 3 s in, the card keeps the ROM copy and no products; at the
  NanoKernel's entry, a `.part` of 0 bytes. Either way the next start stages again, writes 0x182000 bytes, leaves no
  `.part`, and meets the same hash (9.1, 9.2.2).
- **A failure that returns** (desktop, a read-only `trampoline-cache/`): `NK2 TRAMP: cannot write …part`, "the stage
  failed", exit after 3 s, nothing written; the same card writable then starts.
- **Restart** (QEMU, Special → Restart driven through the monitor): Cuda's restart, the disk closed, the board reset,
  the same volume again, products `(cached)`, the hash of a cold start, "Macintosh idle".
- **Host tests** (`make -C tests/host`): pass, `check-ppc` included (jit-test's stubs follow the new symbols).
- **The translator on the Pi** (`OKAPIA_JIT_PPC=1`, `jitppc true`): 8.6, 9.0, 9.1 and 9.2.2 at the Finder under
  QEMU, after two fixes ([below](#the-translator-on-the-pi-kernel)). The stage itself always runs interpreted.

Two things the tests found on the way, both fixed:

- **Time ($20C) is in Mac RAM on this route**, and the 1 Hz tick, started before the first instruction, writes the
  host's clock there: under QEMU, where seconds pass before the Mac starts, the hash changed from run to run whatever
  the path. The hash leaves those four bytes out.
- **Mac RAM was not cleared on the Pi.** `MacRamClaim` handed over the heap's block as it was: noise at power-on, the
  last Macintosh after a Restart (a board reset keeps DRAM). The desktop's `mmap` gives zero pages. Now both clear
  it at every claim (`mac_ram_circle.cpp`, `board_desktop.cpp`): a start meets the same RAM after a Restart as cold.

## The translator on the Pi kernel

Two causes, neither in the translated code. Found by sampling the PowerPC PC, `Ticks` and the run mode at the seam's
five-second line.

- **The NanoKernel 2's decrementer was never served under translated code.** The loop serves the decrementer, the
  Heathrow line and the sound DMA when `jit_polled` says the host's poll has just run the seam (`ppc-jit-arm64.cpp`,
  0053). kpx's own `jit_ppc_host_poll`, the desktop's, set it; Circle's (`jit_ppc_circle.cpp`) predated the route
  and did not. 9.x then waited for its decrementer: `Ticks` at 42, the same PC (`20318d98`) at every sample, 137,000
  block entries a second. There is now one poll for both hosts, Okapia's, which sets the flag
  ([jit-ppc](jit-ppc.md#host-side)). SheepShaver's route (8.6) never needed it: its interrupt comes by `spcflags`.
- **The Mac's tick stopped for good, once.** One 8.6 run in five stayed at "Starting Up": the tick's and the video's
  lines stopped at 77 s while the seam's went on for 23 minutes, and the translator's `flags` exits stayed constant.
  The fine timer's deadline had been written after it had passed: the system timer matches on equality, so the next
  match was 71 minutes away. QEMU pauses its virtual CPU while it retranslates code the guest writes, which the
  translator does all the time. Every re-arm is now checked ([Architecture](../../project/architecture.md#timing));
  `OKAPIA_TICK_MISS_TEST=300` reproduces the freeze without the check and reaches the Finder with it.

Not checked under QEMU, which runs stale instructions without complaint: the cache maintenance after emission. The
self-test (`JIT_PPC_SELFTEST`) is what proves it, on a board.

## Memory

- **The same layout on both hosts**: `MacLayoutPlan`, RAM at guest `0x10000000`, the ROM area after it, Kernel Data
  banked ([PowerPC engine](../../topics/engine-powerpc.md#memory-layout)); the route shows that RAM at logical 0.
- **Every route address is a software route**: `vm_do_get_real_address` (`vm.hpp`) sends logical `[0, nk2_ram_size)`
  to the block's RAM, `[0x68fb0000, 0x69400000)` to `gKernelBank`, `0x64000000` to `gGraft64`, Heathrow and Burgundy
  to their register arrays. Circle's translation tables are untouched.
- **256 MB at most**, enforced (`main_okapia.cpp:318-322`).
- **Mac RAM is cleared at every claim** (`MacRamClaim`), on both hosts: DRAM holds noise at power-on and the last
  Macintosh after a Restart.
- **The stage adds nothing lasting**: it works in Mac RAM, which it clears; its CPU is freed; the ROM file's 8 MB read
  buffer is freed before the ROM loads. `.bss`: `gKernelBank` 0x450000 and `gGraft64` 0x180000, in every kernel since
  0049. The kernel image: 3,312 KB interpreted, 3,364 KB with `OKAPIA_JIT_PPC=1` (10.1 MB with `.bss`, 16 MB reserved).
- **The translator arena is sized by its first claimant** (`execmem_circle.cpp:73-90`): after a hand-over from the 68k
  engine, a larger PowerPC claim is refused. Not met in these tests (each started straight on the PowerPC engine).

## Devices

| Device | On the Pi |
|---|---|
| Heathrow | A register model in the CPU thread: no interrupt context, no Circle device |
| Burgundy and DBDMA | Frames from the CPU thread; a 90 ms lead into a 100 ms Circle queue. QEMU has no sound: to be heard on a Pi |
| Cuda power commands | Shut Down halts; Restart is a board reset, back to the menu, like every PowerPC Restart on the Pi |
| Input (`OKVB` VBL task) | Recorded at USB interrupt time, drained at the seam |
| Ethernet | `OKVB` does not service `INTFLAG_ETHER`: no network on 9.x, desktop included |

## Going round more than once

- **The PowerPC engine starts once per boot on the Pi** (`Run()` returns `OkapiaReboot` after `emul_ppc`), and once
  per process on the desktop (a Restart re-executes it). So a second stage in one process does not happen today; the
  reset still covers it (the watchdog's clock, the Open Firmware's vectors, `s_Live*`), for the day a restart stays in
  place.
- **A Restart from 9.x** is a board reset: the next start finds the products cached and does not stage.
- **The Startup Disk control panel choosing another volume**: the next start has another key, stages once, caches.

## Physical Pi 4

On 2026-12-14 a 4 GB Pi 4 at 1.5 GHz ran Mac OS 9.2.2 through three Speedometer rounds in each mode.
The median CPU rating rose from 3.77 interpreted to 43.88 translated, **11.6×**. Relative to the
iMac G3 record the translated score was **2.9×**. These figures compare different baselines.
See [Speedometer results](../../contributing/benchmarks.md#results).

On the same System, the [storage tests](../../topics/storage.md#fast-seek-a-map-of-the-clusters-not-a-cache)
measured boot to `Macintosh idle` at 36.83 s before the file map reuse and whole-file read changes,
29.49 s after. This is a separate four-boot comparison of two kernels.

## Open questions

- Test 9.0 and 9.1 on a physical Pi 4 and the full route on Pi 5.
- Compare time to the Finder with and without translation and record the board cache self-test separately.
- Sound on hardware (the user listens).
- Five Restarts on hardware, Shut Down, keyboard and mouse, the shared folder.
- The translator arena after a hand-over from the 68k engine.
- 0049's `vm.hpp` cost on SheepShaver's own route, Speedometer on a Pi 4 before and after.
