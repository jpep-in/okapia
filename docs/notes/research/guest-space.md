# The PowerPC engine's whole guest space, mapped (plan, 2026-12-11)

**Status: steps 1, 2 and 4 built on the desktop, behind `OKAPIA_GUEST_SPACE=1`; steps 3 and 4
measured on the Pi 4, behind `guestspace=1` in `cmdline.txt`** (patches `0068` and `0069`, `MacGuestSpace*` in
`mac_ram_okapia.h`, `board_desktop.cpp` and `mac_ram_circle.cpp`, 2026-12-11). Mac OS 8.6's OkapiaBench gives the same 75 checksums with no
range check at all. On the M4, best of three alternated, the same binary without and with the switch: the
whole bench 52.1 to 43.9 s (×1.19, CoreMark and Embench by their own rates), `qd_text` at every depth 15.0 to
12.5 s, the Toolbox tests ×1.4 to ×1.7 (`tb_traps` 0.389 to 0.243 s), CoreMark ×1.13, Embench ×1.22 (`statemate`
×1.8, `matmult-int` ×1.75; `crc32`, `aha-mont64`, all in registers, unchanged), `cpu_copy` ×1.8; no test slower;
checksums identical. A Pi 3 and QEMU refuse it and keep the windows. It reopens "refuse fastmem on the board"
([translator designs](ppc-jit-designs.md)), with the evidence below.

## Why now

The translator reaches guest memory as `[x20, wEA, UXTW]`, x20 being the host address of guest 0. One window,
the port's block, is checked inline (`MOV`, `SUB`, `SUB`, `TBZ` beside the access). Everything else goes to a
stub, and from the stub to the cold path in C (`mem_cold_offset`, then `vm.hpp`). 0064 gave the stub two more
windows for SheepShaver's route: the kernel bank and the zero page.

- **The M4 and the Pi disagree on 0064** (2026-12-11). The M4 gains ×1.47 on `tb_traps`, the Pi loses 1.6 % on the
  whole bench. The Pi's profile shows why: the thunks and `mem_cold_offset` lose 28.5 s, but translated code
  gains 32.4 s. On an A72 the stub costs as much as the C it replaced: a taken branch out, two window
  compares, a taken branch back ([notes](jit-ppc.md)).
- **What goes through those windows is hot.** The ROM's 68k emulator reads its own state at `0x68fff000` at every
  68k instruction. Under OkapiaBench's `qd_scroll`, 565 million accesses went there.
- The interpreter, the native QuickDraw and every C caller go through `vm_do_get_real_address`, a 0x288-byte
  cascade of up to ten compares. It is not inlined, and it exists once per translation unit.

If every guest address had a host address at `G + EA`, the cheapest form would hold everywhere: no check, no
stub, no cascade.

## The idea

Reserve a 4 GB region `G` and give **every** page of it a meaning, so that `G + EA` is always the right byte:

| Guest range | SheepShaver's route | NanoKernel 2 route |
|---|---|---|
| `[0, 0x3000)` | the zero page (`gZeroPage`) | the Mac's RAM (from 0) |
| the port's block | the block, aliased (`MacRamClaim`'s memory) | the block, aliased; its RAM appears twice, as on a real Mac |
| `[0x5fff0000, +64 KB)` | the kernel bank's `[0x68ff0000, +64 KB)`, aliased: InfoRecord pages `0x5fffe000` and `0x5ffff000` included | InfoRecord: see below |
| `[0x64000000, +1.5 MB)` | — | the graft (`gGraft64`), aliased |
| `[0x68000000, +1 MB)`, `[0xffc00000, +4 MB)` | — | the ROM's BAT aliases |
| `[0x68fb0000, 0x69400000)` | the kernel bank (`gKernelBank`), aliased | the same |
| Heathrow, the codec, DBDMA (`0xf3000000`) | — | **unmapped**: a fault, the model's path |
| everything else | the stray page, aliased again and again | the same |

The aliases are the same physical memory at two addresses. Nothing is copied, and the 68k engine, which shares
the block, sees no change. vm.hpp's routing is a mapping now, done once.

