<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Testing and debugging

> How to check a change: host tests, QEMU scripts, the durability test, logs on the card, traces and GDB. Main
> files: `tests/host/`, `scripts/run-live.sh`, `run-test.sh`, `screenshot.sh`, `specimen.sh`, `run-cd.sh`,
> `check-large-volume.sh`, `run-qemu.sh`, `src/hosts/circle/trace_*.cpp`.

## Using it

| Question | Command |
|---|---|
| Does the logic still hold, with no board? | `make -C tests/host` |
| Does the desktop Macintosh boot? | native headless run on a copied workspace; see [Desktop](../topics/desktop.md#using-it) |
| Does the public site build and link correctly? | `cd site`, then `npm test`, `npm run build`, `npm run check-links` |
| Does the Mac boot, and what is on its screen? | `./scripts/screenshot.sh [seconds] [width height]` |
| Does a session damage the volume? | `./scripts/run-test.sh [seconds] [image]` |
| Is an image read past 2 GiB? | `./scripts/check-large-volume.sh [seconds]` |
| I want to use it | `./scripts/run-live.sh [seconds]` |
| How does the boot menu look and feel? | `./scripts/specimen.sh [page]`, `./scripts/specimen.sh live` |
| Install Mac OS 8.6 from its CD | `./scripts/run-cd.sh` |
| A bare kernel, GDB | `./scripts/run-qemu.sh [kernel] -s -S` |

**Test against `qemu/sd-contents/boot71.img`**, not the 500 MB System 7.6 volume: 7.1 reaches the Finder in about
three seconds under QEMU where 7.6.1 takes much longer, and `run-test.sh 40 qemu/sd-contents/boot71.img` builds its own
card in a second. A loop that costs minutes per round does not get run.

## How it works

### Host tests

`tests/host/` compiles platform and firmware sources for the Mac running the build, against shims of Circle's headers
(`tests/host/shims/`). `make -C tests/host` renders the firmware specimen (`specimen.ppm`) and runs every check; the
measurements are part of the build.

| Check | What it decides |
|---|---|
| `check_geometry` | every firmware page measured **in every language** at every scale: alignment, clipping, spacing |
| `check_screen` | the firmware's screen primitives |
| `check_chooser`, `check_pages` | behaviour under synthetic key and mouse sequences: focus, lists, default buttons |
| `check_platform` | unknown preference lines kept, System flavour, the PowerPC memory layout, the resolution lists, the ROM chime (fabricated ROMs, plus the local ROMs when present), compositor output writes at odd origins and pitches |
| `check_blit` | upstream's pixel expanders at every depth |
| `check_encoding` | MacRoman ↔ UTF-8 file names |
| `check_rom_cli.py` | Synthetic data for `scripts/check-rom.py`. Checks 24-bit ROM identities, 68K checksums, legacy PowerPC, NanoKernel 2 and malformed files |
| `check_rom`, `check_card` | ROM identification/compatibility and Pi card diagnosis, without installing onto a real card |
| `check_install` | release JSON, SHA-256, archive checks and installation across releases into temporary folders; a real removable-card test remains separate |
| `check_fpu_core` | `fpu_softfloat.cpp` itself, built for the host with the few symbols of the 68k core it reaches: a million random FPU instructions (every operation and operand format, packed decimal, `FMOVECR`, every FPCR mode and precision, zeros, infinities, NaNs, denormals, unnormals), the FPU state hashed after each and the hash pinned; each instruction under a five-second watchdog; the `FSIN` of an unnormal that once never returned |
| `check_okb_picks` | OkapiaBench's list of tests at run time (`tools/okapiabench/picks.c`): what each word chooses, a name, a pass of the depth sweep, every pass, a family, `none`, `all`, a word too long; which families and passes it asks OkapiaBench to prepare |
| `check_fastseek` | FatFs fast seek as the board has it: Circle's `ff.c` (patched by `circle-stdlib/0003`) and `fastseek_circle.cpp` over an mformat FAT32 volume in memory; 2,000 random reads in a file in four pieces match the slow way with no FAT sector read by a seek; a growing write, a seek past the end and a truncation leave fast seek and lose nothing; a table too small and a full pool fall back to the slow way; a closed file's map serves its next open without a FAT read and is forgotten by `f_unlink`, `f_truncate` and `FA_CREATE_ALWAYS` of a large file, each followed by the same file made again at the same first cluster and size in other pieces |
| `check_fastseek_off` | the board's `fastseek_circle.cpp` over Circle's `ff.c` copied with `FF_USE_FASTSEEK 0`, as a library from before `circle-stdlib/0003` has it (the Pi 4 kernel of 2026-12-13): the first large file opened read-only makes `FastSeekOpened` panic, which halts the board before any writable open could grow a file; the file keeps its size; a small file is not looked at |
| `check_lib_stamp.sh` | `scripts/lib-stamp.sh --check`, the kernel's `libs-check`, over a circle-stdlib made up in a temporary folder: this tree's stamp passes, and so does one whose revisions git cannot read here; a stamp from other patches (the FatFs of 2026-12-13, without fast seek), another `KERNEL_MAX_SIZE`, a line more or less, another revision and no stamp at all are refused |
| `check_fpu` | the 68K softfloat under `fpu_softfloat.cpp`: sixteen answers computed independently (FPCR precision, directed rounding to integers, ties, overflow, exponents a double cannot hold), the fast paths against softfloat over six million operations, and the digest of 60,000 operations that the traced kernel must reproduce on the board. `./check_fpu digest` prints it, to pin a deliberate change |
| `check-ppc` | the PowerPC core alone (`testppc`, `patches/macemu/0017`), built here outside the submodule with the decode cache and without: every vector of `SheepShaver/jit-test/vectors/` must agree between the two builds, with the known answers of `extra.txt` (from the architecture and the memory model) and the code changes of `selfmod.txt`; the digests of 2,000 blocks of random integer and of FP instructions pinned; two threads racing on one `spcflags` word must lose nothing; on the NanoKernel 2 route (`0049`, its port side stubbed in `nk2_stubs.cpp`), an FPU instruction met with MSR[FP] clear must raise FP-unavailable mid-block in each build (`--fp-unavailable`) |

The firmware's screens are pure (handed values, answering values; everything knowing about files or frame buffers
stays behind `okapia_host.h` in each host), which is what makes them measurable here. A fixed reproducible bug comes with a test,
on the host where possible.

