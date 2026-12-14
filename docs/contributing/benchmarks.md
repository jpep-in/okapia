# Benchmarks

> [December Speedometer results](#results) · [Interactive comparison](https://jpep-in.github.io/okapia/advanced/benchmarks/) ·
> [OkapiaBench protocol](#okapiabench) · [Earlier screenshots](../../benchmark/)
>
> Speedometer ratings increase with speed. For elapsed times, smaller is faster. Compare each JIT run with
> the same host and System in interpreter mode, or use the designated period machine for a historical ratio.

## Using it

**Method.** Run Speedometer 4.0.2 in the guest and record the **This Machine** column (the `0:30`, `0:60` scale
setting only sizes the charts). With each run, record: the git revision, the effective ARM frequency, the
temperature and throttling state (the log's clock watch), the guest System, the video mode and the preferences.
For a full stability study, target at least five runs and keep the median, minimum and maximum.
The December comparison reports three rounds per configuration and flags short or missing tests. Disk tests keep synchronous writes and run on a controlled copy of the image.

**QEMU is a functional bench, not a predictor.** It detects regressions at constant configuration; the Pi 4 now beats
the QEMU capture on CPU (6.84 against 5.14), so the QEMU/Pi ratio says nothing about the quality of the port.

Speedometer's averages are pulled by `K'Whet`; the median of the ten integer subtests reads less distorted.

### OkapiaBench

Okapia's own benchmark, a Macintosh application in [`tools/okapiabench/`](../../tools/okapiabench/), C for
[Retro68](https://github.com/autc04/Retro68), **one fat application**: 68k code for a 68k Macintosh (68020 or later)
and a PowerPC fragment for a Power Macintosh. Called **MacBench until 2026-11-27**, renamed because Ziff-Davis's
MacBench of the 1990s is a different program, the one period reviews quote. Every dated entry on this page now
says OkapiaBench; those before 2026-11-27 are **version 1**, whose tests, names and times (ticks) are **not
comparable with version 2** (microseconds, other work).

Its own files are MIT, so that Basilisk II, another emulator or a period machine's owner can take them. The
application as built also runs [Embench-IoT](https://github.com/embench/embench-iot) (`external/embench-iot`,
GPL-3.0-or-later) and [CoreMark](https://github.com/eembc/coremark) (`external/coremark`, Apache-2.0), both
compiled as they are published, so it is distributed under **GPL-3.0-or-later**; `NO_EMBENCH=1` builds it without
Embench. A guest application is not linked with the emulator that runs it: the GPL asks nothing of whoever runs it.

**What it runs**, each test a fixed amount of work, by itself from Startup Items:

| Family | Tests | What they stand for |
|---|---|---|
| `cpu_` | `sieve` `sort` `copy` `crc` `unpack` `calls` `muldiv` `recurse` `interp` `chase_16k` `chase_256k` `chase_4m` `stream` `codegen` | integer code: a Dhrystone-like mix of calls, records and strings, 32-bit multiply and divide, recursion, a bytecode interpreter, memory latency at three working sets and bandwidth on 4 MB, code written then its cache flushed (what a translator pays) |
| `cpu_coremark` | [CoreMark](https://github.com/eembc/coremark) 1.0 | EEMBC's own, self-calibrated to ten seconds or more and self-validated: iterations a second, comparable with published scores |
| `tb_` | `packbits` `memory` `strings` `traps` `resources` `events` `textwidth` | the Toolbox outside QuickDraw: the Memory and Resource Managers, a trap that does nothing, `WaitNextEvent` with nothing to do, text measured |
| `qd_` | `rects` `ovals` `lines` `text` `regions` `copybits` `stretch` `mono` `scroll` `pictures` `windows` `textedit` | QuickDraw at the starting depth |
| `cqd_` | `rgb` `gworld` `convert` `mask` `modes` `pixpat` | Color QuickDraw (32-bit QuickDraw): arbitrary RGB colours, double buffering through a GWorld, 8 and 32-bit pictures copied to another depth, masked sprites, the arithmetic transfer modes, colour patterns |
| `…@1` `@8` `@16` `@32` | `qd_rects` `qd_text` `qd_copybits` `qd_scroll` `cqd_rgb` `cqd_gworld` | the same, at every depth the screen offers (`HasDepth`), the starting depth restored after |
| `fp_` | `fft` `matrix` `whet` | floating point in double, portable C |
| `fpu_` | `whet` `trig` `move` `forms` `calls` | the 68881 itself (68k only): extended precision, the transcendental instructions, every instruction form written by hand, calls that save FPU registers |
| `app_` | `deflate` `unzip` `jpeg_enc` `jpeg_dec` `png_dec` `qt_jpeg` `text` `sheet` `adpcm` `raytrace` | real work: a ZIP archive made and extracted (miniz), JPEG and PNG (stb), QuickTime's own Photo-JPEG decompressor when QuickTime is installed, search and replace and a word count, a spreadsheet recalculated, IMA ADPCM sound, a ray tracer |
| `emb_` | the 19 programs of [Embench-IoT](https://github.com/embench/embench-iot) 2.0 | `aha-mont64` `crc32` `depthconv` `edn` `huffbench` `matmult-int` `md5sum` `nettle-aes` `nettle-sha256` `nsichneu` `picojpeg` `qrduino` `sglib-combined` `slre` `statemate` `tarfind` `ud` `wikisort` `xgboost`: Embench's score against its official reference |

**On System 6** (24-bit, [System 6 in 24-bit](../notes/research/system6-24bit.md)) there are no Startup Items:
put it in the System Folder and its name in the boot blocks' startup application (`bbHelloName`, offset `$5A`,
where `MultiFinder` or `Finder` stood). Calls System 6 lacks are checked with `benchHasTrap()`: `cqd_mask` is
skipped as `no-copydeepmask`, the depth variants as `no-setdepth` without `PaletteDispatch`. The file is written
next to the application, since ExtFS needs System 7's File System Manager.

**What it writes.** A new file per run, **`OkapiaBench 2026-11-27 1432`** (` b`, ` c`… for another run in the same
minute, by the Mac's clock), at the root of the shared folder when there is one (Basilisk II's and SheepShaver's
ExtFS, whatever its name: `Unix` upstream, `Okapia` here), otherwise next to the application. Then a **recap on
screen** — each family's time, CoreMark's iterations a second, Embench's score — and every test's time, page by
page, until a click or a key. The file:

```
OkapiaBench 2
# date 2026-11-27T20:46:18          the Mac's clock: a Pi without network may be wrong
# code 68k                          the code that ran: 68k or ppc
# sysarch 68k                       the machine: a 68k application on a Power Mac says "code 68k, sysarch ppc"
# machine 11 / cpu 5 / cput … / fpu 3 / system 00000761 / ram … / vm off / qd 00000230 / quicktime … / screen 1024x768x8
# ppcf 00000…                       Gestalt 'ppcf', the PowerPC's features ("none" on a 68k): bit 4, 0x10, the graphics instructions
# clock microseconds               or "ticks": System 7.1's Microseconds does not count
cpu_sieve 84271 5 00000404          name, microseconds (Time Manager), ticks, check
cpu_coremark 19346848 1163 ok it/s=16077.83 iterations=200000
emb_crc32 588953 35 ok gsf=994
app_qt_jpeg skip no-quicktime
END
```

`check` is a hash of what the test computed or drew (the window read from the frame buffer at any depth), or
CoreMark's and Embench's own verdict: two runs that disagree on it did not do the same work. The two clocks are
both written so that a Macintosh whose clock drifts shows it (`run.py` says so above 2 %). Embench's global scale
factor (`gsf`) grows until a program runs half a second; Embench's score divides by it. **So compare `cpu_coremark` and `emb_`
by their own scores, never by their times**: a faster run does more work, and can take longer. The guest space
made 8.6's CoreMark ×1.13 faster on the M4 and its time 1.6 s longer, 400 000 iterations against 300 000,
and Embench ×1.22 faster with its times unchanged, every `gsf` larger (2026-12-11). Embench's speed is `gsf` over
the time.

**`emb_xgboost` alone moves by ×0.8 to ×1.3 between runs of one binary** on the M4 (speed 1,640 to 2,610 over a
dozen stored series of 9.2.2), so a best of three can show a ×0.90 that is not there. Run for 17 s instead of
0.6 s, the old and new block hash gave 1,820 and 1,717 against 1,730 and 1,965, with the profile all in
translated code (2026-12-11). Read one Embench program's ratio only past that spread; the geometric mean holds.
The cause is the host's branch predictor, not the translator: Instruments' CPU Counters (`xctrace record
--template 'CPU Counters'`, bottleneck mode) put the engine's work thrown away by mispredictions at 26 % in the fast
runs and 42 % in the slow ones, with speed over useful share constant (52 to 54) across six runs. A throwaway build
that retranslated everything every second, shifted by 16 more bytes each time, changed it in steps within one run
(42.5, 29.3, 46.2, 31.1, 39.4 %…), and the same shift eight retranslations later gave it back (42.5 then 39.2 %, 29.3 then
30.1 %): where the tree walk's branches land in host memory decides how they alias in the predictor.

```
RETRO68=~/github-repositories/Retro68-build ./scripts/build-okapiabench.sh   # build/okapiabench/OkapiaBench.bin, fat
./scripts/build-okapiabench.sh qemu/sd-contents/boot755.img                    # ...and into Startup Items
./scripts/build-okapiabench.sh --68k-only                                      # build/okapiabench/68k/OkapiaBench.bin
./scripts/build-okapiabench.sh -- -DONLY=cpu_crc -DNO_RECAP                    # with switches
./scripts/build-okapiabench.sh -- -DFAMILY=cpu_ -DSHUTDOWN                     # one family, then Shut Down
REFERENCE=ref.h ./scripts/build-okapiabench.sh                                 # the recap scores against ref.h
```

Retro68 is built once by hand, **with the PowerPC**: `./build-toolchain.bash --no-carbon` in a build directory beside
its clone (`--no-ppc` leaves out what the fat application needs; `--68k-only` builds without it). `RETRO68` names the
directory holding its `toolchain/`. The two builds are joined by Retro68's `Rez` (`fat.r`): the 68k `CODE`
resources, the PowerPC fragment in the data fork and a `cfrg` to find it. The script copies with Retro68's
hfsutils straight into the image, into `System Folder:Startup Items` or a French System's `Dossier
Système:Ouverture au démarrage`: **never on a card an emulator is using**. Compile-time switches: `-DONLY=<name>`
runs one test; `-DFAMILY=<prefix>` runs the tests whose name starts with it (`cpu_`, `tb_`, `emb_`; `qd_` and `cqd_`
include the depth sweep, other families skip it and the `app_` preparation); `-DNO_RECAP` quits once the file is
written; `-DSHUTDOWN` shuts the Macintosh down (`ShutDwnPower`) once the file is closed, instead of the recap and the
quit, for a harness that waits for the emulator to end (`run.py okapia --shutdown`); `-DDEPTH=<bits>` starts at that depth;
`-DREPEAT=<n>` runs each test n times to see whether its check is stable; `-DSCALE=<n>` multiplies every
iteration count; `-DSTRETCH_DEBUG` hashes `qd_stretch` part by part. `NO_EMBENCH=1` and `REFERENCE=<header>` are
given to the script, not as flags.

**A list at run time.** A file `OkapiaBench Tests` at the shared folder's root (or beside the application) chooses the
tests without a new build (`picks.c`): words apart by commas, spaces or lines, `name` (at the screen's depth),
`name@8` (one pass of the depth sweep), `name@*` (the screen's depth and every pass), `prefix_` (a family, every
pass), `none` (no test: the boot and the shutdown alone), `all`. The depth sweep changes depth only for a pass a word
asks for; the header says `# tests <list>`; with no file every test runs, and the compile-time switches still apply on
top. A bench rig writes the file (`pi-rig.sh tests <list>`): an exploratory run makes what answers its question, the
whole suite stays the check before a commit. Desktop, 9.2.2: `cpu_interp,qd_rects@8,emb_nsichneu` boots, runs and
shuts down in 10 s, the checks equal to the full run's.

**Comparing a 68k and a PowerPC.** The same source compiled for each, big-endian both, `int` and `long` 32 bits:

| Family | Times comparable | Same checks | Why |
|---|---|---|---|
| `cpu_` (but `codegen`), `cpu_coremark`, `emb_`, integer `app_` | yes: this machine running this work natively | yes | integer C; only the compiler's back end differs |
| `cpu_codegen` | no | no | each processor's own code, flushed with `FlushCodeCache` or `MakeDataExecutable` |
| `tb_` | as the system's cost | yes but `tb_events` and `tb_textwidth` | on a Power Mac part of the Toolbox is still 68k code under the ROM's emulator; another System's fonts measure differently |
| `qd_`, `cqd_` | yes, the same calls | only with the same System and ROM | the Quadra ROM's QuickDraw and a Power Mac's native one may differ by a pixel; Mac OS 8.5's font smoothing must be off |
| `fp_`, `app_raytrace`, `app_jpeg_enc` | yes | no | a 68881 computes intermediate results in extended and rounds twice; the PowerPC build is compiled `-ffp-contract=off` |
| `fpu_` | — | — | 68k only: a PowerPC has neither the extended format nor these instructions |
| `app_qt_jpeg` | as QuickTime's cost | no | Apple's codec, 68k or native; called by the 68k build only (QuickTimeLib is not linked on PowerPC) |

The fat application's 68k part, built alone (`--68k-only`) and run on a Power Mac, is a third case: a 68k
application under Mac OS's own 68k emulator, inside SheepShaver. Its `cpu_` checks are the 68k engine's; the gap in
time is what the double emulation costs. The 68k build compiles the tests for the 68020 (as applications of the
1990s were compiled), floating point in hardware only where an FPU is required (`fp_`, `fpu_`, `app_jpeg_enc`, `app_raytrace`),
soft everywhere else: CoreMark and Embench are therefore integer and soft-float code on a 68k, as on Embench's
reference, a Cortex-M4 without an FPU; on a PowerPC they use its FPU.

**Scores.** CoreMark's iterations a second are CoreMark's own (the run lasts ten seconds or more and validates its
CRCs; reporting it as a CoreMark score follows EEMBC's rules in `external/coremark/README.md`). Embench's speed is
Embench's definition, reference time / time × gsf, geometric mean of the nineteen, against
`external/embench-iot/baseline-data/speed.json`: 16 for the reference, a Cortex-M4 at 16 MHz; divided by the clock it
is the score per MHz, meaningful for a period machine (`run.py --mhz 33` for a Quadra 650), not for an emulator.
For everything else `run.py --reference FILE` scores each test against a run kept as reference, with a geometric
mean per family and overall over the tests both ran. No reference is committed yet: a period machine's run, a
Quadra 650 or a Power Mac 6100/60, would be the one to keep.

**On the Mac, automatically.** `scripts/build-native-basilisk.sh <name> [configure options]` builds a desktop Basilisk II
from a copy of the `kanjitalk755/macemu` clone (`MACEMU_CLONE`) with Okapia's FPU patches and its translator, against the
dependencies of `MACEMU_DEPS`, into `build/native/<name>/BasiliskII`. `run.py` then compares builds and settings:

```
./scripts/build-native-basilisk.sh softfloat --enable-fpe=softfloat --enable-jit-arm64
./scripts/build-native-basilisk.sh mpfr --enable-jit-arm64                       # upstream's FPU on ARM
python3 tools/okapiabench/run.py --repeat 3 --only fpu_ --save base.json \
    build/native/softfloat/BasiliskII qemu/sd-contents/okapia.rom systems/prepared/sys755.img /tmp/mb \
    "jit=jit true" "interp=jit false" "mpfr=build/native/mpfr/BasiliskII|jit true"
python3 tools/okapiabench/run.py --repeat 3 --compare base.json ...              # after a change
python3 tools/okapiabench/run.py report "OkapiaBench 2026-11-27 1432" pi.txt --reference quadra.txt --mhz 33
```

A configuration is `name=prefs` or `name=binary|prefs`; `--repeat` keeps each test's median, `--save` and `--compare`
keep a baseline, `report` reads files without booting (a Pi's card, a SheepShaver volume, a period machine's disk),
and the last column says whether every configuration computed the same: an exact FPU gives a 68881's bits on any
host, so `fpu_` checks agree between exact cores and runs, interpreted or translated. `--emit-header` writes a run as
the recap's reference.

**The PowerPC engine, through desktop Okapia.** `run.py okapia` boots desktop Okapia (`make -C src/hosts/desktop`)
instead of a Basilisk II. Each run gets a card folder in the work directory: the image cloned (`cp -c`, never the
original), its old MacBench removed from Startup Items (`hdel`, prepared volumes carry one) and OkapiaBench copied in;
an `Okapia_Prefs` with `disk`, `romppc` (a link to `--romppc` or `$OKAPIA_PPC_ROM`), `rom` with `--rom`, `engine
/<image> powerpc` (`--engine 68k` for the other), `extfs /shared`, `extfsname Okapia`, `nosound true` and the
configuration's lines. `okapia --headless --quiet --work-dir <tag>.run` runs it on its own copy, and the result is read
from that copy's `shared/`. Without configurations: `interp="jitppc false"` and `jit="jitppc true"`.

```
RETRO68=~/github-repositories/Retro68-build-ppc ./scripts/build-okapiabench.sh -- -DFAMILY=cpu_ -DSHUTDOWN
RETRO68_BIN=~/github-repositories/Retro68-build-ppc/toolchain/bin OKAPIA_PPC_ROM=9500.rom \
python3 tools/okapiabench/run.py okapia --shutdown --repeat 3 --save ppc.json \
    build/desktop/okapia systems/prepared/sys761.img /tmp/ob a="perfreport false" b="perfreport true"
```

| Option | Effect |
|---|---|
| `--romppc FILE` | the PowerMac ROM (default `$OKAPIA_PPC_ROM`), linked into each card |
| `--rom FILE` | a 68k ROM as well, for `--engine 68k` |
| `--engine powerpc\|68k` | the `engine` line for the volume (default `powerpc`) |
| `--shutdown` | OkapiaBench was built `-DSHUTDOWN`: after `END` the run waits for okapia to exit and is refused unless the code is 3 (Shut Down); without it okapia is killed at `END` |
| `--allow-incomplete` | (every mode) read a result file without `END` instead of refusing it; its column says `INCOMPLETE` |

Every mode: OkapiaBench comes from `OKAPIABENCH_BIN` (default `build/okapiabench/OkapiaBench.bin`), Retro68's hfsutils
from `RETRO68_BIN`, with `HOME` set to the work directory; `OKAPIABENCH_TIMEOUT` (1800 s) ends a run that never writes
`END`. The binary's sha256 is printed with each column and saved in `--save`'s JSON (`okapiabench_sha256`, per
configuration and per result). The last column reads `yes`, `NO` with every check, or `MISSING` with the columns
that lack the test: a test one column ran and another did not is not the same work, and a test missing from some of
`--repeat`'s runs gets a check `missing-in-…`, so never `yes`. With `--compare`, the saved columns' checks are compared
too (`saved <name>`). A file without `END`, a run that died, is refused by `report` and `--reference`.

### Speedometer, unattended

[`tools/speedorun/`](../../tools/speedorun/) runs Speedometer 4.02 with nobody at the keyboard, on any emulator, so
that Okapia, Blue, Basilisk II and SheepShaver are measured by the same hand and compared with the machines in
Speedometer's own *Machine Records*.

- **`speedorun`**, a fat background-only application (Retro68, `scripts/build-speedorun.sh`), sits in Startup Items
  beside `Speedometer 4.02` at the root of the startup volume. It first removes the last run's `Speedometer Report`
  from the root: on a card booted more than once (a Pi's) saving over it asks "Replace existing…?", whose default
  button is Cancel, and the run stops in the save dialog. It launches Speedometer and posts the keys a person
  would press: Escape for the About box (DLOG 136 or 139) and the shareware notice (302), ⌘A (Run All Tests),
  Return for "Are you sure?" (131, asked on 7.5.5 and 8.1, not on 8.6 and 9.2.2), Return for the drive to test
  (500), Return for "All Done!" (140), ⌘T (Save Text Report), Return for the comment (129), the name and Return in
  Standard File's save dialog (-6043). Then it copies the report and its log,
  `speedorun.log`, to every other volume (the host's shared folder) and shuts the Macintosh down with Speedometer
  still open: quitting it asks whether to save the Machine Record, and Yes leads to a file dialog with no default
  button. Blue honours that Shut Down as a real Macintosh would, stops at the question and writes its shared
  folder back only at a completed Shut Down, so `bench.sh` ends a Blue run when the driver's last log line shows
  in the disk image and reads both files from it.
- **`speedorun hook`**, an INIT in `System Folder:Extensions` (`tools/speedorun/hook.s`, 68k, built beside it),
  tells the driver which dialog Speedometer waits on. At startup it patches `GetNewDialog`, `ModalDialog`,
  `DisposeDialog`, `CloseDialog` and the four alerts, writes each call into a ring in the system heap (the DLOG
  number and pointer at creation, the front window at `ModalDialog`, the pointer at closing) and answers Gestalt
  `'SpHk'` with its address. The driver posts each key once `ModalDialog` waits on the dialog that takes it, and
  logs every dialog. No fixed delay, no guess: a 7.5.5 run under the translator takes 55 s instead of 195, and
  9.2.2 with Software Update's check running finishes as it does without.
- **Without the INIT, the processor's use.** A background process gets the processor back only when the front one
  yields, so a `WaitNextEvent` of ours that returns late means Speedometer kept it: that is how the driver knows
  the tests run (8 s kept within 30 s; opening a dialog under an interpreter keeps it 2 s), that a dialog waits (4 s
  without being kept), and that Run All is over (30 s idle after the tests). A background task that takes the
  processor whenever Speedometer yields defeats it ([pitfalls](#pitfalls)).
- **`bench.sh <card> <rounds> <env>...`** (on the M4: `~/okapia-bench/speedo/`) runs each environment on a fresh
  APFS clone of a card, alternated ABAB then BABA, once the rest of the machine is calm, and keeps
  `results/<stamp>-<card>/<env>-<round>.{txt,log,out}`. Environments: `okapia-jit0`, `okapia-jit1` (the card's engine,
  translator off or on), `blue`, `blue-interp`, `basilisk-up` (`UPSTREAM=1 scripts/build-native-basilisk.sh`: the
  pinned kanjitalk755 source without our patches), `sheepshaver-up` (`scripts/build-upstream-sheepshaver.sh`: the
  same source, its own Xcode project, arm64; 128 MB, because with 256 MB it dies at every boot of 8.6). Both
  upstream builds interpret: Basilisk II's JIT is left off, SheepShaver has none on arm64.
- **`report.py`** decodes the *Machine Records* (`refs`), turns the reports into CSV (`csv`) and into the tables below
  (`table`): the median of the rounds, their spread, and each environment against a period machine.

A card is a folder: `hd.dsk` (an installed System, Speedometer and Machine Records at its root, `speedorun` in
Startup Items, `speedorun hook` in Extensions), the ROM (`okapia.rom` or `ppc.rom`), an empty `shared/`, `Okapia_Prefs`. HFS volumes are prepared
with Retro68's hfsutils (`build-speedorun.sh <image>`), HFS+ ones by attaching them with
`hdiutil attach -imagekey diskimage-class=CRawDiskImage` and unpacking the MacBinaries into them with
`tools/speedorun/unmacbin.py`. On 8.5 and later, `FBC Indexing Scheduler` and `Software Update Scheduler` go to
`Extensions (Disabled)` ([why](#pitfalls)).

## Results

The December tables use different baselines for the raw ratings, the period comparisons and the JIT gains.
For example, System 7.5.5 on Pi 4 scores 36.95 with JIT, **5.9×** the Pi interpreter and **28.1×** the Quadra
650 on the CPU test. On M4, runs containing tests under 5 ms give lower bounds. The [summary](#summary)
below the December results preserves the earlier development measurements.

### Speedometer 4 against period machines, MacBook Pro M4 and Pi 4 (2026-12-13 and 14)

Speedometer 4.02 run by [speedorun](#speedometer-unattended) on the MacBook Pro M4 (macOS 27.2.1), three rounds per
environment alternated, each on a fresh clone of the card; 256 MB of Mac RAM (SheepShaver 128 MB), 800×600.
Okapia: desktop build with `OKAPIA_JIT_PPC=1`, `jit`/`jitppc` off then on; `main` at `a485eab` for the 68k
rows, at `3e459e9` (with `0075`) for the PowerPC ones (2026-12-14), whose cards have their schedulers disabled and
whose clock starts on a Wednesday noon ([why](#speedometer-unattended)). Basilisk II and
SheepShaver upstream: kanjitalk755 `474ea0ab` as published, interpreted. Blue 2026.12.2, JIT and `--interp`. The
Systems are the ones installed in the workspaces' volumes, Speedometer and the driver added; there is no installed
7.6.1 there, so 7.5.5 stands in for it. The reference rows are Speedometer's own *Machine Records*, decoded by
`report.py refs`: Quadra 650 and 840AV on 7.1, and the iMac G3 on 8.5.1 (the record named `iMac 8.5.1 3:2`, whose
Graphics test was not run, hence no `Graf` or Performance Rating). A record holds the raw times, and the averages
recomputed from them match the ones it stores.

The Pi 4 rows (4 GB, 1.5 GHz, the bench rig: [Testing](testing-and-debugging.md)) ran the same four cards copied to
its card, through `tools/speedorun/pi-bench.sh` and the rig's console: `prefs` picks the card and the translator, the
board reboots, the report comes back over the UART. The kernel: `main` at `3e459e9` with both translators
(`OKAPIA_JIT_ARM64=1 OKAPIA_JIT_PPC=1`) and the libraries' stamp check (banner `261213-3e459e9+4898`), 2026-12-14.
Every round boots the same image on a Pi, where the M4 clones a fresh one: speedorun removes the last round's report
first. A first kernel, built the evening before in a copy of the tree, had linked a FatFs without fast seek: every
file of 1 MB or more read as 0 bytes, so the PowerPC engine stopped at "No ROM", and its 68k rows ran with every seek
following the FAT chain ([Storage](../topics/storage.md)). They were run again; their `Disk` was 3.78 to 3.91, it is
3.45 to 3.52 with fast seek in effect, the other ratings within 1 %. Not explained yet: a map lookup should not cost
more than a chain walk on these one-piece images. The PowerPC rows ran with `speedorun hook` (2026-12-14): a run
takes 102 to 227 s; without it one took 52 minutes for the same ratings, waiting for 30 quiet seconds.

**Reading key.** Ratings, the median of the rounds; **bigger is faster**. Benchmark Mix (`BenchAve`), `CPU`,
`Graf`, `Disk`, `Math`, the Performance Rating and the colour tests: Quadra 605 = 1; FPU tests: Quadra 650 = 1.
*spread*: (max − min) / median of `BenchAve` over the rounds. *(n/m)*: only n of the m rounds measured it (Blue's
`Disk` was timed at 0 in the others, which also voids their Performance Rating). *shortest*: the briefest test of
the run in ms; **‡ under 5 ms: the ratings are floors set by Speedometer's clock, not measurements**, and every
ratio built on them is a lower bound. The second table of each System divides by the period machine: ×20 means
twenty times that machine's rating. Every run's figures: `report.py csv`.

#### System 7.5.5, 68k engine (standing in for 7.6.1)

| Environment | runs | CPU | Graf | Disk | Math | PR | BenchAve | FPUAve | ColorAve | spread | shortest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Okapia, interpreter | 3 | 43.70 | 33.25 | 4.96 | 790.68 | 17.05 | 55.86 | 34.66 | 48.65 | 3 % | 13.4 |
| Okapia, translator | 3 | 330.60 | 435.07 | 4.94 | 3079.34 | 23.59 | 566.53 | 62.13 | 457.83 | 1 % | 0.6 ‡ |
| Okapia on a Pi 4, interpreter | 3 | 6.24 | 4.46 | 3.45 | 97.33 | 5.25 | 7.52 | 4.27 | 6.56 | 0 % | 97.7 |
| Okapia on a Pi 4, translator | 3 | 36.95 | 48.16 | 3.47 | 375.62 | 13.33 | 65.09 | 7.48 | 44.66 | 1 % | 6.7 |
| Basilisk II upstream (interpreter) | 3 | 36.16 | 32.70 | 8.31 | 478.57 | 22.51 | 45.21 | 10.24 | 47.45 | 3 % | 14.4 |
| *Mac Quadra 650* (System 7.1.0) | — | 1.32 | 1.31 | 1.93 | 19.17 | 1.56 | 1.89 | 1.01 | 1.08 | — | 289.5 |
| *Mac Quadra 840AV* (System 7.1.0) | — | 1.58 | 0.40 | 3.38 | 24.03 | 1.76 | 2.26 | 1.18 | 1.47 | — | 237.6 |
| *iMac 8.5.1 3:2* (System 8.5.1) | — | 15.30 | — | 4.93 | 644.46 | — | 76.39 | 27.29 | 9.16 | — | 13.4 |

Against the Mac Quadra 650 (System 7.1.0): environment ÷ machine, bigger is faster.

| Environment | CPU | Disk | BenchAve | FPUAve | ColorAve |
|---|---:|---:|---:|---:|---:|
| Okapia, interpreter | ×33.2 | ×2.6 | ×29.5 | ×34.2 | ×44.9 |
| Okapia, translator | ×251.2 | ×2.6 | ×299.1 | ×61.4 | ×422.0 |
| Okapia on a Pi 4, interpreter | ×4.7 | ×1.8 | ×4.0 | ×4.2 | ×6.0 |
| Okapia on a Pi 4, translator | ×28.1 | ×1.8 | ×34.4 | ×7.4 | ×41.2 |
| Basilisk II upstream (interpreter) | ×27.5 | ×4.3 | ×23.9 | ×10.1 | ×43.7 |

#### Mac OS 8.1, 68k engine

| Environment | runs | CPU | Graf | Disk | Math | PR | BenchAve | FPUAve | ColorAve | spread | shortest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Okapia, interpreter | 3 | 42.66 | 32.96 | 4.95 | 791.15 | 16.93 | 55.93 | 34.76 | 48.28 | 1 % | 13.8 |
| Okapia, translator | 3 | 317.17 | 423.98 | 4.92 | 3032.66 | 23.45 | 560.86 | 62.12 | 454.76 | 1 % | 0.7 ‡ |
| Okapia on a Pi 4, interpreter | 3 | 6.24 | 4.52 | 3.47 | 97.16 | 5.29 | 7.51 | 4.25 | 6.55 | 0 % | 98.1 |
| Okapia on a Pi 4, translator | 3 | 36.92 | 50.16 | 3.52 | 358.75 | 13.54 | 64.98 | 7.50 | 44.64 | 0 % | 6.7 |
| Basilisk II upstream (interpreter) | 3 | 35.66 | 32.67 | 7.24 | 473.67 | 20.76 | 44.27 | 9.68 | 47.29 | 1 % | 14.0 |
| *Mac Quadra 650* (System 7.1.0) | — | 1.32 | 1.31 | 1.93 | 19.17 | 1.56 | 1.89 | 1.01 | 1.08 | — | 289.5 |
| *Mac Quadra 840AV* (System 7.1.0) | — | 1.58 | 0.40 | 3.38 | 24.03 | 1.76 | 2.26 | 1.18 | 1.47 | — | 237.6 |
| *iMac 8.5.1 3:2* (System 8.5.1) | — | 15.30 | — | 4.93 | 644.46 | — | 76.39 | 27.29 | 9.16 | — | 13.4 |

Against the Mac Quadra 650 (System 7.1.0): environment ÷ machine, bigger is faster.

| Environment | CPU | Disk | BenchAve | FPUAve | ColorAve |
|---|---:|---:|---:|---:|---:|
| Okapia, interpreter | ×32.4 | ×2.6 | ×29.5 | ×34.3 | ×44.5 |
| Okapia, translator | ×241.0 | ×2.6 | ×296.1 | ×61.4 | ×419.2 |
| Okapia on a Pi 4, interpreter | ×4.7 | ×1.8 | ×4.0 | ×4.2 | ×6.0 |
| Okapia on a Pi 4, translator | ×28.1 | ×1.8 | ×34.3 | ×7.4 | ×41.2 |
| Basilisk II upstream (interpreter) | ×27.1 | ×3.8 | ×23.4 | ×9.6 | ×43.6 |

#### Mac OS 8.6, PowerPC engine

| Environment | runs | CPU | Graf | Disk | Math | PR | BenchAve | FPUAve | ColorAve | spread | shortest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Okapia, interpreter | 3 | 32.80 | 19.12 | 4.73 | 7251.21 | 14.25 | 210.40 | 82.69 | 23.05 | 8 % | 4.6 ‡ |
| Okapia, translator | 3 | 312.75 | 252.43 | 4.92 | 15303.97 | 23.17 | 1485.82 | 431.37 | 287.24 | 5 % | 0.6 ‡ |
| Okapia on a Pi 4, interpreter | 3 | 4.29 | 2.90 | 4.11 | 766.60 | 4.07 | 25.85 | 9.60 | 3.52 | 1 % | 42.5 |
| Okapia on a Pi 4, translator | 3 | 43.81 | 33.99 | 3.65 | 2997.26 | 13.78 | 210.15 | 53.85 | 32.39 | 1 % | 5.1 |
| SheepShaver upstream (interpreter) | 3 | 36.90 | 21.25 | 4.78 | 7690.50 | 14.89 | 230.95 | 89.50 | 24.91 | 2 % | 4.4 ‡ |
| Blue, interpreter | 3 | 27.53 | 15.97 | 4.52 (2/3) | 2936.92 | 12.82 (2/3) | 116.84 | 37.58 | 21.14 | 2 % | 12.5 |
| Blue, JIT | 3 | 304.84 | 206.47 | 4.59 (1/3) | 19237.89 | 21.57 (1/3) | 1080.03 | 337.58 | 281.88 | 11 % | 0.8 ‡ |
| *Mac Quadra 650* (System 7.1.0) | — | 1.32 | 1.31 | 1.93 | 19.17 | 1.56 | 1.89 | 1.01 | 1.08 | — | 289.5 |
| *Mac Quadra 840AV* (System 7.1.0) | — | 1.58 | 0.40 | 3.38 | 24.03 | 1.76 | 2.26 | 1.18 | 1.47 | — | 237.6 |
| *iMac 8.5.1 3:2* (System 8.5.1) | — | 15.30 | — | 4.93 | 644.46 | — | 76.39 | 27.29 | 9.16 | — | 13.4 |

Against the iMac 8.5.1 3:2 (System 8.5.1): environment ÷ machine, bigger is faster.

| Environment | CPU | Disk | BenchAve | FPUAve | ColorAve |
|---|---:|---:|---:|---:|---:|
| Okapia, interpreter | ×2.1 | ×1.0 | ×2.8 | ×3.0 | ×2.5 |
| Okapia, translator | ×20.4 | ×1.0 | ×19.5 | ×15.8 | ×31.4 |
| Okapia on a Pi 4, interpreter | ×0.3 | ×0.8 | ×0.3 | ×0.4 | ×0.4 |
| Okapia on a Pi 4, translator | ×2.9 | ×0.7 | ×2.8 | ×2.0 | ×3.5 |
| SheepShaver upstream (interpreter) | ×2.4 | ×1.0 | ×3.0 | ×3.3 | ×2.7 |
| Blue, interpreter | ×1.8 | ×0.9 | ×1.5 | ×1.4 | ×2.3 |
| Blue, JIT | ×19.9 | ×0.9 | ×14.1 | ×12.4 | ×30.8 |

#### Mac OS 9.2.2, PowerPC engine

| Environment | runs | CPU | Graf | Disk | Math | PR | BenchAve | FPUAve | ColorAve | spread | shortest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Okapia, interpreter | 3 | 31.99 | 17.46 | 4.59 | 7062.14 | 13.64 | 194.72 | 82.04 | 21.59 | 7 % | 4.8 ‡ |
| Okapia, translator | 3 | 313.36 | 244.28 | 4.91 | 15080.06 | 23.14 | 1461.39 | 416.82 | 273.34 | 11 % | 0.6 ‡ |
| Okapia on a Pi 4, interpreter | 3 | 3.77 | 2.55 | 3.35 | 713.14 | 3.53 | 23.12 | 8.57 | 3.11 | 5 % | 44.6 |
| Okapia on a Pi 4, translator | 3 | 43.88 | 31.26 | 3.32 | 3330.57 | 12.69 | 189.33 | 46.78 | 31.30 | 2 % | 5.3 |
| Blue, interpreter | 3 | 26.76 | 15.95 | 3.81 (2/3) | 2884.62 | 11.60 (2/3) | 115.05 | 36.82 | 20.96 | 43 % | 12.6 |
| Blue, JIT | 3 | 299.15 | 177.72 | 4.40 (1/3) | 20010.67 | 20.64 (1/3) | 546.40 | 278.75 | 202.05 | 12 % | 0.9 ‡ |
| *Mac Quadra 650* (System 7.1.0) | — | 1.32 | 1.31 | 1.93 | 19.17 | 1.56 | 1.89 | 1.01 | 1.08 | — | 289.5 |
| *Mac Quadra 840AV* (System 7.1.0) | — | 1.58 | 0.40 | 3.38 | 24.03 | 1.76 | 2.26 | 1.18 | 1.47 | — | 237.6 |
| *iMac 8.5.1 3:2* (System 8.5.1) | — | 15.30 | — | 4.93 | 644.46 | — | 76.39 | 27.29 | 9.16 | — | 13.4 |

Against the iMac 8.5.1 3:2 (System 8.5.1): environment ÷ machine, bigger is faster.

| Environment | CPU | Disk | BenchAve | FPUAve | ColorAve |
|---|---:|---:|---:|---:|---:|
| Okapia, interpreter | ×2.1 | ×0.9 | ×2.5 | ×3.0 | ×2.4 |
| Okapia, translator | ×20.5 | ×1.0 | ×19.1 | ×15.3 | ×29.8 |
| Okapia on a Pi 4, interpreter | ×0.2 | ×0.7 | ×0.3 | ×0.3 | ×0.3 |
| Okapia on a Pi 4, translator | ×2.9 | ×0.7 | ×2.5 | ×1.7 | ×3.4 |
| Blue, interpreter | ×1.7 | ×0.8 | ×1.5 | ×1.3 | ×2.3 |
| Blue, JIT | ×19.6 | ×0.9 | ×7.2 | ×10.2 | ×22.1 |

What the tables say, and what they cannot:

- **Pi 4 against a Quadra 650**: interpreted, ×4.7 a Quadra 650 in `CPU` and ×4 in `BenchAve`; with
  the 68k translator ×28 and ×34. Its translated tests last 6.7 ms at the shortest, above the clock's floor: these are
  measurements, the M4's are not. Its `Disk` (3.45 to 3.52) is ×1.8 a Quadra 650 through the card and the same
  barrier policy; its FPU average (×4.2 interpreted, ×7.4 translated) gains least, the softfloat 68881 in both.
- **On PowerPC the Pi 4 is a third of an iMac G3 interpreted and three iMacs translated**: on 8.6, `CPU` ×0.3 and
  ×2.9 the iMac 8.5.1, `BenchAve` ×0.3 and ×2.8 (25.9 and 210: the translated Pi equals the interpreted M4, 210.4).
  The translator multiplies `CPU` by 10.2 on 8.6 and 11.6 on 9.2.2, the FPU average by 5.6 and 5.5. Its shortest
  test lasts 5.1 to 5.3 ms, just above the clock's floor. 9.2.2 interpreted is 12 % under 8.6 (`CPU` 3.77 against
  4.29), where the M4 shows 2 %.

- **The translators are beyond what Speedometer can time.** Under Okapia's and Blue's translators most tests last
  0.6 to 3 ms. "×250 a Quadra 650" and "×20 an iMac" are floors; their order between Okapia and Blue is not a
  result. The M4’s 68k interpreter stays above the floor. The shortest tests for the
  PowerPC interpreters in Okapia and SheepShaver also fall below 5 ms on the M4.
- **68k, interpreters**: Okapia's interpreter is ahead of Basilisk II upstream on every processor figure (`CPU` 43.7
  against 36.2 on 7.5.5, `BenchAve` 55.9 against 45.2), and its FPU average is 3.4 times upstream's (34.7 against
  10.2): the 68881 in softfloat against upstream's MPFR. `Graf` and the colour tests are even.
- **`Disk` is the data safety policy, not the processor**: 4.9 for Okapia, interpreter and translator alike, against
  8.3 and 7.2 for Basilisk II upstream, because Okapia's desktop host puts a barrier (`F_BARRIERFSYNC`) after every
  write to an image ([Desktop](../topics/desktop.md)) and upstream does not. The Performance Rating weighs `Disk` in
  and moves little: 17 to 23 whatever the processor does.
- **PowerPC, interpreters before `0075`**: Okapia’s interpreter trailed SheepShaver upstream on 8.6 (`CPU` 21.4 against 36.9,
  `BenchAve` 159 against 231, FPU 59 against 90), from the same kpx_cpu source: **the memory accessor, since
  fixed**. The build flags are the same (`-O3 -g`, no LTO, the same defines but the port's), and so are the hot
  handlers; but Okapia's `vm_do_get_real_address`, grown with the port's banks and routes, was no longer inlined.
  Every guest load and store became a call through about forty instructions of route checks, and each handler
  making one saved five register pairs for it: under `sample`, a quarter of the engine thread, where upstream's
  accessor is one `ORR` of a constant. A per-block `usb_shim_hook_at` call took 4 % more. Patch `0075` keeps one
  window per route inline ([PowerPC engine](../topics/engine-powerpc.md#memory-layout)). Remeasured on the MacBook
  Air M3 (2026-12-13; 8.6 card, interpreter; median of the runs, bigger is faster; the before runs' first one ran
  under `sample`):

  | Build | runs | CPU | BenchAve | FPUAve | ColorAve |
  |---|---:|---:|---:|---:|---:|
  | Okapia `a485eab` | 4 | 17.06 | 124.57 | 43.31 | 15.16 |
  | Okapia with `0075` | 8 | 27.77 | 182.64 | 63.16 | 20.45 |
  | SheepShaver upstream | 1 | 28.66 | 181.22 | 58.50 | 20.35 |

  On 9.2.2, whose interpreted time goes more to the NanoKernel 2 route's own work, `CPU` 21.7 to 22.1 became
  23.5 to 25.4 and `BenchAve` 149 to 151 became 164 to 177 (3 runs before, 2 after; this card's runs spread more).
  Of nine runs with `0075` on 8.6, the first, under `sample`, stopped between the end of the tests and the report
  and is not counted; the eight after it, and five on 9.2.2, finished. Later stops on 9.2.2 were Software Update's
  weekly check, not `0075` ([pitfalls](#pitfalls)).
  OkapiaBench agrees ([processor tests](#okapiabench-on-the-powerpc-accessor-before-and-after-0075-the-m3-2026-12-13)).
  In the tables, with `0075` on the M4: `CPU` 32.8 against SheepShaver's 36.9 on 8.6 (it was 21.4), `BenchAve`
  210 against 231, FPU 83 against 90; 32.0 and 195 on 9.2.2. Blue's interpreter: `CPU` 27.5, `BenchAve` 117.
- **SheepShaver upstream does not start 9.2.2** with the Old World ROM of the cards (nothing in 15 minutes), and dies
  at every boot of 8.6 with 256 MB of RAM (128 MB used).
- **Run-to-run**: 1 to 3 % on `BenchAve` for the interpreters (7 and 8 % for Okapia's PowerPC one on the M4), 5 to
  11 % for the translators (floors moving by a millisecond), 0 to 5 % on the Pi, 43 % once for Blue's interpreter on
  9.2.2 (one round apart).

### Summary

**Historical runs.** These screenshots cover earlier builds and test configurations. Use the
[December results](#results) for the matched M4 and Pi 4 comparison.

| Environment | Engine | CPU | Graf | Disk | Math | PR | Bench. Ave. | FPU Ave. | Color Ave. | Reference shown |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| [Basilisk II native, MacBook Pro M4](<../../benchmark/basilisk arm64 macbook pro m4.png>) | 68k | 43.36 | 34.72 | 9.42 | 468.29 | 25.44 | 46.64 | 9.21 | 49.67 | Quadra 650 |
| [Okapia, QEMU raspi3b on M4 — first](<../../benchmark/okapia in rpi3 qemu in macbook pro m4.png>) | 68k | 2.33 | 0.00² | 2.24 | 28.15 | 0.00² | 2.90 | 0.86 | 2.66² | Quadra 650 |
| [Okapia, QEMU raspi3b on M4 — later](<../../benchmark/okapia in rpi3 qemu in macbook pro m4 - basilisk.png>) | 68k | 5.14 | 1.68 | 4.48 | 65.77 | 3.30 | 5.78 | 2.82 | 2.48 | Quadra 650 |
| [Okapia, Raspberry Pi 4 — first](<../../benchmark/okapia rpi4 68K basilisk.png>) | 68k | 2.25 | 1.06 | 3.40 | 28.76 | 1.91 | 2.38 | 1.12 | 1.92 | Quadra 650 |
| [Okapia, Raspberry Pi 4 — rev2](<../../benchmark/okapia rpi4 68K basilisk-rev2.png>) | 68k | 6.84 | 3.18 | 3.72 | 94.45 | 4.82 | 7.15 | 2.98 | 5.58 | Quadra 650 |
| [Okapia, Raspberry Pi 4 — translator](#raspberry-pi-4-with-the-68k-translator-2026-11-15)³ | 68k | 35.01 | 28.08 | 3.53 | 177.67 | 12.60 | 55.26 | 3.81 | 33.94 | Quadra 650 |
| [Okapia, QEMU raspi3b on M4](<../../benchmark/okapia in rpi3 qemu in macbook pro m4 - sheepshaver.png>) | PowerPC | 1.56 | 0.00² | 3.36 | 319.94 | 3.16 | 7.50 | 3.02 | 1.13² | Power Mac 8100/80AV |
| [Okapia, Raspberry Pi 4 — first](<../../benchmark/okapia rpi4 ppc sheepshaver.png>) | PowerPC | 1.24 | 0.46 | 4.72 | 208.52 | 0.98 | 5.17 | 1.87 | 0.90 | Power Mac 6100/60 |
| [Okapia, Raspberry Pi 4 — rev2](<../../benchmark/okapia rpi4 ppc sheepshaver-rev2.png>) | PowerPC | 2.96 | 0.95 | 3.08 | 492.45 | 1.99 | 11.08 | 4.62 | 2.08 | Power Mac 6100/60 |

"rev2" is after the first batch of seven performance changes ([68k engine](../topics/engine-68k.md#performance-work-pi-4)),
applied together: the before/after ratio is their combined effect, not each one's. The two QEMU 68k captures differ
in the depths offered (8-bit only, then all), with no revision recorded, so their gap cannot be attributed.

¹ The native capture shows CPU 1.32 and Math 19.17 for the same record; a rounding difference.
² `0.00` means the test or depth was not run; the colour average is then 8-bit only and not comparable.
³ `OKAPIA_JIT_ARM64=1`, `jit true`, binary128 FPU (2026-11-15). With the FPU translated in softfloat the FPU average
is 6.26 ([below](#raspberry-pi-4-the-fpu-translated-2026-11-16)).

### 68k engine, detailed

| Test | Basilisk II, M4 native | QEMU first | QEMU later | Pi 4 first | Pi 4 rev2 | Quadra 650¹ |
|---|---:|---:|---:|---:|---:|---:|
| CPU | 43.36 | 2.33 | 5.14 | 2.25 | 6.84 | 1.31 |
| Graf | 34.72 | 0.00 | 1.68 | 1.06 | 3.18 | 1.31 |
| Disk | 9.42 | 2.24 | 4.48 | 3.40 | 3.72 | 1.93 |
| Math | 468.29 | 28.15 | 65.77 | 28.76 | 94.45 | 19.16 |
| PR | 25.44 | 0.00 | 3.30 | 1.91 | 4.82 | 1.56 |
| K'Whet | 126.28 | 13.85 | 23.96 | 8.46 | 26.59 | 6.93 |
| Dhry | 31.92 | 1.69 | 3.93 | 1.37 | 3.45 | 1.38 |
| Towers | 37.54 | 1.79 | 3.96 | 1.69 | 4.95 | 1.36 |
| Quicksort | 37.09 | 1.77 | 3.88 | 1.63 | 4.76 | 1.35 |
| Bubble Sort | 30.55 | 1.33 | 2.97 | 1.15 | 3.88 | 1.34 |
| Queens | 31.04 | 1.46 | 3.38 | 1.37 | 4.29 | 1.32 |
| Puzzle | 42.56 | 1.79 | 3.59 | 2.00 | 4.13 | 1.38 |
| Permute | 44.14 | 1.88 | 4.27 | 2.17 | 6.16 | 1.29 |
| Int. Matrix | 56.04 | 1.92 | 4.55 | 2.28 | 7.02 | 1.34 |
| Sieve | 29.23 | 1.48 | 3.35 | 1.67 | 4.26 | 1.24 |
| **Bench. Ave.** | **46.64** | **2.90** | **5.78** | **2.38** | **7.15** | **1.89** |
| FPU FFT | 5.45 | 0.54 | 1.51 | 0.78 | 2.16 | 0.99 |
| FPU K'Whet | 15.36 | 1.42 | 5.19 | 1.61 | 4.10 | 1.05 |
| FPU Matrix | 6.81 | 0.63 | 1.75 | 0.96 | 2.69 | 1.00 |
| **FPU Ave.** | **9.21** | **0.86** | **2.82** | **1.12** | **2.98** | **1.01** |
| B&W | 44.12 | 0.00 | 2.12 | 1.29 | 4.05 | 0.98 |
| 2 Bit | 44.52 | 0.00 | 2.10 | 1.66 | 4.67 | 1.03 |
| 4 Bit | 49.24 | 0.00 | 2.15 | 1.98 | 5.63 | 1.19 |
| 8 Bit | 54.86 | 2.66 | 2.86 | 2.28 | 6.71 | 1.07 |
| 16 Bit | 55.62 | 0.00 | 3.15 | 2.39 | 6.85 | 1.15 |
| **Color Ave.** | **49.67** | **2.66¹** | **2.48** | **1.92** | **5.58** | **1.08** |

### PowerPC engine, detailed

| Test | Okapia QEMU | Power Mac 8100/80AV | Pi 4 first | Pi 4 rev2 | Power Mac 6100/60 |
|---|---:|---:|---:|---:|---:|
| CPU | 1.56 | 4.18 | 1.24 | 2.96 | 3.13 |
| Graf | 0.00 | 2.08 | 0.46 | 0.95 | 1.51 |
| Disk | 3.36 | 1.80 | 4.72 | 3.08 | 1.70 |
| Math | 319.94 | 145.54 | 208.52 | 492.45 | 107.33 |
| PR | 3.16 | 2.84 | 0.98 | 1.99 | 2.25 |
| K'Whet | 50.53 | 26.74 | 37.45 | 77.02 | 27.47 |
| Dhry | 1.99 | 4.50 | 1.12 | 2.72 | 3.31 |
| Towers | 2.67 | 5.01 | 1.51 | 3.62 | 4.10 |
| Quicksort | 3.69 | 6.48 | 2.14 | 5.07 | 4.85 |
| Bubble Sort | 1.99 | 4.07 | 1.22 | 2.85 | 3.04 |
| Queens | 1.85 | 4.52 | 1.14 | 2.78 | 3.23 |
| Puzzle | 2.72 | 5.92 | 1.79 | 4.99 | 4.42 |
| Permute | 2.57 | 5.80 | 1.77 | 3.90 | 4.40 |
| Int. Matrix | 4.85 | 6.74 | 2.42 | 5.58 | 5.04 |
| Sieve | 2.10 | 3.97 | 1.14 | 2.97 | 2.97 |
| **Bench. Ave.** | **7.50** | **7.38** | **5.17** | **11.08** | **6.28** |
| FPU FFT | 2.97 | 7.24 | 1.73 | 4.01 | 5.40 |
| FPU K'Whet | 2.72 | 1.96 | 2.07 | 5.17 | 1.55 |
| FPU Matrix | 3.38 | 6.43 | 1.81 | 4.69 | 6.57 |
| **FPU Ave.** | **3.02** | **5.94** | **1.87** | **4.62** | **4.51** |
| B&W | 0.00 | 2.38 | 0.58 | 1.16 | 1.31 |
| 2 Bit | 0.00 | 1.99 | 0.78 | 1.77 | 1.62 |
| 4 Bit | 0.00 | 1.72 | 0.82 | 1.92 | 1.56 |
| 8 Bit | 1.13 | 1.43 | 1.01 | 2.42 | 1.57 |
| 16 Bit | 0.00 | 1.14 | 1.30 | 3.04 | 1.18 |
| **Color Ave.** | **1.13¹** | **1.73** | **0.90** | **2.08** | **1.45** |


### Raspberry Pi 4, rev2

**Basilisk II (68k)** — Quadra-class with margin:

| Area | rev2 / first | rev2 / Quadra 650 |
|---|---:|---:|
| CPU | 3.04× | 5.22× |
| Graf | 3.00× | 2.43× |
| Disk | 1.09× | 1.93× |
| Math | 3.28× | 4.93× |
| PR | 2.52× | 3.09× |
| Bench. Ave. | 3.00× | 3.78× |
| FPU Ave. | 2.66× | 2.95× |
| Color Ave. | 2.91× | 5.17× |

Median of the integer subtests: 4.53 (first 1.68, Quadra 1.35), 3.36× the Quadra. Every integer subtest beats its
reference, `Dhry` included (2.50×); all three FPU subtests too; disk 1.93× with no write cache. Further 68k work is
comfort, thermal efficiency or real workloads, no longer catching up.

**SheepShaver (PowerPC)** — close to a Power Mac 6100/60, graphics still short:

| Area | rev2 / first | rev2 / Power Mac 6100/60 |
|---|---:|---:|
| CPU | 2.39× | 0.95× |
| Graf | 2.07× | 0.63× |
| Disk | 0.65× | 1.81× |
| Math | 2.36× | 4.59× |
| PR | 2.03× | 0.88× |
| Bench. Ave. | 2.14× | 1.76× (pulled by `K'Whet` 77.02) |
| FPU Ave. | 2.47× | 1.02× (FFT 74%, Matrix 71%, K'Whet over 3×) |
| Color Ave. | 2.31× | 1.43× |

Median of the integer subtests: 3.76 (first 1.64, 6100/60 4.25), 0.88× the Power Mac. `Quicksort`, `Puzzle` and
`Int. Matrix` beat the reference, `Sieve` matches it. Speedometer is a fat application, so these figures describe the
native PowerPC path, not 68k applications under the PowerPC environment's own emulator.

### Raspberry Pi 4 against the MacBook Pro M4

Geekbench 7: [Pi 4 Model B Rev 1.1](https://browser.geekbench.com/v7/cpu/319984) single-core 264, multi-core 369;
[MacBook Pro 14" M4](https://browser.geekbench.com/v7/cpu/328324) 3,286 and 14,315 — **12.45× single-core**. Single-core
is the relevant ratio: the interpreter runs the guest processor on one core.

| Speedometer 68k | M4 native | Pi 4 rev2 | M4 advantage | Relative to Geekbench single-core |
|---|---:|---:|---:|---:|
| CPU | 43.36 | 6.84 | 6.34× | 0.51× |
| Bench. Ave. | 46.64 | 7.15 | 6.52× | 0.52× |
| Median of integer subtests | 37.32 | 4.53 | 8.25× | 0.66× |
| Math | 468.29 | 94.45 | 4.96× | 0.40× |
| PR | 25.44 | 4.82 | 5.28× | 0.42× |
| FPU Ave. | 9.21 | 2.98 | 3.09× | 0.25× |
| Graf | 34.72 | 3.18 | 10.92× | 0.88× |
| Color Ave. | 49.67 | 5.58 | 8.90× | 0.71× |
| Disk | 9.42 | 3.72 | 2.53× | 0.20× |

The first Pi run amplified the hardware gap (the M4 led by 19 to 22× on integer tests against 12.45× in Geekbench);
after rev2 it leads by 6.34× on CPU. The initial shortfall was configuration and porting, not a fundamental limit of
Basilisk. Subsystems do not scale with Geekbench: they include maths libraries, storage and video presentation.

### Raspberry Pi 4 with the 68k translator (2026-11-15)

Kernel `d7772c0` built with `OKAPIA_JIT_ARM64=1`, `jit true`, ARM clock 1500 MHz, Mac at 1280×720 in thousands of
colours shown at ×2. Speedometer 4.0.2 run by the owner, once with `qdaccel off` and once with `qdaccel sync`,
each session ended with Shut Down. The reference column is a record made on the same board without the
translator. System version and `frameskip` were not noted. In a session of the same day the Mac's tick count
stayed within 0.2 % of the clock under the translator, so the scores are not flattered by lost ticks.

| Test | Interpreter | Translator | Translator + `qdaccel sync` | Translator / interpreter |
|---|---:|---:|---:|---:|
| CPU | 6.53 | 35.01 | 35.17 | 5.4× |
| Graf | 3.96 | 28.08 | 35.48 | 7.1× |
| Disk | 3.47 | 3.53 | 3.46 | 1.0× |
| Math | 95.04 | 177.67 | 174.76 | 1.9× |
| PR | 5.11 | 12.60 | 12.78 | 2.5× |
| K'Whet | 24.14 | 36.09 | 36.41 | 1.5× |
| Dhry | 3.19 | 50.68 | 52.09 | 15.9× |
| Towers | 4.75 | 60.03 | 59.71 | 12.6× |
| Quicksort | 4.55 | 46.05 | 46.07 | 10.1× |
| Bubble Sort |  | 55.75 | 55.65 |  |
| Queens | 4.10 | 57.09 | 56.31 | 13.9× |
| Puzzle | 5.77 | 58.56 | 58.02 | 10.1× |
| Permute | 5.84 | 58.78 | 56.96 | 10.1× |
| Int. Matrix | 6.73 | 76.29 | 76.67 | 11.3× |
| Sieve | 4.06 | 53.32 | 53.45 | 13.1× |
| **Bench. Ave.** |  | **55.26** | **55.13** |  |
| FPU FFT | 2.07 | 2.68 | 2.69 | 1.3× |
| FPU K'Whet | 4.34 | 5.09 | 4.69 | 1.2× |
| FPU Matrix | 2.45 | 3.66 | 3.58 | 1.5× |
| **FPU Ave.** | 2.96 | 3.81 | 3.64 | 1.3× |
| B&W | 4.46 | 23.18 | 25.36 | 5.2× |
| 2 Bit |  | 24.07 | 24.27 |  |
| 4 Bit |  | 29.16 | 26.56 |  |
| 8 Bit | 6.44 | 34.51 | 38.20 | 5.4× |
| 16 Bit | 6.78 | 58.81 | 54.78 | 8.7× |
| **Color Ave.** | 5.64 | 33.94 | 33.83 | 6.0× |

Read off two screenshots; the reference values of Bubble Sort, 2 Bit, 4 Bit and Bench. Ave. were not legible.

- **The translator**: 5.4× on CPU, 10 to 16× on the integer tests, 7.1× on Graf, 6× on the colour average.
  What does not move is what it does not touch: the disk, and floating point, which stays in the binary128
  core. Against a Quadra 650 (CPU 1.31) the CPU line is 27×; the integer average is above the interpreted
  Basilisk II on the MacBook Pro M4 of the first table (55 against 46.64).
- **The `qdaccel sync` column measures almost nothing of `qdaccel`.** Until the fix of the same day the hooks
  were the Finder's own patch and were out of the trap table whenever Speedometer was in front (the hooks
  are on the `wip-quickdraw` branch since 2026-11-26). Graf at 35.48 against 28.08 cannot be credited to them; one run
  each, and the cause of that gap is not known. The column stays as a second run of the translator: its lines
  differ from the first by 1 to 3 %, the colour lines by up to 11 %, Graf by 26 %.
- **Owed**: both columns again with a kernel that carries the fix, OkapiaBench beside Speedometer, the System
  version, depth and `frameskip` written down. Done in part the same night: next section.

### Raspberry Pi 4, the FPU translated (2026-11-16)

Speedometer 4.0.2, read off the screen by the owner, one run; kernel with the softfloat FPU and the translator's
FPU instructions (T1–T3), `jit true`, System 7.6.1, ARM at 1500 MHz. Not the trace build, so no `okapia-fpu` timing.
Earlier columns from the runs above, with the translator:

| Test | binary128 (2026-11-15) | softfloat before T1 (2026-11-16) | softfloat, T1–T3 | vs binary128 |
|---|---:|---:|---:|---:|
| FPU FFT | 2.68 | 2.29 | 4.70 | 1.75× |
| FPU K'Whet | 5.09 | 6.09 | 7.89 | 1.55× |
| FPU Matrix | 3.66 | 3.00 | 6.18 | 1.69× |
| FPU average (computed) | 3.81 | 3.79 | 6.26 | 1.64× |
| Math | 177.67 | 241.45 | 276 | 1.55× |
| K'Whet (benchmark section) | 36.09 | 44.97 | 72.22 | 2.00× |

**Then with `FMOVEM` translated and declined F-line instructions no longer chained** (kernel of 10:21, one run, trace
build): FFT 4.36, Matrix 5.86, FPU K'Whet 2.4 on its first pass and 10.2 on the next ones, Math 387, the benchmark
section's K'Whet 34 then 84. The trace showed about 250,000 `FDIV`, `FSUB` and `FMOVE.D` a second still run by the
interpreter during the first passes, each now ending its block on its own where the chaining used to run a run of
them in one call: the likely cost of the first passes and of FFT and Matrix slipping 5 to 7 %. Immediate operands,
the one mode still declined, are translated since; `jit: declined` in a trace build names what is left.

**Then with immediates translated** (kernel of 10:47, one run, trace build): FFT 4.64, Matrix 5.87, FPU K'Whet 8.1 on
its first pass and 10.7 after, Math 377, the benchmark section's K'Whet 85 then 97. Not one FPU instruction reached
the interpreter after the boot (no `okapia-fpu` line at all), and `jit: declined` named only `CPUSHA`, `FSAVE`,
`FRESTORE` and Basilisk's own `FE05` trap. What is left of the first pass's deficit is not the FPU's.

- FFT and Matrix, which the softfloat core had made slower than binary128, are now twice what they were before T1;
  K'Whet, heavy in transcendentals, gains least, as the M4 profile said it would.
- 6.26 against 9.21 for interpreted Basilisk II on the M4 (MPFR) and 27.74 for the iMac G3, whose Speedometer runs
  PowerPC code on a hardware double FPU.

### OkapiaBench's FPU tests on the MacBook Pro M4 (2026-11-16)

Version 1, then called MacBench: ticks, and names of that version.

Desktop Basilisk II built from the translator's clone, System 7.5.5, 8-bit 640×480, median of three runs, in ticks
(lower is better):

| Test | MPFR, translator | softfloat, interpreter | softfloat, translator (before) | softfloat, translator (T1–T3) |
|---|---:|---:|---:|---:|
| `fpu_fft` | 177 | 45 | 43 | 24 |
| `fpu_whet` | 192 | 48 | 48 | 25 |
| `fpu_matrix` | 134 | 39 | 38 | 19 |
| `fpu_trig` | 105 | 22 | 21 | 17 |
| `fpu_move` | 164 | 34 | 35 | 21 |
| **total** | **772** | **188** | **185** | **106** |

- **softfloat is 4.2 times as fast as MPFR**, upstream's FPU on Apple silicon, with the same results on everything but
  the transcendentals (MPFR rounds them correctly, the 68040's FPSP does not).
- **Before T1, the translator gave the FPU nothing** (185 against 188 interpreted): every FPU instruction left the block.
  With it calling the FPU core from inside the block (T1), translating `FBcc`, `FDBcc` and `FScc` (T2) and direct paths
  for `FADD`, `FSUB`, `FMUL`, `FMOVE` and `FMOVE.D` out (T3), 1.75 times as fast; checks identical to the interpreter's
  on all twenty-five tests. Profiled after: the arithmetic itself is most of what is left, the call into the core about
  a tenth.
- **The C tests do not see what the Pi's trace saw.** The translator from before `FMOVEM` and immediates were
  translated runs `fpu_fft` to `fpu_move` within 4 % of the one after, but `fpu_calls` 1.53 times and `fpu_forms` 1.15
  times slower (75 and 55 ticks against 49 and 48): those two exist for that. Baseline in
  `build/native/baseline-forms.json` (not kept in the repository).
- **Okapia's own kernel computes the same numbers**: built with GCC, under QEMU's AArch64 with `jit true` and the
  translator's FPU, its five `fpu_*` checks are the M4's to the bit (and so are the `cpu_*` ones). Its times under
  QEMU mean nothing.

### Raspberry Pi 4, the night of 2026-11-15

Run by the owner: `jit true`, System 7.6.1, Mac at 1280×720 in thousands of colours (16 bits), a kernel built
after the softfloat FPU and the boot-menu commits (`54dfad4`, `519d55d`; the exact revision was not noted, nor
`frameskip` or the clock). One run of each. The result files and screenshots stayed with the owner.

**OkapiaBench**, `qdaccel` off then on: 152.0 s → 132.2 s for the twenty tests, the same checks in both files.
The eight computing tests do not move; the gain is copies (`qd_copybits` 4.8×), scrolling (3.2×) and regions
(−31 %), the tests whose transfers are whole windows. The table and its reading are on the `wip-quickdraw` branch,
with the hooks ([Decisions](../project/decisions.md#quickdraw-acceleration-set-aside)).

**Speedometer 3**, top lines read off three screenshots (several lower lines lose their first digit to the
column width and are not copied here):

| | CPU | Graf | Disk | Math | FPU Ave. | Color Ave. |
|---|---:|---:|---:|---:|---:|---:|
| Interpreter, `qdaccel` off | 101.76 | 66.62 | 26.33 | 662.06 | 27.83 | 28.51 |
| Interpreter, `qdaccel` on | 108.12 | 63.44 | 24.69 | 661.65 | 27.24 | 28.20 |
| Translator, `qdaccel` off | 576.67 | 285.50 | 27.84 | 595.97 | 40.66 | 131.86 |

- **Speedometer does not see the hooks**: Graf and the colour average are within the 6 % by which CPU, which
  they do not touch, differs between the first two runs. Its drawing tests are small objects; OkapiaBench's are
  whole windows.
- **Translator**: 5.3× on CPU, 4.5× on Graf, 4.7× on the colour average. `Int. Matrix` reads 0.00 in that
  run, which is not a score, and Math is 10 % lower than with the interpreter: neither is explained.

**Speedometer 4.0.2**, translator (whether `qdaccel` was on was not noted), against the run of the afternoon
above:

| | CPU | Graf | Disk | Math | FPU Ave. | B&W | 2 Bit | 4 Bit | 8 Bit | 16 Bit | Color Ave. |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Afternoon, `d7772c0` | 35.01 | 28.08 | 3.53 | 177.67 | 3.81 | 23.18 | 24.07 | 29.16 | 34.51 | 58.81 | 33.94 |
| Night | 34.53 | 27.14 | 2.31 | 241.45 | 3.79 | 22.84 | 18.02 | 18.15 | 18.91 | 25.92 | 20.77 |

- **Math is up by a third** (K'Whet 36.09 → 44.97), with the 68881 now in softfloat.
- **The colour tests from 2 bits up are 25 to 56 % lower, and Disk a third lower.** One run each, different
  kernels, a state of `qdaccel` that was not written down: nothing can be attributed yet. It is the first
  thing to reproduce, twice on one kernel (without the hooks since they left for `wip-quickdraw`).

### OkapiaBench 2 on the MacBook Pro M4, both engines (2026-11-27)

The first runs of version 2, in desktop Okapia (`build/desktop/okapia --headless`, the binary of 2026-11-26), one run
each, on clones of the QEMU card's French Systems, 8 bits at the start. The 68k engine with the translator (`jit
true`) unless "interpreted" (`jit false`); the PowerPC engine as desktop SheepShaver runs it, interpreted. "68k code on 8.6" is the 68k-only build on
Mac OS 8.6: a 68k application under Mac OS's own emulator, itself emulated.

| | 68k, 7.1 | 68k, 7.6.1 | 68k, 7.6.1, interpreted | PowerPC, 7.6.1 | PowerPC, 8.6 | 68k code on 8.6 |
|---|---:|---:|---:|---:|---:|---:|
| Tests run | 101 | 101 | 101 | 95 | 95 | 91 (no FPU) |
| Measured, s | 49 | 50 | 202 | 269 | 414 | 954 |
| Wall, s | 72 | 76 | 230 | 291 | 443 | 1000 |
| CoreMark, iterations/s | 15,766 | 16,174 | 1,483 | 1,465 | 1,461 | 147 |
| Embench-IoT speed | 9,127 | 9,032 | 585 | 744 | 758 | 54 |
| `cpu_` (but CoreMark), s | 2.5 | 2.5 | 26.7 | 22.2 | 21.7 | 263 |
| `qd_` at 8 bits, s | 1.8 | 1.9 | 20.8 | 43.0 | 83.2 | 88.8 |

**Checks.** On all six: every `cpu_` test (`cpu_codegen` too: its generated code computes the same sums),
CoreMark validated, the 19 Embench programs verified, the integer `app_` tests, every `tb_` test but `tb_textwidth`
(another System's fonts) and `tb_events`. `fp_`, `app_raytrace` and `app_jpeg_enc` differ between the 68k and the
PowerPC and agree between the two PowerPC runs. The interpreter and the translator agree on every check, the 68881's
bits included. QuickDraw at 8 bits, against 68k 7.6.1: 7.1 differs in nothing; PowerPC 7.6.1 in `qd_lines`,
`qd_text` and `cqd_pixpat` (the ROM's QuickDraw); 8.6 in four more. `cqd_convert` is left out: its check, in these
runs, changed from one call to the next (fixed since, [Pitfalls](#pitfalls)). At 1 bit every System draws its own; at 16 and 32 bits the PowerPC's rectangles and text differ. The
68k code on 8.6 draws 1 bit as the PowerPC on 8.6 does, not as the 68k on 7.6: the System, not the processor.

**Readings.**
- **The translator against the interpreter**, same System: CoreMark 10.9×, Embench 15.4×, and the median test of
  each family 14× (`cpu_`), 12× (`qd_`), 11× (`cqd_`), 10× (`tb_`, `app_`), but 1.7× (`fp_`) and 1.8× (`fpu_`):
  floating point stays in the softfloat core. `cpu_codegen` is the one test the translator loses, 179 ms against
  39 ms: code rewritten and flushed is translated again each time, what the test exists to show.
- **The interpreted 68k and the interpreted PowerPC are even** on CoreMark (1,483 and 1,465); Embench favours the
  PowerPC (744 against 585), its drawing and Toolbox tests the 68k (QuickDraw 20.8 s against 43.0 s).
- **The translated 68k engine is ten times the interpreted PowerPC one on this host**: CoreMark 16,174 against
  1,465, Embench 9,032 against 744. The System matters little to the processor (7.1 and 7.6 within 3 %, PowerPC
  7.6.1 and 8.6 within 2 %).
- **The double emulation costs ten times more**: 147 CoreMark iterations a second for the 68k code on 8.6. Mac OS's
  68k emulator is a 68LC040: no FPU, so the `fp_` and `fpu_` tests are skipped there.
- **Mac OS 8.6 draws text twenty times slower** than 7.6.1 on the same engine: `qd_text` 41 s against 2.1 s, at
  every depth of the sweep (190 s of the 414). Font smoothing was left as the System set it.
- **The PowerPC Toolbox is slow where it is still 68k**: `tb_traps` 7.7 s and `tb_packbits` 8.9 s against 0.2 s
  translated; `cqd_mask` 24.6 s on 7.6.1.
- **SheepShaver's ticks fall behind its microseconds** by 3 to 7 % on the PowerPC runs (`run.py`'s clock lines), and
  by a third under the double emulation (`tb_traps` 25.7 s by Microseconds, 16.4 s by ticks).
- **The work is fixed, so the slow paths are long**: sized for about 200 ms on the translated 68k, a test costs
  seconds on the interpreted PowerPC and tens of seconds under the double emulation. A Pi's interpreter or a period
  machine will take an hour or more.

### OkapiaBench 2, the PowerPC engine interpreted, on the M3 (2026-11-28)

The reference for the PowerPC translator ([plan](../notes/research/jit-ppc.md#decisions-of-2026-11-28)): desktop
Okapia headless on an Apple M3 at rest, `run.py okapia --engine powerpc --shutdown`, the Power Macintosh 9500 ROM,
interpreter with `patches/macemu/0016`–`0026`. OkapiaBench built here with Retro68 (GCC 16.1) and `-DSHUTDOWN`,
sha256 `0e655fad20fb455b2e5a8ce51770ac8b05b90de99a632d6399e97df2b3f0a16f`; result files and JSON kept locally in
`build/okapiabench/reference-m3-2026-11-28/`.

| System | Screen | Tests | Time of tests | Wall | Header |
|---|---|---|---|---|---|
| 7.6.1 | 640×480×8 | 96 | 279.4 s | 289.7 s, Shut Down | `cput 0000010c`, `ppcf none` |
| 8.6 (French) | 1280×800×8 | 96 | 458.7 s | 479.1 s, Shut Down | `cput 0000010c`, `ppcf none` |

Against the M4 of 2026-11-27 (269 s and 414 s) these are another host and another OkapiaBench build; they are compared
with nothing but runs on this M3 with this binary. The checks of the first full run of the fixed interpreter (the
M4's binary, `63dec63c…`) equal those of the run before the fixes, all 96.

### OkapiaBench 2 on the PowerPC Systems 8.1 to 9.2.2, the M3 (2026-12-06)

Does the System change the PowerPC engine's speed? Desktop Okapia of branch `system9` headless on the Apple M3, the
translator on (`jitppc true`), 256 MB, 1280×800 at 16 bits (9.2.2 restores 32 from its PRAM), each System on the ROM
file it starts on; 8.1 to 8.6 on SheepShaver's route, 9.0 to 9.2.2 on the NanoKernel 2 route. Freshly installed retail
disks (8.1: the workspace's volume), each warmed by one run that ended in Shut Down, so that no run starts with Disk
First Aid. OkapiaBench built with `-DSHUTDOWN` (sha256 `ed5ceac2…`), three runs per System, each on a fresh clone;
time of each test as the mean of three, each family as the geometric mean of its tests' ratios to 8.6 (above 1 is
slower). Median spread between runs 1.5 to 2.5 %.

| Family | 8.1 | 8.5 | 8.6 | 9.0 | 9.1 | 9.2.2 |
|---|---:|---:|---:|---:|---:|---:|
| Processor (`cpu_`) | 1.07 | 1.02 | 1.00 | 1.03 | 1.01 | 1.01 |
| Toolbox (`tb_`) | 1.32 | 0.90 | 1.00 | 0.97 | 1.36 | 1.47 |
| QuickDraw (`qd_`) | 1.41 | 0.83 | 1.00 | 1.09 | 1.15 | 1.55 |
| Color QuickDraw (`cqd_`) | 1.91 | 1.07 | 1.00 | 0.98 | 1.12 | 1.05 |
| Double (`fp_`) | 1.01 | 1.06 | 1.00 | 1.04 | 1.04 | 1.02 |
| Real work (`app_`) | 1.00 | 1.03 | 1.00 | 1.02 | 1.04 | 1.01 |
| Embench | 1.01 | 0.99 | 1.00 | 1.00 | 0.98 | 1.01 |
| CoreMark, iterations/s | 19,117 | 19,316 | 19,258 | 19,173 | 19,579 | 19,305 |

**Readings.**
- **The processor does not care which System runs**: the processor, double, real-work and Embench families within
  7 % of 8.6, CoreMark within 2 %. What moves is the System's own code.
- **Text is the big difference**: `qd_text` takes 0.37 s on 8.1, 0.64 s on 8.5, 3.8 s on 8.6, 7.6 s on 9.0, 6.0 s on
  9.1, 6.8 s on 9.2.2. Font smoothing (Appearance) is the likely cause, not checked.
- **9.1 and 9.2.2 pay in the Toolbox**: `tb_traps` 2.1 s against 0.7 s on 8.x, `tb_memory` 0.48 s against 0.16 s.
- **8.1 is the slowest drawer** (Color QuickDraw 1.91), 8.5 the fastest (QuickDraw 0.83).

**The FPU checks were wrong on 9.0 to 9.2.2**, and only there: `fp_matrix`, `fp_whet`, `fp_fft` and `app_raytrace`
gave a different check from one run to the next, interpreted or translated, while 8.1 to 8.6 gave the same ones.
The NanoKernel 2 route never raised FP-unavailable, on which the kernel's lazy FPU switch depends ([PowerPC
engine](../topics/engine-powerpc.md#pitfalls)). With the fix (patch 0034 then, 0049 now), one run each of 8.6, 9.0, 9.1 and 9.2.2: all
47 checks of the `cpu_`, `fp_`, `emb_` and `app_` tests equal 8.6's, and every family is within 8 % of the times
above, most within 3 % (they stand).

### OkapiaBench 2 on the 68k Systems 6.0.8 to 8.1, the M3 (2026-12-07)

Does the System change the 68k engine's speed? Desktop Okapia of `system6` merged into `main` (`d8ed366`), headless
on the Apple M3, `--engine 68k`, 640×480 (8.1 at 32 bits, the others at 16, the Mac II at 8). 6.0.8 starts itself in
24-bit mode (8 MB) through `bbHelloName`, the others in 32-bit (256 MB) from Startup Items. OkapiaBench 68k built
with `-DSHUTDOWN` (sha256 `da2e2059…`), two runs per configuration, two configurations at a time, every run ended
in Shut Down (code 3). Each test the mean of two runs, each family the geometric mean of its tests' ratios to 7.5.5
interpreted (above 1 is slower); Embench as time per unit of its self-calibrated work (`gsf`). Median spread
between runs 1.1 to 2.9 %.

| Family | 6.0.8 Quadra | 6.0.8 Mac II, before the fixes below | 7.0.1 | 7.5.5 | 8.1 | 7.0.1 jit | 7.5.5 jit | 8.1 jit |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Processor (`cpu_`) | 1.00 | 1.18 | 0.98 | 1.00 | 0.98 | 0.15 | 0.14 | 0.13 |
| Toolbox (`tb_`) | 0.39 | 0.57 | 0.77 | 1.00 | 1.05 | 0.14 | 0.18 | 0.17 |
| QuickDraw (`qd_`) | 0.90 | 0.67 | 0.92 | 1.00 | 1.35 | 0.10 | 0.11 | 0.12 |
| Color QuickDraw (`cqd_`) | 1.06 | 0.93 | 1.00 | 1.00 | 0.59 | 0.11 | 0.10 | 0.05 |
| Double (`fp_`) | 0.99 | — | 1.02 | 1.00 | 0.98 | 0.38 | 0.39 | 0.40 |
| 68881 (`fpu_`) | 1.01 | — | 0.96 | 1.00 | 0.99 | 0.56 | 0.56 | 0.55 |
| Real work (`app_`) | 1.04 | 1.10 | 0.97 | 1.00 | 0.94 | 0.12 | 0.13 | 0.12 |
| Embench | 0.99 | 1.15 | 0.98 | 1.00 | 0.99 | 0.07 | 0.07 | 0.07 |
| CoreMark, iterations/s | 1,329–1,361 | 1,195–1,202 | 1,332–1,366 | 1,318–1,331 | 1,337–1,363 | 15,422–15,501 | 15,456–15,819 | 15,338–15,578 |

**Readings.**
- **On the Quadra ROM the processor does not care which System runs**, interpreted or translated: the processor,
  floating-point, real-work and Embench families within 4 % of 7.5.5 from 6.0.8 to 8.1, CoreMark within 3 %; every
  check of the `cpu_`, `fp_`, `fpu_`, `emb_` and `app_` tests equal, but `app_qt_jpeg` (7.0.1's QuickTime is another
  version). 24-bit mode costs nothing measurable.
- **What moves is the System's own code**: the Toolbox costs 0.39 on 6.0.8, 1.05 on 8.1; QuickDraw and Color
  QuickDraw depend on the depth as much as on the System (8.1 ran at 32 bits).
- **The Mac II ROM was 10 to 18 % slower on pure computation**, and the guest saw no FPU there: Gestalt said `cpu 3`
  and `fpu 0`, so `fp_` and `fpu_` skipped (`no-fpu`). The guest code being the same as on the Quadra ROM, the cost
  was the emulator's: the Apple Sound Chip's bus test (`patches/macemu/0043`), a call out of line on every guest load
  and store. With an inline address test first, and the 68020 and 68881 a Mac II had (`0039`; the 68040's `FSAVE`
  frame is no FPU to Gestalt, [Mac II ROM](../notes/research/macii-rom.md#the-mac-ii-rom)), two runs each against the
  Quadra ROM on the same 6.0.8, same build: processor 1.00, Embench 1.01, `fp_` 0.99, `fpu_` 1.02, real work 0.99,
  CoreMark 1,334–1,344 against 1,329–1,344 iterations a second. Every check equal but `fpu_forms`: a 68881 refuses
  the 68040's single- and double-rounding forms (`FSADD`, `FDMUL`…), as the real one did. The Toolbox (1.26) and
  QuickDraw (0.62) differ by ROM and depth (8 bits against 16).
- The depth sweep skips on the Mac II ROM (`no-setdepth`: no `PaletteDispatch`, although 32-Bit QuickDraw is in the
  System Folder and Gestalt says QuickDraw 2.2), not looked into.

### OkapiaBench on the PowerPC accessor, before and after `0075`, the M3 (2026-12-13)

Speedometer found the interpreter's slow memory accessor ([above](#speedometer-4-against-period-machines-macbook-pro-m4-and-pi-4-2026-12-13-and-14));
OkapiaBench had not. Checked with it: the processor tests only (`-DFAMILY=cpu_ -DSHUTDOWN`, sha256 `a9fa7619…`), on
the 7.6.1 volume of the [2026-11-28 reference](#okapiabench-2-the-powerpc-engine-interpreted-on-the-m3-2026-11-28)
(`systems/prepared/sys761.img`, the Power Macintosh 9500 ROM), Apple M3 at rest. Desktop Okapia at `a485eab` and
the same with `0075`, 256 MB; SheepShaver upstream at the submodule's commit (`build-upstream-sheepshaver.sh`), 128 MB,
through `run.py`'s Basilisk II mode ([Pitfalls](#pitfalls) for its shim). Medians of 3 runs, milliseconds, bigger is
slower; every check equals the 2026-11-28 reference's, so the work is the same. Files and JSON in
`build/okapiabench/accessor-m3-2026-12-13/`.

| Test | 2026-11-28 | `a485eab` | with `0075` | upstream | `a485eab` / upstream | `0075` / upstream |
|---|---:|---:|---:|---:|---:|---:|
| `cpu_sieve` | 1,558 | 2,151 | 1,649 | 1,542 | 1.39 | 1.07 |
| `cpu_sort` | 1,254 | 1,683 | 1,282 | 1,216 | 1.38 | 1.05 |
| `cpu_copy` | 1,243 | 2,503 | 1,361 | 1,253 | 2.00 | 1.09 |
| `cpu_crc` | 965 | 1,492 | 925 | 811 | 1.84 | 1.14 |
| `cpu_unpack` | 1,889 | 2,991 | 1,942 | 1,741 | 1.72 | 1.12 |
| `cpu_calls` | 3,748 | 6,128 | 3,976 | 3,472 | 1.76 | 1.15 |
| `cpu_muldiv` | 756 | 783 | 762 | 754 | 1.04 | 1.01 |
| `cpu_recurse` | 3,153 | 4,661 | 3,199 | 2,993 | 1.56 | 1.07 |
| `cpu_interp` | 5,050 | 7,564 | 4,785 | 4,766 | 1.59 | 1.00 |
| `cpu_chase_16k` | 244 | 364 | 220 | 263 | 1.39 | 0.84 |
| `cpu_chase_256k` | 318 | 370 | 323 | 305 | 1.21 | 1.06 |
| `cpu_chase_4m` | 496 | 510 | 492 | 473 | 1.08 | 1.04 |
| `cpu_stream` | 3,163 | 6,317 | 3,128 | 3,149 | 2.01 | 0.99 |
| `cpu_codegen` | 63 | 108 | 88 | 50 | 2.16 | 1.77 |
| `cpu_coremark` | 21,940 | 29,042 | 22,094 | 21,182 | 1.37 | 1.04 |
| **All, s** | 45.8 | 66.7 | 46.2 | 44.0 | **1.53** | **1.08** |
| CoreMark, iterations/s | — | 1,067 | 1,409 | 1,461 | | |

The last row's ratios are geometric means over the 15 tests. With the translator (`jitppc true`, same builds, 3 runs
each) `0075` changes nothing that counts: 22.64 s against 22.55 s, CoreMark 20,321 against 20,204, geometric mean
1.036. Only `cpu_codegen` (×1.15: rewritten code runs in the interpreter until it is translated again) and the two
big chases (×1.10 to 1.15, within their spread) move. Translated loads and stores are inline behind the translator's
own windows; `mem_cold_offset` and the forms left to the interpreter's handlers are the only ones that reach
`vm_do_get_real_address`.

**Readings.**
- **OkapiaBench sees it as clearly as Speedometer**: ×1.41 on the processor tests between the two builds (Speedometer's
  `CPU`, ×1.63 on 8.6). It goes where the guest loads and stores: `cpu_copy` and `cpu_stream` ×2.0, the calls and
  recursion ×1.5 to 1.8, and `cpu_muldiv`, which works in registers, ×1.04. `cpu_chase_4m`, whose time is the host's
  cache misses, moves little.
- **`0075` brings the interpreter back to 2026-11-28**: 46.2 s against 45.8 s, each test within 10 % but `cpu_codegen`
  (a 60 to 110 ms test). It went out of line with `0049` (2026-12-07, the NanoKernel 2 route): compiled at `0048`, the
  handlers' object makes no call to `vm_do_get_real_address`; at `0049`, 82.
- **Why it was not seen.** No interpreted PowerPC run of OkapiaBench is kept between `0049` and this one. That week's
  many runs, the translator experiments on the M4 and the Pi (2026-12-11 to 13), were translated, each against a
  base of the same week; the accessor does not touch the translator (×1.04 above), and a base carries the same
  slowdown as its experiment. And no OkapiaBench table had an upstream SheepShaver row: the PowerPC ones compare
  Okapia with Okapia (engines, Systems, interpreter against translator). The tests were not the gap; the runs were.
- **Left against upstream**: 8 % in the geometric mean, most in `cpu_calls`, `cpu_crc` and `cpu_unpack` (×1.12 to 1.15)
  and `cpu_codegen`. Not profiled.

What would have caught it, each costing about a minute and a half on the M3:

- **An interpreted `cpu_` run against the kept reference** after any change to `vm.hpp` or the PowerPC core:
  `run.py okapia --compare` the JSON above, the translator off.
- **An upstream SheepShaver row** in the same run, on the same volume and binary: the one comparison whose answer
  does not move with Okapia.
- **The count of calls**: `objdump -dr` of `cpu_ppc-execute.o`, no `BRANCH26` to `vm_do_get_real_address` (the
  `_routed` cold path is expected), as the [PowerPC engine](../topics/engine-powerpc.md#pitfalls) asks.

The 68k engine had the same accident and OkapiaBench found it there (`0043`, [the 68k Systems](#okapiabench-2-on-the-68k-systems-608-to-81-the-m3-2026-12-07)):
a run on the slowed engine sat beside one that was not.

## Status

- [x] First QEMU baseline (2026-08-27)
- [x] First Pi 4 runs, both engines (2026-09-12)
- [x] rev2 after seven changes: 68k Quadra-class with margin (2026-09-13)
- [x] First Speedometer runs with the 68k translator on a Pi 4 (2026-11-15)
- [x] OkapiaBench on a Pi 4 with the QuickDraw hooks off and on: 152.0 s → 132.2 s (2026-11-15)
- [x] Speedometer's FPU tests on a Pi 4 with the FPU translated: average 3.81 → 6.26 (2026-11-16)
- [ ] Speedometer 4's colour tests fell by 25 to 56 % between two kernels of 2026-11-15: reproduce on one
      kernel before reading anything into it
- [ ] `Int. Matrix` at 0.00 in Speedometer 3 under the translator
- [ ] Five runs per configuration with revision, frequency, temperature, System, mode and preferences recorded
- [ ] Measure the seven changes separately, or by family (frequency, libraries, CPU loop, video, I/O)
- [ ] Reproduce SheepShaver's `Disk` regression (4.72 → 3.08) noting cluster size, fragmentation and file position
      before changing the I/O path
- [ ] Profile PowerPC gaps: `Dhry`, `Towers`, `FPU FFT`, `FPU Matrix`, `Graf` — opcode rate, PMU counters, composite
      time
- [x] OkapiaBench's FPU tests, and native builds compared automatically on the Mac (2026-11-16)
- [ ] OkapiaBench's FPU tests on the Pi 4, interpreter and translator
- [ ] Real workloads: StuffIt decompression, file copies, Finder, Doom, OkapiaBench
- [x] A native SheepShaver run on the M4 for a homogeneous PowerPC comparison: upstream, in the Speedometer
  comparison (2026-12-13)
- [x] Speedometer 4 unattended (`tools/speedorun`) on four Systems, Okapia against Basilisk II, SheepShaver and Blue
  and the period machines, on the M4 (2026-12-13)
- [x] The same on a Pi 4 for the 68k engine (2026-12-13)
- [x] The PowerPC engine on a Pi 4, after a kernel linked against stale libraries read ROMs over 1 MB as 0 bytes
  (2026-12-14)
- [ ] The Pi 4's `Disk` lower with fast seek in effect (3.45 against 3.78 on 7.5.5)
- [x] What 9.2.2 runs between Speedometer's tests: the driver's own wait for 30 quiet seconds; `speedorun hook`
  ends each step on Speedometer's dialogs instead (2026-12-14)
- [x] Okapia's PowerPC interpreter behind SheepShaver upstream's on 8.6 (`CPU` 21.4 against 36.9): the accessor out
      of line since `0049`, `0075` (2026-12-13), checked with Speedometer and OkapiaBench
- [ ] An interpreted `cpu_` run and an upstream SheepShaver row after every change to `vm.hpp` or the PowerPC core
      ([why](#okapiabench-on-the-powerpc-accessor-before-and-after-0075-the-m3-2026-12-13))
- [ ] The 8 % left between Okapia's interpreter and upstream's on OkapiaBench's `cpu_` (`cpu_calls`, `cpu_crc`,
      `cpu_unpack`)
- [ ] Period references also worth recording: Norton System Info, Ziff-Davis MacBench
- [x] OkapiaBench 2: renamed, PowerPC and fat application, CoreMark, Embench-IoT, real work, Color QuickDraw and the
      depth sweep, result files dated and written test by test, recap on screen, `run.py report` and scores (2026-11-27)
- [x] `run.py okapia`: the PowerPC engine of desktop Okapia, `-DFAMILY`, `-DSHUTDOWN` (exit code 3 required),
      `MISSING`, files without `END` refused, `--compare` on checks, the binary's sha256 per column (2026-11-28)
- [ ] OkapiaBench 2 on a Pi 4, both engines, interpreter and translator
- [ ] A period machine's run kept as the reference (`run.py --reference`, `--emit-header`)
- [ ] OkapiaBench on Okapia's releases, so that a user need not build it

## Pitfalls

- **Changes applied together cannot be attributed.**
- **Speedometer 4 cannot time a modern host.** Its tests are fixed amounts of work timed by a clock whose floor is a
  millisecond: under a translator on the M4 most of them last 1 to 3 ms, `KWhetstones` and `Dhrystones` overflow at
  2147483.647 a second, and the ratings are floors, not measurements (the *shortest* column of the tables says when).
  `Disk` reads 4.9 under Okapia's interpreter and translator alike, so it does not follow the processor, and the
  Performance Rating, which weighs it in, barely moves: 17 interpreted, 23 translated, for ×7.6 in `CPU` (7.5.5, M4). Compare
  interpreters with interpreters, and keep OkapiaBench for anything finer.
- **A card's System runs its own scheduled tasks.** From Mac OS 8.5, Find by Content indexes at set times
  (`FBC Indexing Scheduler`) and, on 9.x, Software Update checks weekly (`Software Update Scheduler`; the 9.2.2
  card's preferences hold a Sunday 23:17 date, and runs started at Sunday 23:00 never met the check, at 23:30 always). One that starts with the run takes the processor whenever Speedometer yields: at the
  dialog after the tests the driver never saw its 30 idle seconds and waited there for good (9.2.2 at Sunday 23:30
  guest time, on the M4 as on the Pi, with and without `0075`), and on the Pi's interpreter an 8.6 run spent 33
  minutes between and after the tests while FBC indexed. The ratings were not touched: the timed loops do not yield.
  `speedorun hook` takes the guess away (the same 9.2.2 card at Sunday 23:30 finishes with it); the cards have both schedulers in `Extensions (Disabled)` (Extensions Manager leaves them there), `bench.sh` starts
  Okapia's clock at `DATETIME`, a Wednesday noon, and the Pi's clock, which starts from the kernel's build time or
  the card's latest date, needs the first. The tests phase the driver logged without the hook (74 to 216 s for
  9.2.2 interpreted on the M4, 575 s on the Pi, once 49 minutes for 8.6 on the Pi) was mostly its own wait for 30
  quiet seconds, which any background activity postpones: with the hook the same phase lasts 45 and 46 s (9.2.2
  interpreted, M4, two runs).
- **A trap patched by an application acts only in that application.** The Process Manager swaps the patches an
  application installs with the rest of its context: `speedorun` patching the Dialog Manager itself saw none of
  Speedometer's dialogs, not one event in a whole run. A patch every application goes through is installed before
  the Process Manager starts, by an INIT; the INIT publishes its block with `NewGestalt`. And `ModalDialog` under
  Standard File is called hundreds of times a second (a filter that returns at every null event): the hook writes it
  once per window, or the ring of 32 overflows between two of the driver's `WaitNextEvent`.
- **`_PPostEvent` (A12F) takes the event code in A0 and the message in D0**, the other way round from what its
  Pascal parameters suggest. With them swapped the call succeeds and queues an event of type `0x351B` that no
  application reads: speedorun's keys were ignored for hours while the queue looked healthy.
- **Upstream Basilisk II and SheepShaver need a display on macOS.** They ask SDL for a Metal window whenever a Metal
  device exists, and SDL's dummy driver (the only one an ssh session has) refuses it: the emulator stops after
  "Reading ROM file..." with exit code 0 and no message. `tools/speedorun/nometal.c`, loaded with
  `DYLD_INSERT_LIBRARIES`, hides the Metal device; `sdlrender software` in the prefs does the rest.
  `run.py` cannot pass it: `/usr/bin/python3` is protected (SIP), so macOS drops `DYLD_*` from it and from what it
  starts, and the run ends the same silent way. Give `run.py` a script as the binary that sets
  `DYLD_INSERT_LIBRARIES` itself and `exec`s the emulator.
- **OkapiaBench 1 and 2 do not compare**: other tests, other work, ticks against microseconds. `run.py` refuses a
  version 1 file.
- **QuickDraw checks compare only with the same System and ROM**: the Quadra ROM's QuickDraw and a Power Mac's
  native one may differ by a pixel, and Mac OS 8.5's font smoothing changes text (turn it off in Appearance).
- **The checks read the screen, so a window over the bench's is in them.** On a Pi 4 with no monitor, the first run
  had a 320×240 Mac screen; Mac OS moved the Control Strip into it and saved the position on the volume, and every
  later run at 1280×800 had the strip a third of the way down, over the bench's window: all 42 QuickDraw checks
  differed from the M4's, and from one Pi run to the next, and looked like a translator fault on the Pi. With the
  strip folded at the bottom the Pi matched the M4 on all 116 lines (2026-12-10). OkapiaBench now hides the Control
  Strip for the run and shows it again at the end (`stripHide()`, trap `AAF2` inline on the 68k, through Mixed Mode
  on the PowerPC so that a System with no strip still starts it). A volume run at one screen size carries traces
  into runs at another: bench from a copy of a reference volume.
- **On Mac OS 9.2.2, `tb_events` times other processes as well.** Its `WaitNextEvent` calls are the first time
  the bench gives the processor away, and the background processes started at boot take it. Traced on a Pi 4
  (`OKAPIA_PROFILE_IO`, `tb_traps` then `tb_events`, two runs, identical, 2026-12-13): 308 reads, 18.3 MB, 1.4 s of
  card time. 17.4 MB of that was read while `ATI Video Accelerator` was the current process, from its extensions
  (`ATI Radeon 3D Accelerator` 6.3 MB, `ATI Rage 128 3D Accelerator` 6.2 MB, `ATI Resource Manager` 2.8 MB, `QuickDraw™
  3D RAVE` 1.4 MB), for a card the emulated Mac does not have. The Control Strip read its modules (140 reads,
  0.26 MB), and 59 of the ranges were read more than once. The test takes 4.2 s on 9.2.2 and 1.0 s on 8.6 on the
  same Pi. Compare `tb_events` only between runs of the same volume. This is the bench in `Startup Items`, run
  as the harness runs it, while the processes started with it are still starting; opened by hand later, it finds
  them done. The bench does not wait for them: the System announces no end of startup (its Process Manager launches
  the background applications, then the Finder, and posts `aeStartup` to the Finder alone), and a wait made for
  the harness would change a run by hand for nothing. Every round is a cold boot and every test runs once in it
  (`run()`, `bench.c`), so a test's time includes its translation and its first reads.
- **A hand-made PowerPC transition vector needs a barrier.** `cpu_codegen` calls its generated code through a
  `{ code, toc }` descriptor of its own; GCC did not see that the indirect call reads it and dropped the store of
  the code address, so the call jumped anywhere and SheepShaver logged 79 million illegal instructions (4 GB) before
  it was stopped. The descriptor is static and a memory barrier precedes the call.
- **The result file is written test by test**: a test that never returns leaves the lines before it, which is how
  the one above was found.
- **`-DONLY=name` and `-DFAMILY=prefix`, without quotes**: CMake's flags lose them; the name is turned into a string
  in `bench.h`.
- **QuickDraw's dither carries its error from one call to the next**: `cqd_convert`'s copies with `ditherCopy` drew
  differently at every repetition (three checks in three passes), the same sequence with the translator and the
  interpreter. It looked like a translator fault between two runs and was not. The dithered copies are still timed;
  the check is taken after one plain copy of each picture.
- **System 7.1 has a `Microseconds` trap that does not count**: it answers, always the same. Every time read 0 and
  CoreMark, which calibrates itself on that clock, never reached its second and ran for ever. The clock is now tried
  across a tick at start; when it does not move, the times are ticks (`# clock ticks`).
- **Shut Down follows `END` within half a second**: `run.py okapia --shutdown` first read the process's exit before the
  file and refused a good run ("exited with code 3 before END"); the file is now read once more after the exit.
- **Two runs set to 0:60 and 0:480 once differed by exactly 8×** under QEMU; the guest clock was not at fault (Mac Ticks
  30,894 for ~30,600 expected at 519 s). Reproduce before investigating.
- **Two Systems run side by side bias each other**: runs that put 7.6.1 and 8.6 in
  parallel showed 8.6 5 % slower with a change that 8.6, measured alone in the same order, ran 2 % faster (CoreMark
  +16 % either way). The shorter 8.6 runs drift against the longer 7.6.1 ones, so A and B do not meet the same
  neighbour. A small difference is measured one System at a time, in A-B-B-A order. On a desktop that also runs
  endpoint security, two runs of one binary differ by up to 30 % per test; the best of four per test is steadier
  than the median, provided both sides have as many runs (2026-11-29).
- **Never tune headless and trust it windowed**: a QEMU window changes frame buffer costs by an order of magnitude
  ([Display](../topics/display.md)).

## Development notes

- **2026-08-27** — First QEMU baseline, `raspi3b` on the M4, 640×480 8-bit shown at 1280×960: composite 236 µs headless
  and 452 µs windowed, 55 and 50 frames/s, guest 20,162 and 23,584 k opcodes/s. Speedometer against the Quadra 650
  record: CPU 44.24 (1.32), Graf 34.92 (1.31), Disk 9.61 (1.93), Math 473.19 (19.17), FPU 9.03 (1.01), Color 47.24
  (1.08). These do not match the later QEMU captures (CPU 2.33 to 5.14) and sit beside the native M4 run; they are
  kept for the record and not used.
- **2026-09-12** — Pi 4 far below expectations: CPU 2.25. Led to the bottleneck study and its counter-review.
- **2026-09-13** — rev2.
- **2026-11-28** — `run.py okapia` on the MacBook Pro M4, `-DFAMILY=cpu_ -DSHUTDOWN`, 7.6.1 and the Power Macintosh
  9500 ROM, two configurations (`perfreport false`/`true`): 15 tests each, every check equal, both runs ended by
  Shut Down (code 3, `Shut down cleanly, disk closed`), about 50 s a run. 7.6.1 answers no Gestalt `'ppcf'`
  (`# ppcf none`), so whether the graphics instructions (bit 4) are announced is not established on this System.
