<!-- Copyright (C) 2026  Jonathan Pepin -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Storage

> Disk and CD images in a workspace or on an SD card, interrupted sessions, repair, inventory and guest
> provisioning. Data safety outranks every other constraint in this project.
> Main files: `src/common/hfs_volume_okapia.{h,cpp}`, `src/common/card_okapia.cpp` (`CardPrepareVolumes`),
> `src/hosts/circle/trace_disk_circle.cpp`, `external/hfsutils` (libhfs), `patches/circle-stdlib/0002`,
> `scripts/run-test.sh`, `scripts/check-large-volume.sh`, `scripts/make-sd-image.sh`.

## Using it

**Two file hosts.** A desktop workspace has the card's layout, including images, preferences and `shared/`.
The welcome page copies ROMs and images into it; it can also install Okapia's release files on a Pi card. That
installer is implemented, while the online guest-software catalogue under [Provisioning](#provisioning) remains
a proposal. See [Desktop](desktop.md#using-it) for atomic copies, workspace locking and card update rules.

The sector-write and abrupt-power-loss measurements below describe the **Circle/FatFs host**. Desktop uses the
host OS’s POSIX file layer. On macOS, Okapia issues a write barrier after each image write and a full sync
at close ([Desktop status](desktop.md#status)). Repair after a killed process does not prove survival of a host power cut.

- **Disk images** are plain files at the card's root, listed by `disk` lines ([Preferences](../preferences.md));
  **the order is the setting** and the [boot menu](boot-menu.md) writes it. A `*` prefix mounts read-only, and the
  startup repair leaves such a volume untouched even when it is marked in use.
- **`Okapia_Prefs`** is never rewritten in place: `SavePrefs()` writes `Okapia_Prefs.new`, syncs it, then renames it
  over the old one (FatFs will not rename over a file, so on the board the old one is removed first). A stop in
  between leaves the new file alone, and `LoadPrefs()` reads it, as it does when `Okapia_Prefs` is empty.
- **CD images** (Toast images work) are `cdrom` lines; a disc can be the startup volume through `bootdriver -62`.
- **New volume**: the boot menu makes an empty HFS volume of a chosen name and size.
- **Shut down from Mac OS.** An interrupted session leaves a mounted volume marked in use; Okapia repairs it at the
  next power-on (`hfsrepair true`, the default) and Mac OS then shows its period "not shut down properly" message.
  With `hfsrepair false`, or a `*` volume, the volume is handed over as it is, unscavenged, and Mac OS starts from it
  with the same message.
- **Large volumes**: an image can be read to the end up to FAT32's limit of 4 GiB − 1 per file.
- **In the log**: the inventory of every HFS volume on the card (name, size, free space, files, System version,
  clean or in use), then `Boot volume: <path>`.

## How it works

### The file layer: no cache

This is the Pi/Circle path. Do not apply its durability measurements to the desktop host's OS cache.

The Mac's disk driver (Basilisk's `sys_unix.cpp` over circle-stdlib's `open`/`read`/`write`/`lseek`, over FatFs)
writes whole 512-byte sectors at sector boundaries, which FatFs passes straight through to the card. **There is no
write-back cache between the guest and the card**, which is the whole durability model — the same as BlueSCSI's,
whose `SYNCHRONIZE CACHE` answers "We don't have a cache. do nothing." (`BlueSCSI_disk.cpp:2740`). Measured with
`--wrap=Sys_write` under `OKAPIA_TRACE=1`: a boot to the Finder issues 39 writes, every one complete. An interrupted
session loses only what Mac OS still held in its own RAM cache — the exposure a real Mac has.

### What a pulled plug does — measured

Investigation of 2026-08-28, from a volume Disk First Aid certified healthy, with `Sys_read`/`Sys_write` traces:

| Fact | Measurement |
|---|---|
| Lost writes | none |
| Damage after a kill | `drAtrb` `0000` and "MDB needs minor repair", nothing else |
| Refusal or slowness? | refusal: 346 reads in 0.44 s, then nothing for 37 s |
| Writes during that check | zero: no repair attempted |
| Periodic flush | yes, MDB and dirty nodes rewritten ~50 s after startup finishes |
| Kill *after* the flush | fails too: the bit stays clear while the volume is mounted |
| `drAtrb` bit 8 set back by hand (offset 1034) | boots, and Mac OS still says "not shut down properly" |

Traced at the Toolbox (`op_illg_1`, watching `ioResult`): `MountVol` on a clean volume returns `noErr` and writes
(Mac OS clears bit 8 to mark it in use); on a volume already marked in use it returns **`badMDBErr` (−60)**, the only
non-zero result in the whole run. `Status` csCode 8 and `Control` csCode 9 of the substituted `.Disk` driver return
`noErr` in both cases.

Eliminated one by one: lost writes, structural damage, the partition map (the same volume inside an Apple partition
map refuses identically — Basilisk only uses the map to locate the volume, `disk.cpp:120`), the embedded driver
(Basilisk never loads it; substituting `.Disk` has no measurable effect).

A volume marked in use mounted as a secondary disk, and that mount runs the HFS scavenge that repairs it.
Demonstrated with two disks: boot from a clean volume, the dirty one appears on the desktop and Mac OS writes to it
(`drAtrb` `0000` → `0003`).

**The refusal is not reproduced (2026-11-26).** Under QEMU and on the desktop host, each volume first left dirty by a
SIGKILL (`drAtrb` `0000`), then handed over unrepaired (`hfsrepair false`, or a `*` line): System 7.0.1, System 7.5.5
and Mac OS 8.1 all start from it, to their "not shut down properly" message. With two disks, a dirty read-only 7.5.5
ahead of a clean 7.0.1, the Mac starts from the dirty 7.5.5 one.

### Repairing the volume ourselves: libhfs

`libhfs` (Robert Leslie, GPL v2 or later, `external/hfsutils`) does exactly what that secondary mount does: mounting
read-write runs `v_scavenge()` when `HFS_ATRB_UMOUNTED` is clear (`volume.c:440`), and unmounting sets the bit back
(`volume.c:140`). Its system calls are isolated in `os.h`; `os.c` works unchanged on newlib. 14 objects, 48 KB.

`CardPrepareVolumes()` (`card_okapia.cpp`), before **either** engine starts — `CKernel::StartMacintosh()` and
`CKernelPPC::Run()` both call it once the firmware has chosen the engine, after `CardInventory()` and
`CardRefineClock()`:

1. `HfsInspect()` reads the unmount bit **before** any mount (mounting repairs), locating the volume as Basilisk
   does (`find_hfs_partition`), not as libhfs does.
2. If it is clear, `hfsrepair` is on and the `disk` line has no `*` prefix, `HfsRepair()` mounts read-write and
   unmounts:

   ```
   okapia-hfs: marked in use (drAtrb 0000) — the last session did not shut down
   okapia-hfs: repairing
   okapia-hfs: repaired and marked clean
   ```

   A volume left marked in use (read-only, or `hfsrepair false`) stays a candidate startup volume, since the Mac
   starts from it, and is logged instead:

   ```
   card: /boot755.img: left as it is (read-only), still marked in use and not scavenged
   ```

3. CD images are checked, never touched: `CDROMInit()` opens them read-only whatever is asked (`cdrom.cpp:324`).
4. The first **bootable** configured volume (not the first present) is the boot volume, logged as
   `Boot volume: <path>`; if no configured disk exists, the first bootable volume of the inventory whose System
   this engine can start is used (`HfsFlavourOf`; an unreadable version is accepted).

A card carrying `/repair-only` stops after the repair, on either engine, so `run-test.sh` can judge the volume in the state the repair
leaves it (booting would mark it in use again within seconds).

### The inventory

`HfsInventory()` mounts every HFS file at the card's root **read-only** — libhfs then writes nothing, not even the
scavenge (`volume.c:1059`) — and describes it with `hfs_vstat()`: name, size, free space, files and folders,
blessed System folder, clean or in use. `HfsSystemVersion()` finds the System file by type and creator
(`zsys` or System 6's `ZSYS` / `MACS`, never by name — a French System is `Système`) and its `boot` resources, which
only the System file has, and decodes its `vers` resource (reading a resource
fork read-only is safe: `hfs_setfork` truncates, but `f_trunc` exits at once on a read-only volume, `file.c:16`).
`HfsFlavourOf()` tells 68k, PowerPC or universal ([Boot menu](boot-menu.md#engines)). The boot menu's chooser is built
on it, and `modelid` and `addressing24` follow from it ([68k engine](engine-68k.md#model-id)).

`HfsFormat()` writes an empty volume over a file the caller has already sized (`hfs_format` takes the medium's
size from the file, `volume.c:241`), partition 0; libhfs refuses a name that is empty, longer than 27 characters or
contains a colon (`hfs.c:53`).

### Volumes past 2 GiB

circle-newlib's `_lseek()` took its offset as an `int` and computed the new position in one, while newlib's `lseek()`
passes an `off_t` (64 bits on AArch64) and FatFs positions are `FSIZE_t` (4 GiB − 1 on FAT32). Every offset from
2 GiB on arrived negative and was refused, cleanly: `Sys_read` returned 0, libhfs could not size the file, and
`lseek(fd, 0, SEEK_END)` answered a negative size. `patches/circle-stdlib/0002` carries the `off_t` through
`CGlueIO::LSeek` and its three implementations, and refuses a position FatFs cannot hold with `EOVERFLOW` rather than
truncating it into a valid one.

`scripts/check-large-volume.sh` proves it: `tests/host/make_large_volume` builds a 3 GB volume whose blessed System
file starts at 2,127 MB, the script puts it alone on a throwaway 4 GB card, and the kernel must log the System version
it reads from that file. Verified 2026-09-15: `says System 7.1.2` with the patch, `no System version found` without.

### Fast seek: a map of the clusters, not a cache

Without FatFs's fast seek, every `f_lseek` inside an image follows the file's FAT chain, forwards from the current
cluster or **backwards from the file's first** (`ff.c`, `f_lseek`), a FAT sector read per 128 clusters. A 300 MB image
on 32 KB clusters is 9,600 links over 75 FAT sectors, and the Mac seeks backwards all the time. Measured on a Pi 4
with the card counters (`OKAPIA_PROFILE`, 2026-12-12): 9.5 s of Mac OS 9.2.2's boot and 0.9 s of a 5 s `tb_events`
went to `f_lseek` reading FAT sectors, more than the data reads took.

`patches/circle-stdlib/0003` turns on `FF_USE_FASTSEEK`. A file opened through the final link's `f_open` wrapper
(`wlan_circle.cpp`) gets a link map from `fastseek_circle.cpp` when it is 1 MB or more: a static pool of 8 tables of
256 words (127 runs of consecutive clusters; an image copied whole is one run). A file in more pieces, or a ninth
large file, is read the old way and the log says so. The map says where clusters already are; data goes to the card
exactly as before, so the durability model above is unchanged.

FatFs's own fast seek cannot grow a file: `f_write` stops at the last cluster the map knows and `f_lseek` clips at
the size, **silently**, which on a file someone appends to is lost data. The patch makes a file leave fast seek before
anything that would grow or shrink it: a write ending past its size, a seek past its end on a writable file, a
truncation. `tests/host/check_fastseek` runs Circle's `ff.c` and the board's pool over a FAT32 volume in memory, two
files written in turns so each is in pieces: 2,000 random reads must match the slow way with no FAT sector read by a
seek, and each growing case must write every byte. Without the patch's three guards, seven of its checks fail.

**The map needs a FatFs built with fast seek, and nothing in the link says which one it gets.** `fastseek_circle.cpp`
is compiled against the patched `ffconf.h`; `libfatfs.a` is whatever `build-libs.sh` (or a copy of a tree) last built.
Built before the patch, `ff.c` has no `CREATE_LINKMAP` branch, so `f_lseek(pFile, CREATE_LINKMAP)` is a plain seek to
`0xFFFFFFFF` (`FSIZE_t` is 32 bits without exFAT): on a read-only file it clips at the size and returns `FR_OK`, the
file pointer left at the end, so the next `fread` returns 0 bytes; on a writable one nothing clips and the seek
**allocates clusters to 4 GiB − 1 or a full card**, a file grown for good at its close. The table is never touched,
which is how the log tells: `Fast seek: <file>, … in 127 piece(s)` for every file, `Table[0]` still holding its own
size. The two `FIL` layouts differ as well (`cltbl` only exists with fast seek), so the pointer lands in the first
bytes of the library's sector buffer. The kernel's `libs-check` (`scripts/lib-stamp.sh --check`, before every link)
refuses libraries whose stamp is not this tree's ([Build](../contributing/build.md#pitfalls)). Behind it,
`FastSeekOpened` panics, halting the board, when building a map moved the file pointer: the card check opens every
image read-only before the Mac opens one to write, so the halt comes before anything can grow. `check_fastseek_off`
runs the pool over an `ff.c` copied without fast seek; `check_fastseek` holds that an append open, which starts at
the end, does not panic.

Measured on a Pi 4, Mac OS 9.2.2, the same kernel without and with fast seek (2026-12-12, checksums equal):

| Measurement | Without | With | Reading |
|---|---|---|---|
| Boot to "Macintosh idle", two boots each | 45.7 s, 43.9 s | 35.95 s, 35.88 s | smaller = faster |
| `tb_events` | 5.32 s, 5.30 s | 4.28 s, 4.29 s | smaller = faster |
| `f_lseek` over a whole profiled run | 11.8 s, 35,600 FAT sectors at boot | 1.9 s, 3,100 | smaller = faster |
| Timed tests, best of two | 403.7 s | 400.6 s | smaller = faster |

The map costs one walk of the chain at each open, a FAT sector per 128 clusters read one at a time: 440 sectors and
0.12 s for a 1.7 GB image. A closed file's slot therefore keeps its map, with the mount, the first cluster and the
size it belongs to, and the next open of the same file takes it back without reading the FAT. A chain changes under
an unchanged first cluster and size only when clusters are freed and taken again (a file removed and made again in
the same place), so every kept map is forgotten before anything that may free one: `f_unlink` and `f_truncate`
(wrapped in the final link, which catches the newlib glue's `unlink`, `remove` and `ftruncate`), and an `f_open` with
`FA_CREATE_ALWAYS` of a file of 1 MB or more. A file only shrinks through one of those, so a kept map's file stays
large enough until its map is forgotten. `check_fastseek` makes a file again at the same first cluster with the same
size in another number of pieces after each of the three, and also behind their back with FatFs's own `f_unlink`,
where the stale map is taken: the case is real, and with the forget removed three checks fail.

### The card check, step by step

Read from the Pi's timestamped serial log, Mac OS 9.2.2 as the startup volume, six volumes on the card
(2026-12-12, kernel `261211-0d20b33`):

| Step | Who | Time | What costs |
|---|---|---|---|
| Inventory for the chooser | `GatherVolumes` → `HfsInventory` (firmware) | 1.0 s | 3–4 opens per image, each building its link map |
| ROM identification | `CardRomOfKind` → `RomIdentify` (firmware) | 5.6 s | every ROM on the card read whole, 1 KB per card command |
| Versions for the chooser | `HfsSystemVersion` per blessed volume (firmware) | 0.6 s | the opens again |
| Holding for Option | firmware | 2.0 s | on purpose |
| Inventory, clock, repair, boot volume | `CardInventory`, `CardPrepareVolumes` (engine) | 1.1 s | the opens again |

The HFS side is cheap: file and folder counts come from the MDB, and the System file is found in the blessed folder
alone, not by walking the catalog (`OpenSystemFile`); the six inventory lines come out within 0.05 s.

The ROMs were the cost. `RomIdentify` reads the whole file (the 68k checksum covers it) with one `fread`, but
Circle's newlib is built without `HAVE_BLKSIZE`, so a `FILE`'s buffer is `BUFSIZ`, 1 KB, and a buffered `fread` refills
it 1 KB at a time: 4,096 card commands for a 4 MB ROM, 2.2 s. A whole-file read now sets the stream unbuffered first
(`setvbuf (pFile, 0, _IONBF, 0)` in `RomIdentify`, the card check's `ReadWhole` and both engines' `MacROMLoad`), and
newlib hands the whole request to one `f_read`, which FatFs reads a cluster at a time. The NK2 Trampoline's cached ROM
(2.5 MB, `trampoline_load` in `open_firmware.cpp`, macemu `0050`) is read the same way since 2026-12-13; buffered it
cost 1.1 s at each 9.x start.

Measured on a Pi 4 on the same card, Mac OS 9.2.2, four boots of each kernel in turns (2026-12-13, kernels
`261213-6af05c3` without and with the two changes; median, and the spread over the four boots):

| Step | Without | With | Reading |
|---|---|---|---|
| Firmware, first open to the chooser | 7.72 s (7.06–8.49) | 2.07 s (2.06–2.10) | smaller = faster |
| Engine, switch to the last inventory line | 1.23 s | 0.64 s | smaller = faster |
| NK2's cached ROM, boot volume to "ROM:" | 1.58 s (1.41–1.78) | 0.44 s | smaller = faster |
| Boot to "Macintosh idle" | 36.83 s (35.86–38.19) | 29.49 s (29.41–29.54) | smaller = faster |

7.3 s of a 37 s start, a fifth. In the fixed kernel 46 of the 77 opens take their map back; the spread of the old one
came from the 1 KB reads, which the card serves at an uneven pace.

### CD images

**A CD image is partition 1, a disk image partition 0**, and libhfs refuses the wrong one outright ("not a
Macintosh HFS volume" one way, "invalid partition map" the other); `MountReadOnly()` tries both. A Toast image's
driver descriptor announces 2,048-byte blocks while its partition map is written at 512: the emulator reads it only
because `find_hfs_partition()` assumes 512 throughout (`cdrom.cpp:194`, `disk.cpp:120`), and a reader trusting the
descriptor finds nothing. Verified on a Mac OS 8.6 install CD whose HFS volume starts at byte 170,496 = block
333 × 512.

### Proving it: `run-test.sh`

`scripts/run-test.sh [seconds] [image]` runs the guest headless **on a copy** of the card — not to look away from
damage but to see it: from a known-good copy, whatever is found was caused by that run. It ends the guest with
**SIGKILL** (SIGTERM would let QEMU flush), boots the card again with `/repair-only` so `HfsRepair` runs, and judges
the volume **after** the repair, reading which volume from the `Boot volume:` log line. It reports the bytes the
guest wrote, so a green verdict cannot come from a run that exercised nothing, and INCONCLUSIVE when no volume is
named or the Mac never logged `Macintosh idle` (both engines log it; a System with no idle patch is said so). A
failing copy is kept. Given an image (`qemu/sd-contents/boot71.img`), it builds its own throwaway card;
`OKAPIA_ENGINE=powerpc` starts that image on the PowerPC engine.

The structure is judged by a full check whose findings are compared with the same check of the volume before the
run: `tests/host/hfs_check` for HFS standard, a full `fsck_hfs -n` for HFS+. `hfs_check` reads the volume through
libhfs and checks both B-trees (layout, leaf chain, key order, index, node map), the catalog (IDs, threads,
parents, valences, the next catalog ID) and the allocation (every fork's extents against its lengths, overlaps, the
volume bitmap); `check_hfs_check` damages a volume one way at a time and expects each finding. Mac OS leaves
non-zero reserved catalog fields and unerased freed B-tree nodes on healthy volumes, which `fsck_hfs` reports.
The MDB's file and folder counts (`drFilCnt`, `drDirCnt`, `drNmRtDirs`), which libhfs's scavenge does not recount,
are reported as minor and do not fail the verdict; a stale next catalog ID (`drNxtCNID`) always does. A volume
nothing could check (a checker that crashed, an MFS volume) is INCONCLUSIVE, never OK. In use means
drAtrb bit 8 clear **or bit 11 set**: Mac OS 7.6 and later set bit 11 on the boot volume while mounted and leave bit 8
alone. A volume left in use that nothing scavenged fails the verdict; bit 11 still set after the scavenge, with
nothing structural, passes it, since Mac OS clears it itself (below). An HFS+ volume is judged by its own header's
attributes, found behind the wrapper as `PlusVolumeHeader()` finds it (the wrapper's drAtrb, `8200`, says nothing about
the session); `HfsRepair` leaves it in use by design ([HFS+ volumes](#hfs-volumes)), so in use after the repair
passes when `fsck_hfs` finds nothing new — Mac OS checks it at mount. Before 2026-12-07 the script read the wrapper
and failed every HFS+ volume (Mac OS 8.6 under QEMU). Until
2026-11-28 the check was `fsck_hfs -q`, which reads the clean flag and nothing else, so the earlier "verified on
System 7.1 and 7.6" said only that bit 8 was set.

### HFS+ volumes

**libhfs reads HFS only.** The Mac OS 8.5 installer formats in HFS+ by default, inside an HFS *wrapper* (TN1150):
a small HFS volume holding a stub System, a text file and, as a spared-blocks extent, the HFS+ volume
(`drEmbedSigWord` `H+`, `drEmbedExtent`). libhfs mounts the wrapper and sees only that; a bare HFS+ volume it refuses.
So the one thing read from HFS+ — the blessed folder's `Mac OS ROM` for the PowerPC engine — is parsed by hand,
read-only, through `Sys_read` (`hfs_volume_okapia.cpp:1005`, `PlusOpen`): the volume found as Basilisk finds it
(`FindVolumeStart`), the wrapper followed, then the volume header's `finderInfo[0]` (the blessed folder), the
catalog B-tree descended to that folder's thread record and walked along the leaves while the parent stays the
folder, and the extents overflow B-tree for a catalog or file past eight extents. Searching for the thread record
(parent = folder, empty name) needs no Unicode name comparison, since the empty name sorts first. Every offset and
length taken from the disk is bounded before use: a damaged volume gives no ROM, never a fault. Names come back
ASCII, combining marks dropped (HFS+ stores `é` as `e` + U+0301).

`HfsReadRomFile` and `HfsRomFileName` try libhfs first and fall back to this reader when the HFS view has no
`tbxi` or does not mount. `HfsRomFileName` also gives the file's version: its resource fork's `'vers'` 1, parsed by
the same code that reads the System's (`FindResource`, over `TResFork`: a libhfs file or an HFS+ fork). A resource
fork past eight extents has overflow records of its own, keyed by fork type `0xFF` (`TPlusFork::nForkType`). Tested on the host against volumes built to TN1150 at test time
(`tests/host/hfsplus_image.cpp`: bare, in a partition map, in a libhfs-made wrapper, a three-level catalog, forks in
twenty extents, fixed index keys, damaged volumes, a thousand random corruptions, once under AddressSanitizer), and
on a real Mac OS 8.5 install: its `Mac OS ROM` 1.1.2, 1,901,826 bytes, byte-identical to what macOS's own HFS+
driver reads (2026-12-03).

**The startup check reads the HFS+ volume, not its wrapper.** Mac OS never mounts the wrapper, so its MDB stays at
`drAtrb` `8200` (software-locked, spared blocks, never "unmounted"). Until 2026-12-03 `HfsInspect` therefore
reported every HFS+ volume in use at every start, and `HfsRepair` scavenged the wrapper (measured on a copy: its
bitmap untouched, `drLsMod` and `drWrCnt` rewritten), the HFS+ volume itself unchecked; the menu showed it "0 MB
free · in use". Now `PlusVolumeHeader` follows `drEmbedSigWord` `H+` to the HFS+ volume header, and:

- **clean** is its `attributes` bit 8 (`kHFSVolumeUnmountedBit`) without bit 11 (`kHFSBootVolumeInconsistentBit`,
  set on the boot volume while Mac OS 8.5+ has it mounted) — `PlusIsClean`;
- **size, free space and counts** in `HfsDescribe` are its `totalBlocks`, `freeBlocks`, `fileCount` and
  `folderCount`; the name and blessed folder stay the wrapper's (the installer gives both the same name);
- **`HfsRepair` writes nothing**: the scavenge knows HFS only and would repair the wrapper. A dirty HFS+ volume
  reaches Mac OS still marked in use, which is never marked clean here.

Card 4's three HFS+ installs (8.5, 9.1, 9.2.2), shut down from Special, read `0100`: clean, under wrappers at `8200`.

## Status

- [x] Raw images on the card, read and write; a SIGKILL leaves the volume structurally sound (2026-08-26)
- [x] Block-level disk trace with short-read detection, `OKAPIA_TRACE=1` (2026-08-26)
- [x] Pulled-plug investigation down to `badMDBErr` (2026-08-28)
- [x] A dirty volume handed over unrepaired starts the Mac (7.0.1, 7.5.5 and 8.1, under QEMU and on the desktop
      host), so it stays the startup volume (2026-11-26)
- [x] Volume pre-check and libhfs repair at startup; `run-test.sh` verdict after repair (2026-08-28)
- [x] Inventory, System version, bootable fallback (2026-08-29)
- [x] CD images, partition 1, Toast block size; a disc as startup volume (2026-09-09)
- [x] New empty volume from the boot menu (2026-09-09)
- [x] Repair, inventory and boot volume on the PowerPC path: `card_okapia.cpp`, called by both kernels; verified under
      QEMU on a 7.6 volume marked in use and started on SheepShaver (2026-09-15)
- [x] Images read past 2 GiB, up to FAT32's 4 GiB − 1: `patches/circle-stdlib/0002`, `check-large-volume.sh`
      (2026-09-15)
- [x] **A volume Mac OS 7.6 and later left in use is scavenged** (2026-11-28). The repair read drAtrb bit 8 only, and
      libhfs scavenged only without it, so a boot volume left at `0900` by a pulled plug (bit 11 set, bit 8 alone)
      was reported clean and handed to the Mac unscavenged, its MDB stale (counts and `drNxtCNID`). Mac OS 7.6.1
      rebuilt it at mount when measured, but the repair no longer leaves that to it: in use is bit 8 clear or bit 11
      set (`hfs_volume_okapia.cpp`), and `patches/hfsutils/0001` scavenges either. Bit 11 is left set, so Mac OS's
      own check at mount still runs and clears it at its next Shut Down; until then the volume reads in use and a
      new start scavenges it again. `check_platform` makes such a volume and fails without the patch. `run-test.sh`,
      7.6.1 on the PowerPC engine killed after 150 s: `0900` with a stale `drNxtCNID`, scavenged, only the stale
      counts left (minor), OK. On 7.5.5 (68k) the scavenge rebuilds `drNxtCNID` and leaves the counts stale too
- [ ] Repair dialog instead of a silent scavenge — tracked in [Boot menu](boot-menu.md)
- [ ] Error cases never exercised: full card, a write error from the SD layer, a read-only image, removal
      mid-write, shutdown during a write — each owes a test
- [ ] Format check at open, as BlueSCSI's `QuirksCheck.cpp` does: report a bare HFS volume where a real Mac expects a
      device image
- [ ] Rescue volume (optional now that repair works): a small System as a second `disk`, read-only
- [x] FatFs fast seek for files of 1 MB and more, leaving it before a file grows; host test (2026-12-12) —
      [Fast seek](#fast-seek-a-map-of-the-clusters-not-a-cache)
- [x] The card check profiled step by step; whole-file reads unbuffered (the NK2 cached ROM too), link maps kept
      between opens of a file; host test, `run-test.sh` OK on QEMU (2026-12-13) —
      [The card check](#the-card-check-step-by-step); on a Pi 4 the boot to idle 36.8 → 29.5 s
- [x] The kernel refuses circle-stdlib libraries built from other patches than the tree's (`libs-check`), after a Pi
      4 kernel linked a FatFs without fast seek and read every file of 1 MB or more as 0 bytes, and the board halts
      if one gets through anyway; host tests `check_lib_stamp.sh`, `check_fastseek_off`; Mac OS 8.6 from
      `/speedo-s86.dsk` on the Pi 4 rig with the fixed kernel (2026-12-13) —
      [Fast seek](#fast-seek-a-map-of-the-clusters-not-a-cache)
- [ ] `hfsck`-level checks (MDB and B-trees) before trusting a repair on a damaged volume
- [x] The `Mac OS ROM` read from HFS+ volumes, bare, partitioned or wrapped; host tests (2026-12-03)
- [x] HFS wrappers at the startup check: the HFS+ volume's own state, size and free space; no repair of the wrapper
      (2026-12-03)

### Provisioning

Goal: **try Okapia without preparing a guest disk**. The catalogue and automatic guest provisioning below are not
built. This is distinct from the desktop application's implemented workspace creation, ROM/image import and
installation of Okapia releases onto Pi cards (`src/hosts/desktop/install.h`, [Releases](../contributing/release.md)).

- [ ] An empty persistent disk created at first power-on when the card has none (Infinite Mac's "Saved HD")
- [ ] Online catalogue as a tree (System 6 / System 7 / Mac OS 8 / Mac OS 9, then versions): Circle's `CHTTPClient`
      with **HTTPS through mbed TLS** (circle-stdlib `--opt-tls`)
- [ ] Download in chunks with a manifest, resumable after a cut; `zlib` for `.gz`/`.zip` (Mac formats such as
      `.sit` are StuffIt Expander's job inside the Mac, through the [shared folder](shared-folder.md))
- [ ] Software library separate from the System, metadata only, files fetched from their original hosts
- [ ] Catalogue address configurable, feature can be disabled, **nothing rehosted**

Needs the [network](network.md). Ideas, not code, from Infinite Mac (Apache-2.0), which uses the same macemu fork.
On a Pi 3 (Ethernet over USB) downloads will be slow.

## Pitfalls

- **Never mark a volume clean ourselves.** Setting `drAtrb` bit 8 would hide real corruption; the repair runs the
  scavenge, which checks before it sets the bit.
- **Boot the case before reasoning from Mac OS behaviour.** The August refusal was taken as what any Mac does, and a
  fix built on it named a clean second disk as the startup volume while the Mac started from the dirty first one.
- **Never run two emulators on the same card.** Two QEMUs writing `qemu/sd.img` destroy the volume, and it looks like
  random corruption — most of what early boot "non-determinism" really was. `run-live.sh` refuses to start when the
  image is open; `run-test.sh` and `screenshot.sh` work on copies.
- **Killing QEMU is pulling the plug.** Before the repair existed, damage accumulated run after run until the Mac gave
  up. Check a suspect image with `dd … skip=1034 count=2`: `0100` clean, `0000` in use.
- **QEMU's drive defaults to `cache=writeback`**, which invents a durability hole hardware does not have; both run
  scripts pass `cache=writethrough`.
- **`fsck_hfs` on macOS speaks HFS standard poorly**: it called the reference image corrupt and could not repair it,
  B-tree rebuild included. On macOS 27.2.1 (`hfs-753.41.1`) every full check of an HFS standard volume ends in a trap
  before its first line (status 133), and `run-test.sh` printed "fsck says ok" over the silence until 2026-12-20;
  `-q` still answers, from the clean flag alone. HFS standard is checked with `tests/host/hfs_check` since. Disk
  First Aid inside the guest is the period-correct check, and a volume that boots is worth more.
- **A volume the file layer cannot read whole still looks repairable.** Without the `_lseek` fix, a 3 GB volume was
  found "marked in use", scavenged and "repaired and marked clean" by a kernel that could not read its second
  gigabyte. A read that fails cleanly is not harmless when the next step writes.
- **The steps a card is owed belong to the card, not to an engine.** The repair and the clock floor lived in the 68k
  kernel, and the firmware hands a PowerPC volume over before that kernel starts anything, so SheepShaver reached
  volumes unrepaired.
- **Check the baseline first.** Early readings blamed catalogue destruction on a baseline that was already corrupt.
- **A guest that reads its disk and still won't boot has a volume problem, not a driver problem.** With
  `OKAPIA_TRACE=1`: successful reads with no short reads, then a catalogue scan and a second driver init, means the
  file layer is fine.
- **Damage to a System shows as wrong fonts before it shows as a boot failure**: a 7.1 volume after a few killed
  sessions drew icon labels in a huge clipped serif face, which reads like a compositor bug. Restage the volume
  before suspecting video.
- **A test that picks its subject by guessing can go green on the wrong volume.** Both kernels log
  `Boot volume:`; the PowerPC one once did not, and `run-test.sh` printed OK on a guess.
- **A PRAM zap moves the startup disk**: the Mac falls back to the first `disk` line, which may be a System 6 volume
  that stops on "System 6.0.8 does not work with 32-bit addressing". `run-test.sh` then reports no writes — not a
  regression. Look at the screen.
- **A script that replaces a file must build beside it and move it into place.** `make-sd-image.sh` once deleted a
  working 1 GB card and wrote a truncated 64 MB one ("Disk full"). It now sizes the card from what is staged, refuses
  an explicit size that cannot hold it before touching anything, and stages into `sd.img.new`.
- **Don't read a boot failure as a code regression before rebuilding the card and looking at the screen** — that
  mistake cost two long investigations.
- **A buffered `FILE` on the Pi is a card command per KB.** Circle's newlib has no `HAVE_BLKSIZE`, so `st_blksize` is
  ignored and every buffer is `BUFSIZ`, 1 KB; a large `fread` through it ran at 2 MB/s. Read a whole file unbuffered.
- **Every large file reading 0 bytes is the libraries, not the card.** On 2026-12-13 a Pi 4 kernel built in a copy
  of the tree linked a `libfatfs.a` from 2026-12-10, before `circle-stdlib/0003`: every file of 1 MB or more read as
  0 bytes from its open (the PowerPC engine stopped at "No ROM", the console's `cat` printed nothing), while the disk
  images worked because Basilisk seeks before each read. Writable opens did not grow anything that night only because
  the card check had opened each image read-only first and the writable opens took the kept map; one more large file
  than slots would have grown an image to 4 GiB. Suspect the libraries when every `Fast seek` line says 127 pieces;
  the kernel now refuses to link them, and halts at the first large file if they get through
  ([Fast seek](#fast-seek-a-map-of-the-clusters-not-a-cache)). That night's 68k Speedometer rows ran without fast seek
  in effect: the kept map is ignored by such a FatFs, so every seek followed the FAT chain.

## Development notes

- **2026-08-28** — Pulled-plug investigation; rescue volume planned; then libhfs found to do the scavenge, and the
  rescue volume became optional.
- **2026-08-28** — BlueSCSI read: durability from the absence of cache, no knowledge of the guest file system, a
  format check rather than a power-cut guard.
- **2026-08-29** — Preferences from the card, inventory, `modelid` from the System.
- **2026-09-09** — Volumes as hard disk, read-only or CD-ROM from the boot menu; new volume.
- **2026-09-15** — Card preparation moved to `card_okapia.cpp` for both engines; volumes past 2 GiB.
- **2026-11-26** — An unrepaired dirty volume boots (7.0.1, 7.5.5, 8.1); the August refusal is not reproduced.
- **2026-12-03** — HFS+ reader for the startup volume's ROM file; the wrapper seen by the startup check.
- **2026-12-13** — Large files read as 0 bytes on the Pi bench rig: a FatFs without fast seek linked under
  `fastseek_circle.cpp`. Reproduced on the host (read-only: 0 bytes; writable: the file grows to fill the volume);
  the card's files were all at their sizes. `libs-check` and the halt in `FastSeekOpened` added.

## References

- `BasiliskII/src/disk.cpp:120`, `:161`; `cdrom.cpp:194`, `:324`; `Unix/sys_unix.cpp`
- Apple TN1150, *HFS Plus Volume Format* (volume header, B-trees, catalog and extents keys, wrapper)
- libhfs `volume.c:140`, `:241`, `:440`, `:1059`; `file.c:16`; `hfs.c:53`
- BlueSCSI v2 `BlueSCSI_disk.cpp:2740`, `QuirksCheck.cpp`
- circle-newlib `libgloss/circle/io.cpp` (`CGlueIoFatFs::LSeek`, `_lseek`), `cglueio.h`
- FatFs `ff.c` (`f_lseek` with `CREATE_LINKMAP`, `clmt_clust`), `ffconf.h` (`FF_USE_FASTSEEK`)
- [Testing and debugging](../contributing/testing-and-debugging.md)
