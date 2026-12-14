<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

[Full Speedometer results and raw scores](../contributing/benchmarks.md#speedometer-4-against-period-machines-macbook-pro-m4-and-pi-4-2026-12-13-and-14) ·
[Application tests](#real-workloads) · [Run it yourself](#run-it-yourself)

## What changes with JIT?

The interpreter runs one Macintosh instruction at a time. The just-in-time compiler (JIT) translates blocks
of instructions into Arm code that the host can reuse. On a physical **Pi 4**, the biggest CPU gain came
with Mac OS 9.2.2. These development builds include both optional translators.

<!-- benchmark-chart:pi-jit -->

| System | Interpreter | JIT |
| --- | ---: | ---: |
| 7.5.5 · 68K | 1 | 5.9 |
| 8.1 · 68K | 1 | 5.9 |
| 8.6 · PowerPC | 1 | 10.2 |
| 9.2.2 · PowerPC | 1 | 11.6 |

Each row compares Speedometer CPU ratings **on the same Pi and System**. On Mac OS 8.6 the translated Pi
even matched the interpreted M4 in Benchmark Mix, Speedometer’s combined test suite (210.15 vs 210.40).

### Compared with other emulators

Select the M4 and enable **Include other emulators** above. Under System 7.5.5, Okapia’s 68K interpreter
scored **3.4×** Basilisk II’s floating-point average. Basilisk II led on disk speed. Okapia asks macOS
to preserve write order after each disk image write, which costs time.

On Mac OS 8.6, SheepShaver’s interpreter still leads on CPU (36.90 vs 32.80). With the test card’s Old World
ROM it did not boot 9.2.2. Blue and Okapia both reached the timer limit with JIT, so their order is inconclusive.

### How to read the scores

Speedometer 4.02 supplies historical records for a **Quadra 650 running System 7.1** and an **iMac G3 running
Mac OS 8.5.1**. The charts compare the same test across machines. Colour covers the colour tests, since the
iMac record lacks a general Graphics score. A CPU multiplier applies to that test alone.

[Speedorun](../contributing/benchmarks.md#speedometer-unattended) automated three rounds per configuration
at 800×600 on a MacBook Pro M4 and a 4 GB Pi 4 at 1.5 GHz. Each used 256 MB of guest RAM except SheepShaver
(128 MB). The M4 started each round on a fresh copy. The Pi rebooted the same image. We report medians,
flag incomplete disk results and mark runs with any test under 5 ms as lower bounds.

## Faster starts on Raspberry Pi

With Mac OS 9.2.2 on the same SD card, reusing file maps and reading large files directly saved **7.3 seconds**
on the way to an idle Macintosh. These are medians from four alternating boots per build.

<!-- benchmark-chart:pi-boot -->

| Stage | Before | After |
| --- | ---: | ---: |
| Startup chooser | 7.72 | 2.07 |
| Volume inventory | 1.23 | 0.64 |
| Cached ROM load | 1.58 | 0.44 |
| Boot to idle | 36.83 | 29.49 |

[Storage measurements](../topics/storage.md#fast-seek-a-map-of-the-clusters-not-a-cache) · [How the display uses a second core](architecture.md#two-cores-at-work)

## A second core for the screen

On a Pi 4 running Mac OS 9.2.2 at 1280×800 with PowerPC JIT, the display compositor moved off the
emulation core. OkapiaBench’s timed tests fell from **652.5 to 595.1 seconds**, with matching checksums.

<!-- benchmark-chart:pi-display -->

| Workload | Same core | Second core |
| --- | ---: | ---: |
| Draw rectangles | 1 | 1.52 |
| Copy pixels at 16 bits | 1 | 1.50 |
| RGB colour | 1 | 1.25 |

[Full display comparison](../topics/display.md#the-compositor). On the M4 the difference was within run-to-run variation.

## Interpreter vs JIT

### 68K on the MacBook Pro M4

OkapiaBench 2 on **System 7.6.1** at 8-bit colour, in desktop Okapia’s headless mode. One run in each mode,
using the same build and guest. All 101 result checks matched. The total is measured test time in seconds.
The processor group excludes CoreMark.

<!-- benchmark-chart:m4-68k -->

| Test | Interpreter | JIT |
| --- | ---: | ---: |
| Processor | 26.7 | 2.5 |
| QuickDraw at 8 bits | 20.8 | 1.9 |
| Total measured time | 202 | 50 |

[Full M4 test record](../contributing/benchmarks.md#okapiabench-2-on-the-macbook-pro-m4-both-engines-2026-11-27).

### PowerPC on the Apple M3

OkapiaBench 2, comparing the PowerPC JIT with the interpreter on the same guest. Each value is the
speed-up for that System, with its own interpreter as the 1× reference.

<!-- benchmark-chart:m3-ppc -->

| Test family | System 7.6.1 | Mac OS 8.6 |
| --- | ---: | ---: |
| Floating point | 8.46 | 8.46 |
| Toolbox | 9.8 | 9.7 |
| QuickDraw | 9.4 | 11.0 |
| Embench | 13.3 | 13.0 |

[Full PowerPC translator record and run conditions](../notes/research/jit-ppc.md#phase-4--the-fpu).

## Performance by System

Same **Apple M3**, PowerPC JIT enabled, **three runs per System**. Each value is the geometric mean of the
test-time ratios to **Mac OS 8.6**. Processor tests stayed within 7% of 8.6. QuickDraw depended more on the
chosen Mac OS and configuration. The requested display was 1280×800 at 16 bits, with 9.2.2 restoring 32 bits.

<!-- benchmark-chart:ppc-systems -->

| Mac OS | Processor | QuickDraw |
| --- | ---: | ---: |
| 8.1 | 1.07 | 1.41 |
| 8.5 | 1.02 | 0.83 |
| 8.6 | 1.00 | 1.00 |
| 9.0 | 1.03 | 1.09 |
| 9.1 | 1.01 | 1.15 |
| 9.2.2 | 1.01 | 1.55 |

The [full PowerPC system comparison](../contributing/benchmarks.md#okapiabench-2-on-the-powerpc-systems-81-to-922-the-m3-2026-12-06)
includes the Toolbox, application tests and the FPU check rerun. A [separate 68K comparison](../contributing/benchmarks.md#okapiabench-2-on-the-68k-systems-608-to-81-the-m3-2026-12-07)
covers System 6.0.8 through Mac OS 8.1.

## Real workloads

OkapiaBench also runs ZIP, JPEG, PNG, spreadsheet and sound workloads. In the PowerPC tests on the **M3**,
here is what the translator changed for two individual workloads.

<!-- benchmark-chart:ppc-workloads -->

| Workload | System 7.6.1 | Mac OS 8.6 |
| --- | ---: | ---: |
| JPEG encoding | 6.2 | 6.8 |
| Ray tracing | 10.0 | 10.2 |

On the **M4**, a separate Mac OS 9.2.2 test kept the PowerPC JIT enabled throughout and changed how it handles
four AltiVec memory instructions. The text drawing test across five colour depths fell from **23.6 to 20.1 seconds**.
Total measured time fell from **74.6 to 71.5 seconds**, with identical checksums. These are best-of-five per-test
figures from alternating builds on fresh clones of one disk.

[PowerPC workload measurements](../notes/research/jit-ppc.md#phase-4--the-fpu) ·
[AltiVec text drawing test](../notes/research/jit-ppc.md#its-three-leads-measured-on-ours-2026-12-08).

<!-- benchmark-archive -->

## The Quadra baseline

An earlier Pi 4 interpreter build scored **5.22×** the Quadra 650 in Speedometer’s CPU test.
The December comparison above uses a different test setup and recorded **4.7×**.

<!-- benchmark-chart:pi-quadra -->

| Speedometer test | Quadra 650 | Pi 4 interpreter |
| --- | ---: | ---: |
| CPU | 1.00 | 5.22 |
| Graphics | 1.00 | 2.43 |
| Disk | 1.00 | 1.93 |

[Pi 4, revision 2 comparison against the Quadra 650](../contributing/benchmarks.md#raspberry-pi-4-rev2).

## Earlier development measurements

The following three records were made on **15–16 November 2026**. The Pi JIT results use an experimental
kernel. The M4 FPU comparison uses OkapiaBench version 1 and a separate build of desktop Basilisk II.

## Raspberry Pi 4: the 68K translator

Speedometer 4.0.2, Pi 4 at **1.5 GHz**, Macintosh display **1280×720, thousands of colours**. Kernel `d7772c0`,
built with `OKAPIA_JIT_ARM64=1` and run with `jit true`. Higher scores are better.

<!-- benchmark-chart:pi-cpu -->

| Test | Interpreter | Translator | Translator / interpreter |
| --- | ---: | ---: | ---: |
| CPU | 6.53 | 35.01 | 5.4× |
| Graf | 3.96 | 28.08 | 7.1× |
| Disk | 3.47 | 3.53 | About 1× |

The CPU score improves substantially; disk throughput barely changes. Individual integer tests in this record
improve by roughly **10–16×**. Neither figure means every application will run that much faster.

Each configuration was run once. The exact guest System and frame-skip setting were not recorded for this
comparison, and repeated runs are still needed. A separate session that day checked guest ticks against the
clock: the difference was within 0.2%. The table excludes the separate `qdaccel sync` column, whose graphics
improvement cannot be attributed to QuickDraw acceleration.

[Full Pi CPU record and limitations](../contributing/benchmarks.md#raspberry-pi-4-with-the-68k-translator-2026-11-15).

## Raspberry Pi 4: floating-point progress

Speedometer 4.0.2, Pi 4 at **1.5 GHz**, **System 7.6.1**, translator enabled. The following columns compare the
older binary128 FPU with the softfloat FPU and its T1–T3 translation work. Higher scores are better.

<!-- benchmark-chart:pi-fpu -->

| FPU test | Binary128, 15 November | Softfloat + translation work, 16 November |
| --- | ---: | ---: |
| FFT | 2.68 | 4.70 |
| K’Whet | 5.09 | 7.89 |
| Matrix | 3.66 | 6.18 |
| Average, computed | 3.81 | 6.26 |

That average is about **1.64×** the older configuration, from one recorded run. It combines FPU implementation
and translation changes; it is not an isolated measurement of a single optimisation. Later trace builds cover
more FPU instruction forms but have their own timings and first-pass effects.

The translator calls the shared 80-bit softfloat core from its blocks. This preserves the guest’s floating-point
model; it does not replace the 68881 with the host’s hardware floating-point unit.

[Full FPU record, later builds and outstanding checks](../contributing/benchmarks.md#raspberry-pi-4-the-fpu-translated-2026-11-16).

## Apple silicon: a controlled FPU comparison

OkapiaBench, Okapia’s own benchmark application built with Retro68 (version 1, then called MacBench), ran inside
**desktop Basilisk II with Okapia’s translator and FPU patches** on a **MacBook Pro M4**. This is not a benchmark of the packaged Okapia Mac application.
System 7.5.5, **640×480, 8-bit**, median of **three runs**. Times are guest ticks; **lower is better**.

<!-- benchmark-chart:m4-fpu -->

| FPU test | Softfloat, interpreted | Softfloat, translated T1–T3 |
| --- | ---: | ---: |
| FFT | 45 | 24 |
| Whetstone | 48 | 25 |
| Matrix | 39 | 19 |
| Trigonometry | 22 | 17 |
| Memory moves | 34 | 21 |
| Total | 188 | 106 |

The total falls by about **44%**, or roughly **1.77× faster**. The recorded result checks match the softfloat
interpreter’s. These five tests do not cover every FPU instruction form: later call-heavy and instruction-form
tests were added to catch gaps they missed.

[Full Mac FPU comparison](../contributing/benchmarks.md#okapiabenchs-fpu-tests-on-the-macbook-pro-m4-2026-11-16).

<!-- benchmark-archive -->

## What is still being checked?

The Pi translator remains opt-in. The outstanding safety checks include System 7.1, repeated restarts and
hardware durability testing. QuickDraw acceleration has been moved to **wip-quickdraw**; it is not part of the
current implementation and the figures above do not advertise it as a feature.

For reproducible comparisons, record the revision, clock speed, temperature, guest System, display mode and
preferences; repeat the same configuration and compare result checks as well as timings. Use physical Pi hardware for Pi performance measurements.

See the [measurement method](../contributing/benchmarks.md#using-it) and
[translator safety criteria](../project/decisions.md#no-jit-by-default-two-experimental-ones).

## Run it yourself

OkapiaBench now runs on both engines: one application with 68k and PowerPC code, CoreMark and Embench-IoT
included, real work (ZIP, JPEG, PNG, a spreadsheet, sound), and a recap on screen at the end. Put it in the
System Folder's Startup Items, start the Macintosh, and read the dated result file in the shared folder. It is
not part of a release yet: it is built from the repository with Retro68
([how it works, how to build it and how to compare](../contributing/benchmarks.md#okapiabench)).
