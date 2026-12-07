/*
 * hfs_volume_okapia.h — what Okapia knows about the volumes on the card.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef OKAPIA_HFS_VOLUME_H
#define OKAPIA_HFS_VOLUME_H

#include <stddef.h>
#include <stdio.h>

// One HFS volume found on the card. Everything but Path and bClean comes from
// libhfs's hfs_vstat(), so nothing here is a second parse of the same fields.
struct THfsVolumeInfo
{
    char          Path[64];       // as the emulator would open it, e.g. /machd76.image
    char          Name[28];       // HFS_MAX_VLEN + 1
    unsigned long TotalKB;
    unsigned long FreeKB;
    unsigned long NumFiles;
    unsigned long NumDirs;
    unsigned long Blessed;        // CNID of the System folder; non-zero means bootable
    bool          bClean;         // MDB says the volume was unmounted cleanly

    // drLsMod, the last time the Mac wrote to this volume, as Unix seconds.
    // libhfs converts it with a plain 2082844800 shift here (data.c:467): its
    // time-zone correction needs HAVE_MKTIME, which this build never defines,
    // so tzdiff stays 0. It is therefore *local* seconds, like the Mac's own
    // clock — not UTC.
    long          nLastModified;
};

// The largest drLsMod a volume can carry, $FFFFFFFF, in the same frame as
// nLastModified: 2040-02-06 06:28:15, the end of the Macintosh's 32-bit clock
// (Inside Macintosh: Operating System Utilities, "Date-Time Record").
static const long HFS_SATURATED_DATE = 2212122495L;

// How far past the kernel's build time a volume date is still believed.
static const long HFS_PLAUSIBLE_AHEAD = 10L * 366 * 24 * 60 * 60;

// Is nLastModified evidence of when the machine was last used, or a damaged
// field? Both arguments in local seconds. The saturated value is refused
// outright — it is what an all-ones field reads as — and so is anything more
// than HFS_PLAUSIBLE_AHEAD past the build, because the clock never goes back:
// one date accepted in error would hold the Macintosh there for good, while one
// refused in error only costs a clock that starts at the build time.
bool HfsDateIsPlausible (long nWhen, long nBuildLocal);

// Read the MDB and say whether the volume was unmounted cleanly. Must run
// before any mount, because mounting is what repairs the answer away.
bool HfsInspect (const char *pPath);

// Describe a volume without touching it: libhfs writes nothing when it is
// mounted read-only, scavenging included (volume.c:1059).
bool HfsDescribe (const char *pPath, THfsVolumeInfo *pInfo);

// Every HFS volume in the root of the card, in directory order. Read-only.
unsigned HfsInventory (THfsVolumeInfo *pList, unsigned nMax);

// The version of the System installed on a volume, from the 'vers' resource of
// the System file in the blessed folder.
struct THfsSystemVersion
{
    unsigned nMajor;
    unsigned nMinor;
    unsigned nBugfix;
    char     Short[32];       // as the file states it, e.g. "7.6"
    char     File[32];        // the System file's name, which is localised

    // Does the System file carry PowerPC code? True when its resource map holds
    // a 'cfrg', the code fragment resource. Measured on the two volumes staged
    // here: 7.1 has none, 7.6 has ten — and that 7.6 was installed for a 68k
    // machine, which is the whole point. From System 7.5 on Apple shipped one
    // universal System, so this says "a PowerPC could run it too", never "only
    // a PowerPC can".
    bool     bNativeCode;
};

// Read it without touching the volume. False when there is no blessed folder,
// no System file in it, or no readable 'vers' resource (before 6.0, the version
// in 'STR ' 0 instead).
//
// The System file is the one of creator 'MACS', type 'zsys' (System 7 on) or
// 'ZSYS' (System 6 and before), that holds 'boot' resources: System 6's folder
// has four ZSYS files, and MultiFinder's 'vers' says 6.0.8 too.
bool HfsSystemVersion (const char *pPath, THfsSystemVersion *pVersion);

// The "Mac OS ROM" file a New World Macintosh starts from: the data fork of the
// file of type 'tbxi' in the blessed folder, found by type because its name is
// localised. Read whole into pBuffer when it fits in nMax bytes, its name into
// pName. Returns its size, or 0 when the volume has none, cannot be read, or
// the file does not fit. Read-only, like every mount here but the repair. A
// System installed on a New World Mac carries one; one installed on an older
// Mac need not (the retail 8.1 volume staged here has none). HFS+ volumes are
// read too, bare or behind the HFS wrapper the Mac OS 8.5+ installer writes.
unsigned long HfsReadRomFile (const char *pPath, void *pBuffer, unsigned long nMax,
                              char *pName, size_t nNameSize);

// The same file's name, without reading it: what the boot menu shows beside the
// emulator. Its size, or 0 when the volume has none or cannot be read. With
// pVersion, also the short version its 'vers' 1 resource states ("1.1.2", what
// the Finder's Get Info shows), else its 'gvrs' 1, or "" when it states none.
unsigned long HfsRomFileName (const char *pPath, char *pName, size_t nNameSize,
                              char *pVersion = 0, size_t nVersionSize = 0);

// Whether the volume is MFS, the flat file system before HFS (Systems 1.x and
// 2.x on floppies), which only its signature says, $D2D7 1024 bytes in: libhfs
// does not read it. Inline, for the reason HfsSystemWants24Bit is.
static inline bool HfsIsMFS (const char *pPath)
{
    FILE *pFile = fopen (pPath, "rb");
    if (pFile == 0)
    {
        return false;
    }
    unsigned char Signature[2] = { 0, 0 };
    const bool bRead = fseek (pFile, 1024, SEEK_SET) == 0 && fread (Signature, 1, 2, pFile) == 2;
    fclose (pFile);
    return bRead && Signature[0] == 0xD2 && Signature[1] == 0xD7;
}

// Does this System start only in 24-bit mode? System 6 and earlier cannot run
// in 32-bit mode (6.0.8 says so in an alert); System 7 can do either, and
// Okapia starts it in 32-bit. False for a version that could not be read.
// Inline: hfs_volume_okapia.cpp is compiled once per engine, and a new symbol
// there would need a place in the PowerPC rename list.
static inline bool HfsSystemWants24Bit (const THfsSystemVersion *pVersion)
{
    return pVersion->nMajor != 0 && pVersion->nMajor < 7;
}

// Which emulator can boot this System — the question the boot menu has to
// answer before it can offer anything.
enum THfsSystemFlavour
{
    HfsFlavourUnreadable,   // no version to go on
    HfsFlavour68k,          // Basilisk II, and nothing to ask
    HfsFlavourPowerPC,      // SheepShaver, and nothing to ask
    HfsFlavourUniversal     // either will do, so somebody has to choose
};

// The rule, kept apart from any volume so it can be tested on its own.
//
// Two bounds, both read off the emulators' own patch lists, and one measurement
// in between:
//
//   - below 7.5.2, SheepShaver has no correctives at all
//     (SheepShaver/src/rsrc_patches.cpp names 7.5.2 as its earliest);
//   - from 8.5 up, Basilisk stops (BasiliskII/src/rsrc_patches.cpp names no
//     version above 8.1) — 8.5 is where Apple dropped the 68k machines;
//   - between the two, the System is universal in the literal sense, and
//     'cfrg' is what says the PowerPC half is actually installed.
//
// Note what this deliberately does not do: treat 'cfrg' alone as "PowerPC
// only". A native fragment proves the PowerPC half is installed and nothing
// more — Mac OS 8.6, which no 68k machine can boot, still carries some 1.5 MB
// of 68k code in its System file, 'gpch' alone being the largest resource type
// in it. So the fragment answers "could a PowerMac run this", never "must it".
THfsSystemFlavour HfsFlavourOf (const THfsSystemVersion *pVersion);

// Scavenge a volume an interrupted session left marked in use, and mark it
// clean again. This writes to the volume.
bool HfsRepair (const char *pPath);

// Write an empty HFS volume over a file that already exists and is already the
// size the volume is to be. It does not create the file and does not grow it:
// hfs_format() takes the medium's size from the file it is handed
// (v_geometry, volume.c:241), so making the file the right size is the caller's
// job — and on the card that means FatFs, which is not this layer's business.
//
// Partition 0, because that is what every image on this card is: a flat image
// with no partition map, which is what Basilisk's own find_hfs_partition()
// falls back to (disk.cpp:120).
//
// The name is the Macintosh's, not the file's. libhfs refuses one longer than
// 27 characters, one that is empty, and one containing a colon (hfs.c:53).
bool HfsFormat (const char *pPath, const char *pName);

#endif