`tests/smoke`, `core-probe`, `link-probe` and `trace-build` are historical probes from the port's first days (a bare
Circle kernel, a compile probe of the core, the list of undefined symbols).

### Native test runs

The desktop build runs the boot menu and either Macintosh engine without a window, on a copy of a workspace, with
scripted keys and clicks and PNG screenshots ([Desktop](../topics/desktop.md#using-it)). It covers everything
above `okapia_host.h` in seconds, and a `SIGKILL` of the process followed by a second run checks the repair of the
volumes left in use. It is **not** a durability check: the host's page cache outlives the process, so nothing written
is ever lost to a `SIGKILL`. What the desktop owes against a power cut is its flush policy
([Desktop](../topics/desktop.md#status)), which only a host that loses its power can test. It says nothing of what lies below the interface on the board —
USB, HDMI, the card, Wi-Fi — which QEMU and the Pi still judge.

The idle message (`Macintosh idle`, logged by both engines since 2026-11-28) is a useful milestone, but inspect the
screenshot: the screen is the boot verdict. The application's `--work-dir` test mode keeps the original workspace untouched;
never point two running processes at one writable workspace or card. Current desktop audio, network and restart
validation gaps are recorded in [Desktop status](../topics/desktop.md#status).

### Website checks

The website has a separate Node.js build and manifest tests in `site/`. Its Markdown guides are imported from
`docs/using/`, so documentation edits to those pages require a site build and link check. For changes to the
Mac/Pi selector or animation, check both routes in a browser, mobile layout, full laptop-screen coverage, and the
Finder information row's text above its bottom rule. Reduced-motion visitors should see a still Finder.
Click the illustration to pause, click again to resume, and click after completion to restart. The same control
must work from the keyboard, without a visible Pause/Replay button or legend.
Check the floating Mac/Pi selector on the homepage and a startup guide. It should preserve the section,
show the route's host on direct links, and remain visible on mobile without covering text. It must be absent
from the header and shared Help/Advanced/Architecture/Downloads pages. There is no sidebar, breadcrumb or second
selector beside the animation. The legacy `/help/mac/` and `/help/pi/` routes must reach common Help. Check that
welcome-page and Retina advice is in Get started Mac, card checks in Get started Pi, and boot-menu/log advice in Help.

The shared extension requirements must appear in both startup guides and Help, as short Sound and Shared Folder lists with brief installation advice. Check About's author signature, Making Of's fourth Advanced tab and horizontally contained
credit tables, plus Changelog's empty state. History tests cover draft filtering, date ordering, pre-release labels
and safe Markdown notes; real publication remains the source of changelog entries.

The menu preview is regenerated from current firmware by `npm run menu-preview` (also part of `dev` and `build`).
Check all six generated PNG pages and their highlighted tab hit zones. Select Network and Logs, verify the
matching picture and pressed state, then verify automatic advancement resumes after twelve idle seconds.
Keyboard focus and reduced motion must hold the selected page. Check responsive alignment on mobile.
Its data is fictional and it never opens a workspace or disk image.

`.github/workflows/website.yml` checks this site without ROMs or emulator builds; only `external/stb` is fetched
for the real boot-menu renderer. It is not CI for the full C++ host tests,
guest boot or durability; those remain separate work. See [Website](website.md).

### QEMU scripts

Every script checks the tree is built for QEMU ([Build](build.md)); a Pi kernel under QEMU goes quiet.

- **`run-live.sh`** — `raspi3b` in a cocoa window at 1280×960 (twice 640×480, an integer scale; don't add
  zoom-to-fit), serial to a log, `cache=writethrough`, `-semihosting`, and a monitor socket
  (`OKAPIA_MONITOR`, default `/tmp/okapia-monitor.sock`). It is the only script that uses the master card
  `qemu/sd.img`, so it **refuses to start when the image is already open** (`lsof`). End with Special → Shut Down.
- **`screenshot.sh`** — boots a throwaway copy headless and captures the Mac's screen **a moment after the Mac
  logs `Macintosh idle`**, the seconds being a deadline for a System with no idle patch. Only the screen can tell a
  booted Finder from a stalled Mac.
- **`run-test.sh`** — the durability verdict, described in [Storage](../topics/storage.md#proving-it-run-testsh). It
  judges either engine: `qemu/sd.img` as its preferences say, or an image given with `OKAPIA_ENGINE=powerpc` (the ROM
  from `OKAPIA_PPC_ROM`, else `qemu/sd-contents/ppc.rom`) and `OKAPIA_EXTRA_PREFS='jitppc true'` for the translator.
- **`check-large-volume.sh`** — a 3 GB volume with its System file past 2 GiB on a throwaway card; OK when the kernel
  reads that file's version ([Storage](../topics/storage.md#volumes-past-2-gib)). About 7 GB of scratch space for a
  few seconds.
- **`specimen.sh`** — a kernel with Circle and the firmware's drawing code only: no card, no emulator, always safe
  alongside anything. Pages are reached with arrow keys through the monitor; `live` opens a window driven by hand
  (Tab/Shift-Tab focus, Space operates, Return the default button, Left/Right turn the page). It links the real
  `hal_circle.cpp`, which is the point — it proves the firmware runs on a board and not on a copy of itself — and
  the price is that **`hal_circle.cpp` may name no emulator header**: no `prefs.h`, no `sysdeps.h`, nothing from
  `src/hosts/circle/firmware/` it does not compile. Anything on the board that needs a Macintosh behind it goes in
  `board_sound_circle.cpp`, which only the Macintosh kernel links. Adding it to `hal_circle.cpp` does not break
  `make -C src/kernel`; it breaks this script, and nothing else says so.
- **`run-cd.sh`** — its own card, `qemu/sd-cd.img`, with the install disc, the PowerMac ROM and no volume; the target is
  made from the boot menu and the disc starts through `bootdriver -62`.
- **`make-sd-image.sh`** — rebuilds `qemu/sd.img` from `qemu/sd-contents/`, sized to what is staged.

### QEMU network

`OKAPIA_QEMU_NET=1` gives `run-qemu.sh`, `run-live.sh` and `screenshot.sh` a USB Ethernet adapter (`usb-net`, which
Circle drives as `CUSBCDCEthernetDevice`) on QEMU's user network; the card must say `ether eth`.
`OKAPIA_QEMU_PCAP=<file>` records every frame (`tcpdump -e -n -r <file>`). Stock QEMU **sends** the Mac's frames but
never delivers one to it ([Network](../topics/network.md#pitfalls)), so the receive path is checked by the trace
build's `NET_SELFTEST`: once EtherTalk has probed its address, an AARP request for it is put in the board's ring and
the Mac's reply is watched for on the way out — `Network self-test: the Macintosh answered an AARP request` in the
log. It needs a System with EtherTalk active (the Network control panel set to EtherTalk).

### Driving the Mac through the QEMU monitor

`mouse_move dx dy`, `mouse_button 1|0`, `sendkey`, `screendump /tmp/x.ppm` — how the Finder is tested with nobody at
the screen:

```bash
echo "screendump /tmp/x.ppm" | nc -U /tmp/okapia-monitor.sock
```

- Send **one command per connection**, with a pause; a burst down one connection is dropped.
- Two `mouse_button` pairs do **not** make a double-click (the round trip is slower than the Mac's double-click time):
  select, then `sendkey meta_l-o` (Command-O).
- The Mac accelerates the pointer: a delta of 40 moves about 29 pixels. Aim by screenshot, not by arithmetic.
- System 7 menus are **not** sticky: press, move, release.
- A long socket path fails (Unix socket paths are short); use a short `mktemp` path when scripting.

### Logs

- **Serial** first, always: the kernel initialises the serial port and logger before anything else, because a failure
  before the log exists is indistinguishable from a hang. On a board it is shut once the preferences are read
  (`serial false`, the default; `BoardSerialLog`, `hal_circle.cpp`): the logger's target is dropped and the lines
  keep reaching its ring and the card. A panic or the halt path opens it again and replays the ring
  (`BoardSerialReplay`), so a stopped board is still heard on the cable. Under QEMU it never shuts.
- **On the card**: `okapia.log`, a 512 KB file preallocated and written in whole sectors, wrapping with a marker line
  when full; the previous session is kept as `okapia-previous.log`. Flushed from the engines' seams every few seconds
  and before halt or reboot, never from an interrupt. On a Pi, read the card on another computer.
- **The boot menu's Logs page** shows the end of `okapia.log` (or the previous session's) without taking the card
  out, and holds the *Serial output* and *Performance counters* boxes.
- **`perfreport true`** prints engine, video, input, sound and clock counters every five seconds (always on under QEMU).
  A polled PL011 character costs about 87 µs, which is why it is off on hardware, and why, on the wire, it wants
  `serial true` as well: with the serial shut the lines go to the card and the Logs at no cost to the Macintosh.
- **Signals to look for**: `Boot volume:`, `Macintosh idle: it has finished starting (N ms)`, `Clock: … from …`,
  `Sound device … claimed`, `Chime: …`, `VBL spacing` histogram, `Display … Monitor …`.

### Traces: hook upstream with the linker

`--wrap=<mangled symbol>` hooks a Basilisk or SheepShaver function without touching `external/`. Under
`OKAPIA_TRACE=1`:

| File | Wraps | Tells |
|---|---|---|
| `trace_disk_circle.cpp` | `Sys_read`, `Sys_write` | every block, short reads and writes |
| `exception_trace.cpp` | `Exception` | 68k exceptions |
| `trace_traps_circle.cpp` | A-line traps (`op_illg_1`) | Toolbox calls, `MountVol` results, `Control`/`Status` csCodes |
| `trace_fpu_circle.cpp` | `fpuop_arithmetic`, `fpuop_bcc`, `fpuop_dbcc`, `fpuop_scc` | FPU instructions executed; every 10 s with FPU use, the share of wall time inside the core, the six operations that took most of it (calls, ns each), source formats and conditionals. Timed with the generic timer (28 cycles a tick on a Pi 4, unbiased over many calls); run one Speedometer FPU test at a time |

Plus `DIRECT_ADDRESSING_GUARD` (stray guest addresses, `patches/macemu/0007`), `FPU_SELFTEST` (the known answers
and the digest of `src/common/fpu_selftest.h`, which must match `tests/host/check_fpu`'s), `SOUND_SELFTEST` and
`NET_SELFTEST` ([QEMU network](#qemu-network)).
Only calls crossing a translation unit are wrapped, and the wraps must be on the engine's partial link
([Build](build.md)). These are the 68k engine's (`ENGINE68K_WRAPS`): the merge runs `scripts/check-wraps.sh`, which
refuses a half that calls a wrapper it does not define, as the PowerPC half did with `Sys_read` and `Sys_write`
before 2026-11-28.

### The PowerPC flight recorder

kpx records the last 32,768 instructions it interprets (`patches/macemu/0022`): PC, opcode, r1 and r24 at level 1,
every GPR, FPR, LR, CTR, CR, XER and FPSCR at level 2. On the desktop, `OKAPIA_PPC_FLIGHT=1` turns it on from the
first instruction, and the ring is written to `ppc-flight.log` beside `okapia-desktop.log` at the first illegal
instruction (kpx does it then by itself), at the first stray access (frozen there by `vm_first_stray`, written at the
next visit of the seam), at Shut Down and when the engine stops; a run ended by `--seconds` writes
nothing. Level 2 is a build: `make -C src/hosts/desktop PPCEXTRA=-DPPC_FLIGHT_RECORDER=2` into a clean `OUT`. In
`testppc`, `TESTPPC_FLIGHT=PATH` does the same for one vector.

### The PowerPC diagnostics: stall sampler, zero-divide trap and the NanoKernel 2 route

For a Macintosh that hangs or quits with no illegal instruction to show for it, the desktop PowerPC engine has two
diagnostics in its seam (`src/common/sheepshaver/cpu_ticks_okapia.cpp`, reading the CPU through
`ppc_sample_regs()`). They are compiled only into a diagnostics build, `make -C src/hosts/desktop OKAPIA_DIAGNOSTICS=1`
into a clean `OUT`, with the NanoKernel 2 route's others (below):

- **`kill -USR1 <pid>`** (the log says the pid: `STALL sampler ready`) dumps the registers once — PowerPC, back
  chain, and the 68k state when the ROM's emulator runs (68k PC in r24, D0–D7 in r8–r15, A0–A6 in r16–r22, A7 in
  r1) — then samples the next 3,000 visits of the seam and prints the PowerPC and 68k PCs seen most, the three most
  frequent 68k ones with their registers, code and stack. A loop shows as two or three PCs; a processor idle in the
  NanoKernel's doze loop (`MSR[POW]`) as two RAM addresses near `0x202c00` on the NK2 route. The user can drive the
  Mac by hand meanwhile, which scripted mouse moves on this engine cannot.
- **`OKAPIA_DIAG_DIV0=1`** puts a 68k stub in front of vector 5 (and again whenever the System replaces it) that records
  the exception frame and chains to the handler it found: `DIAG DIV0 #n` gives the faulting instruction's address,
  `CurApName` and the code around it, while Mac OS goes on to its own "error of type 4".

The same build reads, each once at start:

| Variable | What it does |
|---|---|
| `OKAPIA_DIAG_TRAPS` | Process Manager, event and Apple Event traps as the 68k emulator dispatches them, with the host time |
| `OKAPIA_DIAG_APNAMES`, `OKAPIA_DIAG_WATCH_APNAME` | Each change of `CurApName` ($910), seen from the seam; every store to it, exact (patch 0053) |
| `OKAPIA_DIAG_PULSE` | A line per host second: guest time, Ticks, the current application, seams run, the event queue's length |
| `OKAPIA_DIAG_INPUTLOG` | Every key and button event on its way to ADB |
| `OKAPIA_DIAG_CLOCK=N/D` | Guest time at N/D of the host's for the whole run, the 60 Hz tick included |
| `OKAPIA_DIAG_SPEED` | Each second, guest MIPS, Ticks per second and Burgundy's frames out; each sound run, its rate and underruns |
| `OKAPIA_DIAG_SND_TRACE=n`, `OKAPIA_DIAG_SND_WAV=PATH` | n lines of Burgundy's output channel and interrupt after the first loud frame; what its DMA played, as a WAV |
| `OKAPIA_DIAG_FREEZE_DUMP=PREFIX` | The first time Heathrow raises an interrupt the dispatcher has not yet seen: the ROM and RAM in `PREFIX.rom`, `.ram` |
| `OKAPIA_DIAG_TRACEPC=a,b[:max]` (`_ARM`, `_MINTICKS`, `_MEM`) | Those block starts logged with r3, lr, Ticks and the back chain (patch 0049) |
| `OKAPIA_DIAG_WD_DUMP=PREFIX` | When the Trampoline stage's 90 s watchdog fires: the hottest back chains, the ROM and RAM in `PREFIX-rom.bin`, `-ram.bin` |
| `OKAPIA_DIAG_TRAMP_STOP` | Dump the Trampoline's products (to the stage's `.part`) at its hand-off and stop there |
| `OKAPIA_DIAG_JIT_XLATE`, `OKAPIA_DIAG_JIT_PCHIST`, `OKAPIA_DIAG_JIT_COLDHIST` | The PowerPC translator: its translations; the hottest guest and 68k PCs every five seconds; cold accesses by megabyte (patch 0053) |

The translator's own diagnostics also build into a kernel, where they read the memory layout the board has, which the
desktop's differs from: `OKAPIA_PPC_DIAGNOSTICS=1` with `OKAPIA_JIT_PPC=1`, the variables handed over by
`OKAPIA_JIT_PPC_ENV` (`"OKAPIA_DIAG_JIT_COLDHIST=1 PPC_JIT_STATS=3000000"`), `okapia-clean` first. Counts, not
times, so QEMU gives the board's. `diag_clock_circle.h` and `jit_ppc_circle.cpp` supply the `clock_gettime` they stamp
lines with; `OKAPIA_DIAG_TRAPS` and `OKAPIA_DIAG_JIT_CHAINS` stay the desktop's (a warning, once).

**The Trampoline stage's state check**, in every build, on both hosts. The stage runs in the engine's own process before
`InitAll` and puts back what it touched (patch 0050); a start after it must meet the state a start from the cache meets.
`nk2statehash true` in the preferences logs `NK2 state hash at the first instruction: <hash> (parts …)` (serial and
log) over Mac RAM, the ROM area, SheepShaver's area, the screen, low memory, the kernel bank, the graft, Heathrow, the
route's registers and the GPRs, then each part's own hash, to say which differs. Time (`$20C`), which the 1 Hz tick
sets from the host's clock before the first instruction, is left out. On the desktop `OKAPIA_STATE_DUMP=<file>` writes
those parts whole and stops at that instruction, for `cmp -l`. The test: start a card with no
`trampoline-cache/products-*` (the stage runs) and stop it at the hash, then the card that start left (the cache): same
hash, same dump. Stop at the hash: a run that reaches the Finder writes the PRAM back, and the next start meets
another.

### Profiling on the Pi

A Pi has no `sample` and no perf, so a kernel built with `OKAPIA_PROFILE=<samples per second>` profiles itself
(`src/hosts/circle/profile_circle.cpp`, Pi 4 only, `okapia-clean` to toggle):

```
$MAKE -C src/kernel okapia-clean && $MAKE -C src/kernel OKAPIA_JIT_ARM64=1 OKAPIA_JIT_PPC=1 OKAPIA_PROFILE=997
. scripts/env.sh && scripts/pi-profile.py serial.log src/kernel/kernel8.elf [--blocks] [--top N]
```

- **What is sampled**: core 0's program counter, by the core's virtual timer delivered as the FIQ. An FIQ interrupts
  the IRQ handlers too, so the time in the timer, USB, sound and display interrupts is charged where it is spent;
  `masked=` says how many samples fell with IRQs masked. Needs Circle's ARM stub (`armstub=armstub8-rpi4.bin`,
  which `make-pi-sd.sh` stages): without it the profiler says so and does not start.
- **The report**: each time a Macintosh stops (Shut Down, Restart, an engine switch), the counts go out on the serial
  port between `OKAPIA-PROFILE BEGIN` and `OKAPIA-PROFILE END`, then start again from zero. About half a minute at
  115200 baud for a whole OkapiaBench run.
- **One report per OkapiaBench test**: every write the guest makes to the shared folder also sends a report
  (`ProfileMark`, called from `extfs_sync_okapia.cpp`), named after the first line written, made one word.
  OkapiaBench writes its results file after each test, so a run gives one report per test, `cpu_interp_2686222_161_…`
  for instance; `pi-profile.py log --list` lists them, `--test cpu_interp` picks one. The reports go out between
  tests and the time they take is charged to no one. Any other write to the shared folder under a profiling kernel
  makes a report too.
- **Core 0's counters**: each report carries a `P` line, the core's cycle counter and six events over the report
  (instructions retired, branches mispredicted and predictable, L1I, L1D and L2 refills). The 32-bit counters are
  added to 64-bit totals at each sample, so they never wrap. The script turns them into instructions per cycle,
  events per thousand instructions and the share of branches mispredicted: what tells a test that waits on memory
  from one that refetches its code or mispredicts its branches, which the samples alone cannot. Circle leaves
  `MDCR_EL2` as the core reset it, which lets EL1 use the counters (checked on the Pi 4, 2026-12-11).
- **Translated code**: the PowerPC translator's perf map (`PPC_JIT_PERFMAP`, patch 0061) is kept in memory (16 MB;
  `fopen` is wrapped on the final link for that one name, `fopencookie` takes the lines), each distinct line once
  with the number of times the translator wrote it. Only the blocks a sample fell in are sent, and every block
  translated 64 times or more. The script names kernel addresses from the ELF, which must be the one that ran,
  gathers translated blocks by guest routine, and lists the blocks translated again and again.
- **Disk accesses, where and for whom**: with `OKAPIA_PROFILE_IO=<entries>` as well (4096, 48 bytes each), each
  report lists every `f_read` and `f_write` of a file of 64 MB or more as an `I` line: `I r|w <file size> <offset>
  <bytes> <µs> <application>`, the application being the guest's `CurApName` at that moment (registered by
  `guest_clock.cpp` at each start, so the engine that runs names it). Run the test after another
  (`rig.sh tests tb_traps,tb_events`) so its report holds it alone. To name the files, attach a copy of the volume
  read-only (`hdiutil attach -readonly -nomount -imagekey diskimage-class=CRawDiskImage copy.dsk`) and give
  `fsck_hfs -n -B blocks.txt /dev/rdiskN` the 512-byte block numbers: on a bare volume (boot blocks `LK` at 0, no
  partition map) a block is the offset over 512, an HFS wrapper's embedded HFS+ volume included; free space answers
  `NO MATCH`. A copy older than the card names the System's files right and may miss what changed since.
- **Callers**: a sample in `memcmp`, `memcpy`, `memmove` or `memset` also records the interrupted x30, read from
  Circle's FIQ frame (`[sp, #248]` at the handler's entry): the script says who asked for the comparison or the copy.
- **Cost**: 4 MB of table, the 16 MB map and its 16 MB index, an FIQ of a few hundred cycles per sample. The perf
  map is not free: the translator looks for a traceback table up to 64 KB after each block it names, which shows in
  `compile_block` and `vm_do_get_real_address`. **A profiled run's scores are not a reference**: OkapiaBench's
  `cpu_codegen`, which has a block translated 300 000 times, takes 76 s instead of 0.9 s (about 250 µs a naming),
  and the whole run is about 1.5 % slower. Compare scores between unprofiled kernels only.
- **First profile** (2026-12-10, Pi 4 at 1500 MHz, 9.2.2, 1280×800, both translators, a whole OkapiaBench run,
  808 s): translated PowerPC 60 %, spread over Mac OS's own code with no block above 1 %; `memcmp` 9.7 %, all of it
  the compositor's tile comparison; `memcpy` 8.5 % (`NQD_bitblt` 5 %, `OutputPut` 2.5 %, the compositor 1 %);
  `compile_block` 5.5 % and `vm_do_get_real_address` 5.8 % (9 flushes of the 16 MB code memory); the display path
  as a whole about 15 % of core 0. Those last two are mostly the profiler's own: 90 % of the
  `vm_do_get_real_address` samples are in the translator's copy, on its RAM path, called from `compile_block`
  where `tb_name` reads up to 16 000 words per block it names; the translator's cold memory path
  (`mem_cold_offset`) has none. Read them, and the translator's cost, from a run without the perf map. OkapiaBench's `cpu_codegen` translates one
  four-instruction block 300 000 times by design (it writes code and runs it); it shows on the desktop too, and
  under the profiler it is mostly the perf map's naming. Under 8.6 the naming is 23 % of a profiled run (2026-12-11:
  170 s of `vm_do_get_real_address` in the translator's copy, every call from `tb_name`), the same with and without
  a change under test: compare the other lines, never the total.

### A bench rig for a Pi

A Pi 4 can run benchmarks with nobody at it: its kernel comes over the network, its card stays in, and a host on its
UART reads the results and starts the next run.

- **Kernel by TFTP.** The Pi's EEPROM boots from the network (`BOOT_ORDER` with 2, a static `CLIENT_IP`/`TFTP_IP`).
  The host serves the boot files `make-pi-sd.sh` stages and the kernel under test; the last `kernel=` line of
  `config.txt`, the `[all]` section's, picks it. The card holds the Mac volumes, `Okapia_Prefs` and the results.
- **The console after the stop.** With `okapiarig=1` in the served `cmdline.txt`, `BoardPowerOff()` ends in a console
  on the UART (`src/hosts/circle/rig_circle.cpp`): `ls <folder>`, `cat <file>` (in hex, with the bytes' 32-bit sum),
  `prefs <file>` (the card's `Okapia_Prefs` becomes a copy of one of its `Okapia_Prefs.*`, so the next boot starts
  another System), `tests <list>` (`shared/OkapiaBench Tests` holds the list, the tests OkapiaBench's next runs
  make, [Benchmarks](benchmarks.md#okapiabench); `tests all` removes it) and `reboot`, paths from the card's root.
  `prefs` and `tests` are the console's only writes, made as `SavePrefs()` makes them: a synced `.new`, then a
  rename; `rig-ready` after each answer. Only after a clean stop, when both engines
  have closed their disks; on a card without the option the stop is unchanged.
- **The loop** (`scripts/pi-rig.sh` on the host): pick the kernel, `reboot`, wait for the next `rig-ready`, fetch
  the new `shared/OkapiaBench …` files. A volume's bench application still changes by hand (the card in a reader),
  and a board that hangs before the stop needs its power cycled.
- **The Pi has no clock**: every boot starts at the same time of day, so OkapiaBench's files from several runs share a
  minute and differ by their " b", " c" suffix. Tell runs apart by the order they were fetched in, not by name.

### GDB and hardware debugging

`run-qemu.sh [kernel] -s -S` waits for GDB on `:1234`: breakpoints, stepping, memory inspection. On hardware: UART
(serial), assertions, the log on the card. Circle's `rpi_stub` covers only the Pi 2 and 3; a Pi 5 is debugged over SWD
(Debug Probe). Circle halts on a failed assertion, and under QEMU with `LEAVE_QEMU_ON_HALT` that looks exactly like
the emulator quitting by itself.

## Status

- [x] Host tests for firmware geometry and behaviour, platform rules, blitters, encoding, chime
- [x] `screenshot.sh` waits for the Mac's own idle signal
- [x] `run-test.sh` verdict after repair, on a named volume
- [x] Log on the card, previous session kept, wrap marker (2026-09-13)
- [x] `check-large-volume.sh`: a read past 2 GiB, failing without `patches/circle-stdlib/0002` (2026-09-15)
- [ ] Automated QEMU run in CI checking expected serial messages with a timeout, producing `kernel8.img`
- [ ] Hardware checklist run on each milestone: HDMI, SD, USB, sound, Ethernet, temperature, long-run stability, power cut
- [ ] Reuse `rcarmo/macemu-jit`'s test corpus (`jit-test/`, `BasiliskII/qa/`) to validate the interpreter, without its JIT
- [x] A boot signal for the PowerPC engine: the ROM's `SynchIdleTime` patch logs `Macintosh idle` as the 68k's does,
      and `run-test.sh` judges a PowerPC card or image with it; a run that never idled is INCONCLUSIVE (2026-11-28)
- [x] `run-test.sh` judges the structure with a full `fsck_hfs -n` against the volume as it was, and reads drAtrb
      bit 11 as in use (2026-11-28)
- [x] HFS standard checked by `tests/host/hfs_check` (libhfs), since `fsck_hfs` traps on it; a volume nothing
      checked is INCONCLUSIVE (2026-12-20)
- [x] `make -C tests/host check` refuses submodules whose patches are not all applied (2026-12-20)
- [ ] Log rotation that keeps the chime and early boot lines of a session readable after a restart

## Pitfalls

- **Never run two emulators on the same card**, and never point a timed run at `qemu/sd.img`.
- **Judge the boot by the screen, not by proxy metrics.** A high opcode rate and "guest buffer has content" are
  equally true of the question-mark floppy.
- **Look at the screen and rebuild the card before calling a boot failure a regression.**
- **A QEMU window costs about a third of guest speed** (97% of the Mac's 60 Hz nominal headless, 61% windowed) and
  makes frame buffer writes 12× more expensive: run automated checks headless, never tune the compositor headless
  and assume it holds in a window.
- **QEMU lies**: no sound output, no RTC, video modes a Pi refuses, no EDID, no Wi-Fi, and a USB network adapter
  that never delivers a frame. Validate on hardware.
- **A failed assertion inside a member constructor is a silent hang**: nothing has been logged yet. Suspect a
  constructor argument when a kernel produces no output at all.
- **A test must name what it judged** (`Boot volume:`), or it can go green on the wrong subject.
- **`fsck_hfs -q` reads the clean flag and nothing else** ("QUICKCHECK ONLY"): until 2026-11-28 `run-test.sh` used
  it, so its "fsck says ok" never looked at a B-tree. A full `fsck_hfs -n` also reports what Mac OS leaves on a healthy
  volume (non-zero reserved catalog fields, freed B-tree nodes not erased): compare with the volume before the run.
- **A checker that crashes says nothing, and nothing is not "ok"**: `fsck_hfs` traps on every full check of an HFS
  standard volume since macOS 27.2.1, and `run-test.sh` read the empty output as a clean volume. A check's silence
  counts only with its exit status.
- **The host tests compile against the submodules as they stand.** With `external/macemu`'s series half applied,
  `check_addressing24` built the upstream accessors and died of a segmentation fault reading `$AB123456` unmasked,
  which looked like a defect of the test; `make check` now runs `apply-patches.sh --check` first.
- **Mac OS 7.6 and later mark the boot volume in use with drAtrb bit 11 and leave bit 8 set** (TN1150's
  `kHFSBootVolumeInconsistentBit`): `0900` after a pulled plug is a volume in use, which a test reading bit 8 alone
  calls clean. The repair read bit 8 alone too, and libhfs scavenged only without it, until `patches/hfsutils/0001`.
- **`timeout` and backgrounding**: a session killed by anything but Shut Down is a pulled plug; use `run-test.sh`,
  which works on a copy.

## Development notes

- **2026-08-26** — Headless and windowed runs behaved differently at first (question-mark floppy headless, Happy Mac
  windowed); the cause was the decaying image, not the display.
- **2026-08-28** — `run-test.sh` born after a timed run corrupted a freshly rebuilt master image.
- **2026-09-04** — Host behaviour tests for the chooser and pages; the specimen driven by arrow keys.
- **2026-09-13** — Log written to the card, so a Pi session can be read afterwards.

## References

- QEMU monitor documentation; Circle `doc/qemu.txt`
