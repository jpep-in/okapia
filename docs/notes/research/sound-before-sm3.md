# Sound before Sound Manager 3: the ASC, Sound Manager 2 and the Quadra ROM

> Study and probe, 2026-11-29, on the desktop host with the [Mac II ROM probe](macii-rom.md) and the Quadra ROM
> build; **integrated on 2026-11-30**: the ASC model and the compacts' sound buffer are `patches/macemu/0043` and
> `0044` (`asc.cpp`, `sound_compact.cpp`). Goal: sound for System 6, and for System 7.0 and 7.1 without Sound Manager
> 3, Mac II first. Probe files, SndTest, the tools and two recordings: `compat-assets/probes-63591/asc/`.

## Where it stands

**With the ASC model, on the Mac II ROM** ([below](#the-model)):

| System | Sound Manager | Result |
|---|---|---|
| 6.0.8, 6.0.7 | 2.0, from the System | every sound, at its length; the known ramp comes out of the FIFO byte for byte |
| 6.0.5, 6.0.4, 6.0.3, 6.0.2, 6.0 | 1.0, the ROM's, with the System's synthesizers | every sound, as Snow plays them but for timing that depends on the CPU's speed ([below](#against-snow)) |
| 5.1, 5.0, 4.1 | 1.0, the ROM's, with its own synthesizers (`'snth'` 1 to 9 in 4.1, none in 5.x) | the same |
| 4.0, 3.3, 3.2, 3.0 | none for this machine | `SndPlay` answers `-204` (`resProblem`): these Systems predate the Mac II, with no `PTCH` 376, no `'snth'`, no `'snd '`; Apple required 4.1 on it |
| 2.1 to 1.0 | none | they run on the SE ROM only (below) |

**With the sound buffer, on the SE ROM** ([below](#the-compacts-sound-buffer)):

| System | Sound | Result |
|---|---|---|
| 6.0.8 | Sound Manager 2.0, the compacts' synthesizers (`'snth'` `$1001`-`$1005`) | SndTest's eight sounds, as Snow plays them |
| 5.1, 5.0, 4.1, 4.0, 3.2, 3.0 | `SysBeep` and the Sound Driver (`.Sound`); no Sound Manager on a compact before 6.0 | the beep, the ramp and the square through `.Sound` (free-form), at their length, as Snow plays them |
| 2.1, 2.0, 1.1 | the same, from an HFS copy of their MFS disk ([which ROM](macii-rom.md#which-rom-for-which-system)) | the beep, the ramp and the square through `.Sound` |
| 1.0 | `SysBeep` | the Control Panel's speaker slider, clicked by hand in a window: a beep at each click, at the volume set |

**Without them**, no System before 7.5 plays a sound in Okapia, on any ROM:

| ROM | System | `SndPlay` answers | Why |
|---|---|---|---|
| Mac II `$0178` | 6.0.8 | `-201` (`notEnoughHardwareErr`) | the Sound Driver's globals were never set ([below](#the-first-blocker-the-sound-drivers-globals)) |
| Mac II, `SoundActive` cleared | 6.0.8 | never returns | Sound Manager 2 programs the ASC and waits for its interrupt |
| Quadra `F1ACAD13` | 6.0.8 | `-201` | as on the Mac II |
| Quadra | 7.0.1 | `-2004` (`cantOpenHandler`) | the ROM's component Sound Manager finds no output component ([below](#the-quadra-rom-and-system-70-71)) |

System 7.0.1 on the Mac II ROM stops on "Welcome to Macintosh" (not looked into).

With the Sound Manager extension (3.x) in its Extensions folder, as on the test workspace's volume, 7.0.1 plays on
the Quadra ROM (heard, 2026-11-30): Basilisk's patch finds its `'sift'` as it does 7.5's. The same file copied into
6.0.8's System Folder changes nothing there: `SndPlay` still answers `-201`, Sound Manager 2 still in charge.

## How a System before 7.5 makes sound

Sound Manager 2 lives in the System file (`ptch` 3 in 6.0.8) and hands the samples to a **synthesizer**, a `'snth'`
resource written for the machine's sound hardware. Its hardware is visible from the low-memory global each one reads
(counts of `$0CC0` and `$0266` words in the code):

| `'snth'` | Kind | 6.0.8 | 7.0.1 | 7.5.5 |
|---|---|---|---|---|
| `$0801`, `$0803`, `$0805` | note, wave table, sampled | `ASCBase` ×39, ×27, ×43 | ×22, ×11, ×4 | ×39, ×27, ×27 |
| `$1001`, `$1003`, `$1005` | the same | `SoundBase` ×3, ×3, ×7 | ×2, ×3, ×1 | ×3, ×3, ×7 |
| `11`, `13` | MACE 3:1, 6:1 | neither | neither | neither |

`$08xx` drive the Apple Sound Chip, `$10xx` the Plus and SE's sound buffer in RAM. 7.0 and 7.1 carry the same pair, so
whatever makes `$08xx` play on the Mac II serves them too.

The sampled synthesizer `$0805` (6.0.8 offsets) sets the clock (`$807` ← 0, `$12BA`) and stereo (`$802` ← 2,
`$12C2`), resets the FIFOs (`$803` bit 7 set then cleared, `$1378`, `$1382`), selects FIFO mode (`$801` ← 1,
`$13B6`), reads the status (`$804`, `$1C06`) and installs its interrupt handler (`$1606`) in Sound Manager's globals,
at `[[ExpandMem]+$110]+$22`. It then fills the FIFOs from interrupt to interrupt: a byte loop writing **the same
address** for each channel (FIFO A at `+$000`, B at `+$400`, `$30AE`) and reading `$804` after each pair to stop when
full. A RAM-backed ASC, which is what Basilisk sets up on the `$067C` ROMs (`emul_op.cpp:271`),
therefore receives nothing but the last byte.

The interrupt is the ASC's line on VIA2 CB1, level 2: `Via2Int` dispatches through `Via2DT` (`$0D70`), the ASC's entry
being `jASCInt = Via2DT + 4*ifCB1` (`supermario/.../OS/InterruptHandlers.a:499`, `:1537`-`:1544`). The Mac II's boot
chime is ROM code (`$5E70`-`$5F72`) playing the ASC in wave-table mode (`$801` ← 2, four voices' phase and increment
at `$810`-`$82F`).

## The first blocker: the Sound Driver's globals

On a Mac II, the I/O Manager's start opens `.Sound`, and that open sets `SoundPtr`, `SoundDCE`, `SoundActive` and
`SoundLevel` (`$262`-`$27F`, `SysEqu.a:1460`-`:1465`). Basilisk replaces that `_Open` by its own driver installation
(`$DCE` on the Mac II in the probe, `$1142` on the IIci), so they stay at `$FF`. Sound Manager 2 reads
`SoundActive` < 0 as hardware in use and answers `-201` (`ptch` 3, `$12DE`-`$12EA`). Clearing `SoundActive` and
`SoundLevel` at `EMUL_OP_INSTALL_DRIVERS` is enough for it to program the ASC. Two lines, wanted by every
direction below.

## The Quadra ROM and System 7.0, 7.1

The SuperMario ROMs link Sound Manager in (`Make/MainCode.Make:71`, `SoundMgr.lib`, a binary library: its source is
not in the dump), with the component architecture of Sound Manager 3. Under 7.0.1 it finds no output component and
answers `cantOpenHandler`, `-2004` (`Interfaces/CIncludes/Errors.h:452`). Basilisk's own audio is a component, but it
does not register one: it rewrites the code of Apple's (`'sift'` -16563, `rsrc_patches.cpp:302`),
which only System 7.5 and later carry. **Registering that same dispatcher ourselves** (`RegisterComponent`, the
`'sift'` stub's seven instructions around `EMUL_OP_AUDIO`) is the likely way to 7.0 and 7.1 on the Quadra ROM, with no
chip emulated: the "sound card" of the idea, as a component.

## Other emulators

**Snow is the reference**; pom68k has misled this project before, and is read as a hypothesis to check.

| | ASC model | Licence | Here |
|---|---|---|---|
| Snow | `core/src/mac/sound/asc.rs`, 460 lines with tests; CB1 active low, one sample per 704 C16M cycles (`core/src/mac/macii/bus.rs:1106`-`:1113`) | MIT | `reference/snow` (`d3e5c8b`) |
| pom68k | `AscV8` with `classic()` = the Mac II's discrete cell, version `$00` (`src/Asc.h:24`, `:137`-`:146`, `src/Asc.cpp:241`-`:338`); IRQ to VIA2 CB1, inverted (`src/MacIIMemory.cpp:28`) | GPLv3 | `reference/pom68k` |
| MAME `asc.cpp`, QEMU `asc.c` | what pom68k checked itself against, cited by revision | BSD-3, GPL-2+ | not cloned |
| Mini vMac | ASC of the Mac II | GPL v2 only: read, never copy | not cloned |

The probe's model follows Snow throughout. The two disagree on:

- **The rate.** pom68k drains at 22,257 Hz, Snow at 22,254.5 (C16M/704, "as ASCTester measures on a IIci"). Sound
  Manager's own `rate22khz` is `$56EE8BA3`, 22,254.545 Hz: Snow's.
- **An empty FIFO.** pom68k raises a periodic interrupt while FIFO mode runs empty (from QEMU: "or Sound Manager
  freezes"); Snow raises none. Snow also re-raises the interrupt when the status flags are written back, "which
  SwapMMUMode on the Mac II relies on". Settled for Snow ([below](#the-model)).
- **Mono and mode changes.** pom68k drops FIFO B writes in mono and resets the FIFOs on a mode change; Snow takes the
  writes without playing them and leaves the FIFOs. The probe follows Snow, with the same results on 6.0.8 and 5.0.

What SuperMario gives is the hardware side for its own ROMs (1993-94): interrupt dispatch, `SndPrimitives.a`, the
low-memory globals. Not Sound Manager 2 or the synthesizers (prebuilt `.rsrc` in `Resources/Sys.r:2988`-`:2995`), nor
the 1987 Mac II ROM, whose names come from `MacIIROM.map`. Those were read from the System file's code.

## Directions for the Mac II

1. **The chip after Snow, the bus as patches.** `ASCBase` keeps pointing at a page of RAM (the registers
   read back as written, the model reads them there at each tick); the synthesizers' FIFO loops (`$0805`'s at
   `$30AE` and its siblings) become an emulator operation that pushes the burst into the model and writes the status
   byte back; the model's half-empty interrupt goes to level 2 through `jASCInt`, as the 60 Hz goes through
   `LVL1INT`. No cost on other accesses. Software writing the ASC itself stays silent.
2. **A bus.** A test of the ASC window in the accessors, then the model sees every access. Covers everything; its
   cost is to measure on OkapiaBench first (the 24-bit mask, one AND, cost +0.5 %).

## The model

Direction 2: the 24-bit accessors route the ASC window (`$F14000`-`$F15FFF`), VIA2's IFR and IER
(`$F03A00`, `$F03C00`) and VIA1's IER (`$F01C00`) to `asc.cpp`, in either addressing mode; everything runs in the
emulation's context. Five things were needed, each found by tracing a hang:

1. **The chip**, after Snow: two 1 KB FIFOs, the status cleared by a read, an interrupt on a filling write and on
   the drain's half-way mark, none on an empty FIFO, the wave-table voices, 22,254.5 Hz, resampled to the output's
   44.1 kHz.
2. **The Sound Driver's globals**, set where Basilisk's driver installation replaced the `.Sound` open, with the
   values the SE ROM's `E_Sound_Open` gives: `SoundActive` 0, `SoundLevel` `$80`, `SoundDCE` nil, `SdVolume` from
   `SPVolCtl`, which XPRAM now keeps (`0037`). Without them, `-201`.
3. **The level-2 interrupt**: `intlev()` answers 2 while the ASC's line is up and CB1 enabled; the ROM's `VIA2INT`
   (`$622E`) reads IFR and IER at `$50F02000` and jumps through `jASCInt`. IFR's CB1 follows the line as a level.
4. **Basilisk's Time Manager kept**: from 6.0.4, `PTCH` 376 installs System 6's own extended Time Manager on VIA1's
   timer 2 (`SetOSTrapAddress` for `$58`-`$5A` at `$97E4`). Its tasks never fired, Sound Manager 2's note durations
   among them, and `SysBeep` never returned. `CheckLoad()` branches over the installation and the queue's migration.
5. **VIA1's timer 1 for Sound Manager 1.0** ([below](#sound-manager-10)).

**Settled**: the empty-FIFO interrupt pom68k takes from QEMU is not needed. 6.0.8 and 5.0 play the same with and
without it; what had looked like it was the Time Manager. Snow, MAME and the IIci's ASCTester dump stand.

**The volume** (`$806`, 2026-12-07): bits 5-7, the Sound control panel's level, attenuate the output on Snow's curve
(the Plus's, level 0 muted); full until the Mac writes the register. Bits 2-4 are not applied.

**The cost** (2026-12-07): the accessors called `ASCBusHit()` out of line on every load and store while the Mac II ROM
ran, 10 to 18 % of OkapiaBench's computation against the Quadra ROM on the same 6.0.8 ([Benchmarks](../../contributing/benchmarks.md)).
An inline test of the address (`ASC_WINDOW`, `$xxF00000`-`$xxF1FFFF`) now comes first.

Not looked at: the stereo output's balance, the Pi.

### Sound Manager 1.0

The Mac II ROM carries its own Sound Manager (`SNDPLAY` `$5AEE`; its `SysBeep`, `$5DCA`, is the same algorithm as
2.0's), which 4.1 to 6.0.5 use. Its clock is VIA1's timer 1 (`TimerCode` `$4FD6`, handler at `Lvl1DT+$18`, `$1AA`),
which every System from 4.1 replaces with its own handler (`PTCH` 376 `$D96` in 5.0, `ptch` 3 `$EB2` in 6.0.5):

- the handler **reads the counter** to tell how late it is, taking the value as already past zero (6.0.5 loads `-1`
  into `d0` and replaces only its low word), counts one 0.5 ms period plus one more per 390 cycles of lateness, and
  restarts the counter at 390 less the lateness;
- the latch is then set to `$FFFE`, so that in free-running mode the reload reads as -2, -3… past the next interrupt.

The probe's timer 1 is therefore a real one: the counter, its latch and the four registers (`$F00800` to
`$F00E00`) routed to the model, free-running or one-shot from the ACR, a VIA clock of 783,360 Hz advanced at each
tick and interpolated in between from the host's, and each interrupt run at its own time, its handler reading the
counter at that time. With a counter frozen in RAM the handler kept adding 390 to its own last write, its time ran
slower and slower, and notes lasted seconds.

The ASC is drained on the same clock, **continuously**: before any access to it, it plays up to now. Drained a tick at
a time, the FIFO stayed full through a whole interrupt handler, and Sound Manager 1.0's fill loop (`$E7C` in 6.0.5's
`$0805`, which writes until the status reads full) wrote into a full FIFO for ever, the main program starved.

### Against Snow

Snow, run headless as an oracle ([Tools](#tools)), plays the same SndTest images. Each sound lined up with SndTest's
own tick log, onset and length (in seconds; Snow's output is filtered at 22,050 Hz, so its tails read a little longer):

| 6.0.5 (1.0) | `SysBeep` | ramp 22k | ramp 11k | square | Boing | Clink-Klank | Monkey | Simple Beep |
|---|---|---|---|---|---|---|---|---|
| Snow | 0.249 | 0.404 | 0.399 | 1.038 | 0.584 | 0.968 | 0.264 | 0.249 |
| probe | 0.249 | 0.369 | 0.369 | 1.003 | 0.564 | 0.993 | 0.190 | 0.239 |

6.0.8 agrees the same way. So Clink-Klank's second of sound under 1.0, where 2.0 plays 0.5 s, is the real behaviour,
not the model's; the short Simple Beep measured before was a window too coarse.

What still differs, **Snow running at a period Mac's speed and Okapia not**, is read as timing rather than as model:

- **Monkey on 6.0.5** plays about 1.35 times slower in Snow (0.264 s, lower). Its data, 2,166 bytes at 11,127 Hz, last
  0.195 s, which is what the probe plays. It follows Clink-Klank, which the test disposes of mid-sound, and Sound
  Manager 1.0's synthesizer is one for all channels: a state left by that interruption, at a point that depends on
  the CPU's speed, is the likely cause.
- **The 11 kHz ramp's `play()` takes 45 ticks more in Snow** on 5.0 and 6.0.5 (90 against 45), its sound being the
  same: time spent in a call, which a faster processor does not spend.
- Calls cost 1 to 3 ticks in Snow and nothing measurable in the probe.

## The compacts' sound buffer

After Snow (`core/src/mac/compact/bus.rs`): 370 words at `SoundBase`, the end of RAM less `$300` on the SE (the
Plus's alternate buffer at `$5F00` is not the SE's), one word read a scan line, so 22.25 kHz; the sample is the word's
high byte, the low one drives the floppy's PWM. VIA1 port B bit 7 low enables the sound, port A bits 0-2 set the
volume (Snow's gains, 0 to 1 in eight steps). The VIA is not emulated, but its port registers keep the bytes written,
which is all this needs. `sound_compact.cpp` reads the buffer whole at each Mac tick, in the emulation's context, before the
VBL tasks that refill it.

- **Read from word 50.** From one VBL to the next the stream runs 50 to 369, then 0 to 49: the buffer's contents,
  snapshot at every tick, form one unbroken stream in that order and no other (with 0, and with 342, the start of the
  vertical blanking, the known ramp breaks at every tick), and Sound Manager's synthesizer for the compacts counts its
  position from `SoundBase` + 100 bytes (`'snth'` `$1005` of 6.0.8, `$113E`). The ROM's Sound Driver writes to the
  same phase.
- **`.Sound`'s Open, done for it.** On the compacts Basilisk's patch sits inside the driver's own Open (`$36CAA` on
  the SE, `E_Sound_Open`'s first instruction), so the driver is installed but never initialised: `emul_op.cpp` gives
  it its DCE, fills the buffer with silence (`$80`), sets `SdVolume` from `SPVolCtl` and writes it to port A, and clears
  `SoundActive`. Without that, the ROM's `SysBeep` (`$29B4`) flashes the menu bar instead.
- **Not `MemTop`**: MultiFinder points it at the current partition's top, so the buffer is checked against the RAM's
  real end.

Basilisk also skips the SE's boot beep (`$6A`), and `0043` the Mac II's (`BootBeep`, `$5E4A`, a click
through the model before the first interrupt); Okapia plays its own chime.

## Tools

- **SndTest** (Retro68): sounds whose bytes are known (an 8,192-byte ramp `00`..`FF` at `rate22khz`, then at
  `rate11khz`, a 222 Hz square wave), `SysBeep`, every `'snd '` of the System, then where each `'snth'` sits. Started
  as the **shell**: `bbShellName` (`$1A` in the boot blocks) set to its name. With System 6's `bbHelloName` set
  instead (`$5A`, where `MultiFinder`, a `ZSYS` file, stood) the Finder came up and SndTest did not run.
- **The probe**: every access to `$F14000`-`$F15FFF` in either mode, grouped by instruction; the FIFO byte stream; the
  sound globals each second. The probe build crashes ("Illegal instruction") on the Quadra ROM with 7.0.1, where the
  normal build does not.
- **Snow as an oracle** (`snowsnd`, in the probe's folder): a Rust harness on the Mac II fork of Snow that the
  shufflepuck project keeps (`snow-bench-iix`), built offline from the crates cargo already has. Mac II ROM, the 8•24
  card's ROM, a SCSI device image (the Apple SCSI 1.5 driver header in front of the volume), N emulated seconds at
  the `Accurate` speed, the only one at which Snow's ASC produces samples; the sound to a WAV, and SndTest's log read
  back from the Mac's RAM, where SndTest keeps a copy behind a signature (the headless harness gets no frames from
  the 8•24 card).

## Not done

- The Quadra ROM's component for 7.0 and 7.1.
- The Sound Driver on the Mac II ROM: Basilisk's patch there replaces the `_Open` of `.Sound` itself, so no `.Sound`
  driver is installed and a program of the time that writes to it (rather than to the Sound Manager) gets no sound.
- System 7.0.1 on the Mac II ROM.
- The 7.1 crash with odd sound from the jack ([68k engine](../../topics/engine-68k.md)), which an unredirected ASC
  write still explains best.