**SheepShaver's route never faults**, since every page of `G` is mapped. The translator drops its check and
its stub, and every load and store becomes `LDR/STR [x20, wEA, UXTW]` and the byte swap. `vm_do_get_real_address`
becomes `G + a` on that route. Strays read what was last written at the same address modulo the page,
as `vm_stray_access` does today. They are no longer counted unless a diagnostic build asks for it.

**The NanoKernel 2 route** keeps its device pages unmapped. A device access faults, and the fault handler sends
the site to its stub, the cold path that exists today. It also rewrites the site into a branch to that stub
(Dolphin's backpatch: `JitArm64_BackPatch.cpp`), so that a site that once touched a device never faults again. The
InfoRecord pages change with the kernel (`nk2_inforecord_page()`, read at each use) and are 4 KB, smaller than a
page here. Their 64 KB stays unmapped and takes the same fault path. Until that handler exists, this route keeps
today's check: the two routes can land apart.

## Per host

- **Pages**: 16 KB on macOS arm64, 64 KB under Circle (`ARMV8MMU_GRANULE_SIZE`). Every region above starts and ends
  on 64 KB, except the zero page, which is 12 KB inside the first page. The rest of that page is stray space
  today and memory afterwards, a difference no guest can rely on.
- **Desktop** (where it is built first): `mmap(PROT_NONE)` of 4 GB, then each region aliased with `mach_vm_remap`
  (`copy = FALSE`, fixed, overwrite) from the block and the banks (page-aligned, `alignas(65536)`). The stray
  space is anonymous memory, `PROT_READ | PROT_WRITE`: pages commit when touched, so a stray costs a page and
  reads per address. Simpler than one page aliased 260 000 times, and as correct. The NanoKernel 2 faults come
  as `SIGBUS`/`SIGSEGV` (`EXC_BAD_ACCESS`).
- **Pi 4** (built): no patch to Circle. Its level 2 table (`translationtable64.cpp`, TTBR0_EL1) covers 64 GB
  and leaves every entry between 4 GB and the PCIe window at 24 GB empty; `mac_ram_circle.cpp` hangs `G` at 8 GB
  in nine of them. Level 3 tables of 64 KB pages: one each for the 512 MB stretches that hold a region (four for
  8.6), allocated when the first alias lands there and filled as the shared one, and one shared by every other
  stretch, each of its entries the stray page; one page of plain memory behind every stray, as `vm.hpp`'s.
  About 450 KB in all, tables and both pages. No entry is ever invalid: an update turns one valid page into
  another of the same attributes (Normal, inner shareable, as Circle's RAM), then `tlbi vmalle1is`, so core 1's
  compositor, which reads the screen through `G`, never faults. The block is claimed on a 64 KB boundary in whole
  pages (`MacRamClaim`). No driver may DMA from a pointer into `G`, which is no bus address: the SD card is read
  by the processor (EMMC2 without DMA), the network and sound copy into Circle's buffers, there is no USB disk.
  A Pi 3 (and QEMU's `raspi3b`) has 4 GB of virtual addresses in all (`TCR_EL1.T0SZ`): refused, windows kept.
- **Measured on the Pi 4** (2026-12-11, through the rig: Mac OS 8.6, three rounds alternated, the same kernel
  without and with `guestspace=1`, its serial log showing the space at `0x200000000` in every run with it): the
  tests timed in seconds 645.6 to 475.7 s (×1.36), CoreMark 2,864 to 3,793 it/s (×1.32), Embench 1,147 to 1,537
  (×1.34, `statemate` and `matmult-int` ×1.95), `qd_text` at every depth 214.5 to 157.9 s, the Toolbox tests
  ×1.16 to ×1.77, QuickDraw ×1.15 to ×1.79; only `cpu_interp` slower (×0.94); checksums identical. The A72 gains
  more than the M4 (×1.19): window compares and their branches cost it more, as `0064`'s profile showed
  (jit-ppc.md). Step 4, Mac OS 9.2.2, the same way (2026-12-11, after the vector fix below): 515.8 to 395.4 s
  (×1.30), CoreMark ×1.18, Embench 1,269 to 1,514 (×1.19), `tb_traps` and `qd_text` ×1.29, `qd_scroll@1` ×1.86;
  nothing slower (`cpu_interp` ×1.00); checksums identical.
  `cpu_interp`'s exception is not the guest space's: its time follows where the blocks lie, which any change of
  code size moves, until `0070` gave every case its own dispatch ([jit-ppc.md](jit-ppc.md#cpu_interp-on-the-a72-placement-then-replicated-dispatch-2026-12-12)).
- **NanoKernel 2 on the Pi** (step 4): a data abort whose address is in `G` and whose PC is a site of translated
  code resumes at the site's stub; anything else stops in Circle's handler as before. Not by `--wrap`: Circle's
  `ExceptionHandler` never returns (the vector table below).
- **QEMU** is a `raspi3b`: it runs the refusal and the 64 KB claim (a 68k boot to the Finder, `screenshot.sh`),
  not `G`. It says nothing of speed either. **The Pi decides** whether the change pays for itself, through the rig.

## How it is built (steps 1 and 2)

- **VMBaseDiff is `G`.** Every host address the engine computes, `Mac2HostAddr` and `Host2MacAddr` included,
  is then relative to `G`. The block appears at `G + gGuestLow` as an alias, and the translator's x20 is `G`
  with no change to its arithmetic. Pointers made from the claimed block itself stay valid, being the same bytes.
- **The zero page is `G`'s first page**, not `gZeroPage`. It is not aliased, so it needs no array aligned to a
  page. `vm.hpp` reaches it as `G + a` like every other address. `gZeroPage` stays for the windows' route.
- **When it is on**: `G` is reserved and aliased right after the claim (`main_okapia.cpp`). `vm_guest_space`
  goes up once the ROM has chosen the route, before `InitAll` writes Low Memory, and on SheepShaver's route only.
  The NanoKernel 2 route runs as before, with `VMBaseDiff` = `G`.
- **The translator** (`0068`, additions only): `guest_low()` is 0 and `X_SIZE` 4 GB and a page, the windows are
  not set up, and `translate_mem` takes its check and its stub back once emitted. `emit_range_check` gives the
  host address alone.

## Order of work

1. **Desktop, SheepShaver's route, `G` beside the block**: reserve, alias, and check coherence. A write through the
   block, the banks or `vm.hpp` reads back through `G` and the other way round, in a host test. The translator
   is unchanged.
2. **Desktop, translator on `G`** (SheepShaver's route): x20 = `G`, no check, no stub; `vm_do_get_real_address`
   is `G + a`. Gates: 7.6.1 and 8.6 boot; OkapiaBench's checksums match `0067`; the host tests pass. Then the M4.
3. **Pi, SheepShaver's route**: `G` in Circle's table, QEMU for the rest, then the rig on 8.6, the same kernel
   without and with `guestspace=1`.
4. **NanoKernel 2 route** (built on the desktop, `0069`): the holes unmapped, the fault handler and the backpatch,
   desktop first. See [step 4](#step-4-the-nanokernel-2-route).

Each step lands alone and keeps the others' paths. A switch chooses `G` or today's windows, so that the same
card and the same binary compare both: `OKAPIA_GUEST_SPACE=1` on the desktop, `guestspace=1` on the Pi.

## Step 4: the NanoKernel 2 route

- **What is aliased**: the RAM at logical 0 (the block's RAM, `nk2_ram_base`), the ROM at its two BAT addresses
  (`0xffc00000`, 4 MB; `0x68000000`, the image's last megabyte), beside the block and the kernel bank of step 1.
- **The holes** (`vm_guest_holes`, `vm.hpp`, the one list): Heathrow's megabyte at `0xf3000000` (interrupt
  registers, the davbus codec, the audio DBDMA channels: device models, read and written with side effects), the
  Trampoline's graft at `0x64000000` (1.5 MB, read at boot), and the InfoRecord pages' 64 KB at `0x5fff0000` (the
  kernel chooses the bank page behind `0x5fffe000`). `MacGuestSpaceHole` leaves them with no access. `vm.hpp`
  answers `G + a` for everything else and routes a hole as before, device models included; C code never meets a
  hole's fault.
- **The translator**: x20 is `G`; a load or store is the access alone, with no check, but keeps its stub, the cold
  path it always had on this route (`mem_cold_offset`, `mem_cold_store`), which nothing branches to. A table gives
  each site its stub (a slot for 16 words of code: 8 MB on the desktop's 64 MB cache; cleared at every flush, a
  flush when half full). lmw, stmw, dcbz and the vector forms keep their range check on the RAM.
- **The fault**: the board's handler (`SIGBUS` or `SIGSEGV` on macOS, `MacGuestSpaceOnFault`) passes a fault in `G`
  to `jit_guest_fault`, which answers the site's stub and makes the site a branch to it: each site faults once.
  Any other fault restores the default action and faults again, as before.
- **Measured** (2026-12-11, the M4, Mac OS 9.2.2, best of three alternated, the same binary without and with the
  switch): the whole bench 53.2 to 45.1 s (×1.18, CoreMark and Embench by their own rates), `qd_text` at every depth 14.9 to
  12.9 s, `tb_events` ×3.7, `tb_resources` ×1.5, `tb_traps` ×1.3, QuickDraw ×1.2 to ×1.6, CoreMark ×1.10, Embench ×1.16;
  `cpu_codegen` alone slower (0.156 to 0.171 s, ×0.91: translation); the 75 checksums identical, the shutdown
  clean. Between 128 and 255 sites faulted in a whole run, boot and shutdown included.
- **Pi** (measured, above): the holes are invalid level 3 entries (`MacGuestSpaceHole`, the one kind of
  invalid entry; the compositor reads none). Circle's synchronous stub keeps no register and its
  `ExceptionHandler` never returns, so no `--wrap` can resume a fault: core 0 gets a vector table of its own
  (`OkapiaVectorTable`, `mac_ram_circle.cpp`), Circle's but for its two synchronous entries at EL1. **Both**:
  Circle's code runs in EL1t, on SP_EL0 (`startup64.S`), so its faults come by "current EL with SP_EL0", not by
  the SP_ELx entry. The first Pi build hooked only the SP_ELx one, and 9.2.2's first write to a Heathrow register
  (`G + 0xF3000028`, the PIH's interrupt clear) went straight to Circle's handler, which halted the Pi (SPSR
  `0x80000304`, mode EL1t, 2026-12-11); the desktop, by signals, never showed it.
  `OkapiaSyncStub` keeps x0-x30, q0-q7 and q16-q31, asks `OkapiaGuestAbort` (a data abort at EL1, EC 0x25, its
  address in `G`) and resumes at the stub it answers; on 0 it puts every register back and branches to Circle's
  `SynchronousStub`, which stops as before. Core 1 keeps Circle's table. Nothing is written from the fault: the
  count of sites is told by the next block's translation.

## What could go wrong

- **A region that is not a whole number of pages.** The block is aliased whole, from its start (an `mmap`'s on the
  desktop; under Circle, on 64 KB since `MacRamClaim` rounds it), so what is inside it does not matter; its end is rounded up
  into the arena behind it. A region added later would have to be page-aligned.
- **A claim replaces the block's pages.** `MacRamClaim` hands the block to the next Macintosh as fresh zero pages, by
  an `mmap(MAP_FIXED)` over it on the desktop (`board_desktop.cpp`); an alias made before keeps the old pages. The
  aliases are made after each claim, never once for all.
- **Data safety**: none of the aliases is a cache. The guest writes the same memory the disk code reads, through
  another address. Nothing between the guest and the card changes.
- **A 68k engine switch** frees and reclaims nothing (the block is claimed once). `G` is reserved once per
  power-on and its aliases redone at each start of the PowerPC engine (startup-and-shutdown.md: the fifth
  restart).
- **Diagnostics**: `gStrayCount` loses the strays that translated code makes. A diagnostic build can keep the stray
  space unmapped on the desktop and count its faults.
