<!-- Copyright (C) 2026 Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

[Interpreter vs JIT](#interpreter-vs-jit) · [Performance by System](#performance-by-system) ·
[Real workloads](#real-workloads) · [Pi 4 and Quadra baseline](#the-quadra-baseline)

Each chart identifies the machine, System and measurement. Expand **Raw numbers** to see its table.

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

## The Quadra baseline

In the Speedometer CPU test, the **Pi 4 with the 68K interpreter** scored **5.22×** the Quadra 650 reference.
This is the Pi result featured on the homepage. Each score is relative to the Quadra 650 for that test.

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

## What is still being checked?

The Pi translator remains opt-in. The outstanding safety checks include System 7.1, repeated restarts and
hardware durability testing. QuickDraw acceleration has been moved to **wip-quickdraw**; it is not part of the
current implementation and the figures above do not advertise it as a feature.

The homepage’s **over 5× a Quadra 650** claim remains the older, explicitly labelled **interpreter CPU baseline**.
It is a different comparison from the translator’s 5.4× over its recorded interpreter run.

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
