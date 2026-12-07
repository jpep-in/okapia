<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sound

> The Macintosh's sound on the jack, HDMI or USB: the board-owned device, the pull from the Mac's mixer,
> volume, switching outputs, and the startup chime read from the ROM. Main files:
> `src/common/audio_okapia.cpp` (compiled once per engine), `src/hosts/circle/hal_circle.h` (the declarations)
> and `src/hosts/circle/board_sound_circle.cpp` (`BoardSoundClaim`, `BoardChime*`), `src/common/rom_chime.{h,cpp}`,
> `src/common/okapia_menu.cpp` (the setting).

## Using it

**On desktop**, Sound offers **Off** or **Built-in (this Mac)** (`soundoutput builtin`). The shared audio pump
feeds SDL3's default host output (`src/hosts/desktop/sound_desktop.cpp:214`). A Pi card's jack/HDMI/USB setting is
kept, while desktop uses its own output. The chime path was checked; guest audio, including the known Mac OS 8.6
case, still needs the checks listed in [Desktop status](desktop.md#status). The device/DMA details below are Circle's.

- **Output**: Settings → Sound in the [boot menu](boot-menu.md), stored as `soundoutput`
  ([Preferences](../preferences.md)): `jack`, `hdmi`, `usb` (Pi 4 and 5) or `off`. The change applies at the next
  start of the Macintosh, without powering the board off.
- **Volume**: the Sound control panel's slider and mute work on every output; the volume is applied to the samples.
- **Startup chime**: played at power-on and at every restart, from the ROM of the Macintosh about to start.
  Silent when the output is `off`.
- **System 7.0.x and 7.1.x need the Sound Manager 3 extension.** Basilisk's sound driver is a Sound Manager 3
  component; Mac OS 7.5 and later carry Sound Manager 3, earlier Systems do not, and then there is no volume slider
  in the Sound control panel and an alert sound is a flash of the menu bar. Install **Sound Manager 3.1** — the
  extension and its Sound control panel, dropped on the System Folder, then a restart — found as
  `Sound_Manager_3.1.sea.hqx` in the classic Mac archives, or in Macintosh Garden's "Helper extensions BII"
  (<https://macintoshgarden.org/apps/helper-extensions-bii>), a set prepared for Basilisk II.
  - **7.1.x**: the extension is enough. Verified on a Pi 4 with French System 7.1.2 (2026-11-11).
  - **7.0.x**: Sound Manager 3 rests on the Component Manager, which System 7.0 has only with QuickTime installed
    ([develop 16](https://gferrara.github.io/apple-develop-articles/1993/december_93_somewhere_in_quicktime.html)):
    install QuickTime first. Not verified here.
- **Under QEMU** there is no sound output to hear; `discard` exercises the whole pull and throws the samples away.

## How it works

### One device, owned by the board

Circle's sound devices cannot be given back while they play. `Cancel()` only asks the DMA to stop at the end of its
buffer, and deleting the device before it has trips `CHDMISoundBaseDevice`'s destructor assertion
(`hdmisoundbasedevice.cpp:166`) or frees a PWM device its interrupt still calls into. A Circle assertion halts, and
`AudioExit()` runs inside `ExitAll()` **before** `DiskExit()`: every restart with sound on could freeze the board
with the disk image still open. And `audio_okapia.cpp` is compiled once per engine, so a device per engine would be
two claims on one socket.

So `BoardSoundClaim (pWhere, nQueueMsecs)` (`board_sound_circle.cpp`) creates the device once — 44.1 kHz, 16-bit signed
stereo, a 100 ms queue — starts it, and hands the same one to every start of either Macintosh. A queue-mode device
plays silence while its queue is empty, so an engine that stops feeding it is all a close is: `AudioExit()` forgets
the pointer and deletes nothing.

**Switching output** (the boot menu changed it): the claim stops the chime, calls `Cancel()`, waits up to one second
for `IsActive()` to fall, then deletes and creates the new device. Called only between two starts, never while a
Macintosh feeds the old one. A device that will not stop is kept and the new output refused until the board
restarts; a device that will not start answers 0, for that output, without retrying.

### The pull

Basilisk's contract (`audio_sdl.cpp` is the model): raising `INTFLAG_AUDIO` makes the interpreter call
`AudioInterrupt()` (`emul_op.cpp:504`), which runs **68k code** to ask the Mac's mixer for the next block. The pull
must therefore start from the emulation side, never from a DMA interrupt.

1. `AudioPump()`, from the tick, raises the flag while the Mac has sources **and** the queue has room for a block
   (`FramesHeld() − FramesWaiting() ≥ 1024`). `GetQueueFramesAvail()` is the frames *waiting*, not the room left
   (`soundbasedevice.h:157`) — reading it as room is what once kept a first sound from ever being pulled.
2. `AudioInterrupt()` calls the mixer, byte-swaps the big-endian block (8-bit mono is doubled into both channels),
   applies the gain and writes it to Circle's queue.
3. **Grace**: the mixer reports `num_sources == 0` when the last source has *finished feeding*, not when its last
   sample was fetched, so ten more asks follow (a sixth of a second) — without them an alert loses its tail as a
   click.
4. **Stall net**: a Macintosh playing a sound waits for it to end. After 30 ticks (half a second) with no room, the
   pump asks anyway and the block is dropped, so a device that stopped draining cannot hold the Mac frozen with its
   pointer still moving. Logged once per occurrence.

`AudioReport()` prints sources, asks, answers (empty), blocks, short writes, stalls and queue fill under
`perfreport`. `SOUND_SELFTEST` (trace builds, 68k) plays one `SysBeep` at the first idle: `SysBeep` waits for its
sound, so a pull that never happens shows as a "returned" line that never comes.

### Volume

Neither the jack nor HDMI has a mixer Circle can drive (`CPWMSoundBaseDevice` and `CHDMISoundBaseDevice` offer no
controller), so volume is applied to the samples, as upstream's SDL port does (`audio_sdl.cpp:386`). Each Mac volume
word holds left in its high half and right in its low, 0 to `0x100`; the gain per channel is main × speaker (0 to
`0x10000`), 0 when either mute is set.

### Startup chime

A Macintosh's chime is in its ROM, and the chime depends on the ROM — which is the point: a modified ROM is heard as
it is. Nothing Apple ships in the repository; Okapia reads the ROM the user put on the card.

`BoardChimePlay()` runs at power-on right after the Mac RAM block is allocated, and again at every restart (68k: the
`CKernel::Run` loop; PowerPC: `ether_reset`, [in place](startup-and-shutdown.md#restart-from-mac-os)):

1. **Which ROM**: the one the startup volume's Macintosh will use — `romppc` when it starts on the PowerPC engine,
   otherwise the 68k ROM its System takes (the SE's or the Mac II's before 7.0 when the card has them, `rom` else),
   both decided as the boot menu decides them, from one read of the card's volumes and ROMs
   (`FirmwareStartupEngine`, `okapia_menu.cpp`): the volume's System, then its `engine` line, then the engine running for a universal System with nothing remembered
   (the PowerPC on its own restart, `BoardChimePlay (true)`). If it keeps no chime this reader knows, the other ROM of the preferences, then any file at the
   card's root sized 256 KB to 4 MB. The search is redone only when the wanted ROM changes.
2. **Read** whole into a 4 MB buffer, then searched in memory (field-by-field reads took 1.6 s under QEMU, a single
   read 0.68 s; QEMU's SD is slow, the Pi log says `found in … ms`).
3. **Find and render** (`RomChimeFind`, `RomChimeRender`, pure) to 44.1 kHz stereo, once, up to six seconds.
4. **Play** from a kernel timer that refills the queue every two ticks while USB and the boot menu come up.
   `BoardChimeFinish()` (up to four seconds) lets it end before an engine feeds the same device;
   `BoardChimeStop()` does not wait.

The four forms, tried in this order:

| Form | Machines | Where | Format |
|---|---|---|---|
| `beep` resource ID 0 | Power Macintosh 9500/9600 (Old World) | ROM resource map | "Kurt" header, DBDMA command list (`OUTPUT_MORE`…`OUTPUT_LAST`), 16-bit signed big-endian stereo, 22,050 Hz (not written in the resource; confirmed against a recording) |
| Sampled `snd ` | Quadra/Centris 610/650/800 (`F1ACAD13`) | raw data at `0xC67BE`, **outside** the resource map | format 1, `bufferCmd`, 31,178 samples 8-bit unsigned at 22,254.5454 Hz, 1.40 s |
| ASC wavetable table | Mac II, IIx (`0x5F78`), IIci (`0x7158`; also present in the Quadra ROM, unused there) | 32-byte table | synthesised: see below |
| Sound buffer beep | SE (`B2E362A8`) | the boot routine's fill long (`0x2A2C`) and its caller's frame count (`moveq #40`, `0x68`) | synthesised: see below |

**The synthesised chime.** The 32-byte table gives volume, step delay, voice offset (steps before the next voice
enters), total steps, voice count and four 17.15 fixed-point frequencies — for `0x7158`: 30,000 steps, a voice every
300, C, F, a second C seven cents off (the beat) and the C above. The routine fills the ASC's four 512-byte
wavetables with a stairs waveform (64 bytes each of `$10 $3F $01 $30` on the original ASC), then at every step
smooths one byte with its neighbour, `t[i+1] = (t[i] + t[i+1]) / 2`, in all four tables. The decay is not an
envelope: repeated smoothing low-passes the waveform until it converges on its mean — silence.
`rom_chime.cpp` replays that at 22,257 Hz per the chip model (index `(phase >> 15) & 0x1FF`, four voices summed),
with **22.95 µs per step**, high-passes at 20 Hz as the AC-coupled output did, and normalises the peak.

**The compacts' beep.** No sound chip: the video circuit plays the high byte of one sound buffer word per scan
line, 370 a frame, 22,255 Hz. The routine (`$29EA` on the SE) fills the buffer with 19-sample stairs from a long
(`$C006FA40`, lowest byte first), lets a frame play, then at each of 40 frames smooths it, `(x[i-1] + 2x[i] + x[i+1] + 3)/4`
over 74 words, and repeats them with a period of 37 words: 601.5 Hz, its third harmonic fading. `rom_chime.cpp`
matches the routine's code around the long, so it replays that code and no other. Checked against Snow's SE: same
partials and decay (the third harmonic 33%, 13%, 7% of the fundamental at 0, 0.3 and 0.6 s), 0.70 s.
Both the SE and the Mac II chimes were heard at power-on and on Restart on the desktop host (2026-11-30).

**Validation**: the first three renders were compared with Mactracker's recordings — same duration and partials for the
9600 (240, 286, 722 Hz) and the Quadra (G, C, G, C, E), partial-by-partial evolution for the Mac II, with the step
duration fitted by least squares — and approved by ear. See the
[startup chime study](../notes/research/startup-chime.md).

## Status

- [x] Platform layer: 44.1 kHz 16-bit stereo, pull from the 68k context, byte swap (2026-08-28)
- [x] `soundoutput` with `jack`, `hdmi`, `usb`, `off`; `nosound` still honoured (2026-09-04)
- [x] `discard` output to exercise the pull under QEMU
- [x] Heard on a Pi 4, System 7.6, jack and HDMI (2026-09-14)
- [x] Board-owned device: restarts with sound no longer freeze (2026-09-14)
- [x] Volume and mute applied to the samples (2026-09-14)
- [x] Output switched from the boot menu without powering off (2026-09-14)
- [x] Startup chime from the ROM, three forms, fallback ROM, replay at every restart (2026-09-14)
- [x] The SE's boot beep and the Mac II's 256 KB ROM, both checked against Snow or the IIci render, and heard on the desktop host (2026-11-30)
- [x] Sound under System 6 and before, on the SE and Mac II ROMs: the Mac II's Apple Sound Chip and the SE's
      sound buffer modelled (`patches/macemu/0043`, `0044`, [study](../notes/research/sound-before-sm3.md)); a beep
      on 6.0.8 and on 3.3 on the desktop (2026-11-30). The chime comes from the ROM the startup volume's System takes
      (`FirmwareStartupEngine`)
- [x] System 7.1.2: sound with the Sound Manager 3 extension installed, on a Pi 4 (2026-11-11)
- [ ] System 7.0.1 with QuickTime and Sound Manager 3: untried
- [ ] System 7.1 crash with odd sound from the jack, then a restart to the boot menu (2026-09-14): leading
      hypothesis a guest write through the unredirected ASC address
      ([68k engine](engine-68k.md#memory)), unconfirmed
- [ ] Hear the Quadra and IIci chimes on a Pi (validated on the host only)
- [ ] On HDMI, the chime waits until the stream has run 2.5 s (`HDMI_SETTLE_USEC`): heard at power-on and after a
      restart from the boot menu? Before, only a restart from the Finder was heard (2026-11-12)
- [ ] Automatic output from the EDID (an HDMI sink declaring audio → `hdmi`, otherwise `jack`) — a proposal; note a
      sink may play audio its EDID does not declare
- [ ] Other ROMs: LC, IIsi (the replacement routine at `0x45C0A`), Quadra AV `MARIOBOOTSOUND`, ROM-inator II
- [ ] Headphone plug detection: the Pi 4 jack has none; nothing to read
- [ ] Trials: system sounds, AIFF playback, games

## Pitfalls

- **An `engine` line is not the engine.** The menu writes one only for a universal System, where there was a choice;
  a Mac OS 8.6 volume, PowerPC only, has none. The chime read the lines alone and played the Quadra's on every 8.6
  start and restart (2026-11-26). It now asks the menu's rule (`check_chooser`: a PowerPC-only System with no line).

- **A screen hears nothing of a new HDMI audio stream for a second or two.** The chime is 1.4 s: at power-on, and
  after any restart of the board, it was played whole into that silence — the log said `Chime: playing on hdmi` and
  nothing was heard — while a restart from the Finder, the stream long running, was. The device plays silence
  until the chime starts, which is what lets the screen lock on.
- **Never claim a device the guest cannot use.** Sound reported open while QEMU models no output made the Mac play
  its alert, wait for a completion that never came, and freeze — and the hard stop cost a card. A device that will not
  start leaves the platform exactly as `src/dummy/` does (`audio_open` false), decided at init, not in a hook the 68k
  calls. An unknown `soundoutput` value is silence for the same reason.
- **Never delete a Circle sound device that may be playing**, and never claim one per engine or per start (above).
- **`GetQueueFramesAvail()` is the frames waiting**, not the room left.
- **The sample-rate lists are vectors that survive a restart**: `AudioInit()` clears them first, or the Sound
  Manager is offered the same rate once more per restart.
- **The chime must not be waited for when it is not playing**: `BoardChimeFinish()` polls a flag set only while
  frames remain, otherwise every start paid four seconds.
- **`libsound.a` is not in circle-stdlib's link line**; Okapia adds it.

## Development notes

- **2026-08-28** — Pull written. QEMU froze on the first alert with the device claimed; sound disabled under QEMU
  ("Do not promise the Mac a sound it will never hear"); `discard` later made the pull testable there.
- **2026-09-14** — First Pi 4 feedback: fine on 7.6, silent on 7.1, too loud with the slider inert, restarts
  freezing. Gain applied; device moved to the board. Output switch then took effect only after a power cycle, fixed
  by replacing the device between starts.
- **2026-09-14** — Chime: 9600 `beep` heard first. The Quadra ROM was wrongly thought to keep no recorded chime
  because its resource map has none; the history of the chime (synthesised until the Quadra, recorded after) pointed
  the right way, and a scan found the `snd ` as raw data. Mac II algorithm reconstructed and fitted on a recording.

## References

- `BasiliskII/src/audio.cpp:398`, `emul_op.cpp:504`, `SDL/audio_sdl.cpp:386`
- Circle `lib/sound/soundbasedevice.h:157`, `hdmisoundbasedevice.cpp:166`, `lib/sound/Makefile:37`
- ASC model: Snow `core/src/mac/asc.rs:158` (MIT), Mini vMac `ASCEMDEV.c:700` (GPL v2 only: read, never copied)
- [Startup chime study](../notes/research/startup-chime.md);
  [Macintosh startup — Wikipedia](https://en.wikipedia.org/wiki/Macintosh_startup)
