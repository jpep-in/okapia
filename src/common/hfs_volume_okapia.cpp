/*
 * hfs_volume_okapia.cpp — look at the volume before handing it to the Mac.
 *
 * An interrupted session leaves a volume whose Master Directory Block says it
 * is still in use. Reading the MDB ourselves costs two sector reads and puts
 * that in the log before the Mac finds it.
 *
 * The same two mount modes cover the rest of this file. Read-only, libhfs
 * writes nothing at all — not even the scavenge (volume.c:1059) — so it can
 * describe every image on the card without touching one. Read-write, mounting
 * *is* the repair. Which of the two runs is a preference, never a default this
 * file decides on its own: see docs/topics/storage.md.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"
#include "okapia_circle.h"
#include "hfs_volume_okapia.h"
#include "okapia_card.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "hfs.h"
}

#define FROM "okapia-hfs"

extern size_t Sys_read (void *fh, void *buffer, loff_t offset, size_t length);
extern void *Sys_open (const char *name, bool read_only, bool is_cdrom);
extern void Sys_close (void *fh);

// Only three things are parsed by hand here, and each has a reason.
//
// The clean/dirty bit has to be read *before* mounting, because mounting is
// what repairs it — after that the answer is gone. And the volume has to be
// located the way Basilisk locates it (find_hfs_partition, disk.cpp:120), not
// the way libhfs would, because Basilisk is what will serve it to the Mac.
// Everything else — name, geometry, counts, dates, blessed folder — comes from
// hfs_vstat() rather than being reparsed here. The third is HFS+, which libhfs
// cannot read at all: only the ROM file is taken from it (PlusRomFile, below).
enum
{
    kMDBOffset    = 1024,
    kDrAtrb       = 0x0A,       // bit 8 set = volume was unmounted cleanly
    kUnmounted    = 0x0100,
    // Bit 11, Apple's kHFSBootVolumeInconsistentBit: Mac OS 7.6 and later set
    // it on the boot volume while mounted and leave bit 8 alone, so a session
    // they did not shut down leaves 0x0900. Clean is bit 8 without bit 11.
    kInconsistent = 0x0800
};

static uint16 BE16 (const uint8 *p)  { return (uint16) ((p[0] << 8) | p[1]); }
static uint32 BE32 (const uint8 *p)
{
    return ((uint32) p[0] << 24) | ((uint32) p[1] << 16)
         | ((uint32) p[2] << 8)  |  (uint32) p[3];
}

static loff_t FindVolumeStart (void *fh)
{
    uint8 Block[512];

    for (int i = 0; i < 64; i++)
    {
        if (Sys_read (fh, Block, (loff_t) i * 512, 512) != 512)
        {
            break;
        }
        if (BE16 (Block) != 0x504D)         // 'PM'
        {
            continue;
        }
        if (strcmp ((const char *) (Block + 48), "Apple_HFS") == 0)
        {
            return (loff_t) BE32 (Block + 8) * 512;
        }
    }
    return 0;
}

// The HFS+ volume behind an HFS wrapper, or the image's own when it is bare:
// its 512-byte volume header into pHeader, and where the volume starts. False
// for a plain HFS volume and for anything else. Defined with the HFS+ reader.
static bool PlusVolumeHeader (void *fh, loff_t nStart, uint8 *pHeader, loff_t *pBase);

// An HFS+ volume header's attributes (TN1150): unmounted cleanly is bit 8, as
// in HFS; Mac OS 8.5 and later set bit 11 on the boot volume while mounted.
enum
{
    kPlusAttributes   = 0x04,
    kPlusUnmounted    = 0x0100,
    kPlusInconsistent = 0x0800,
    kPlusFileCount    = 0x20,
    kPlusBlockSize    = 0x28,
    kPlusFolderCount  = 0x24,
    kPlusTotalBlocks  = 0x2C,
    kPlusFreeBlocks   = 0x30
};

static bool PlusIsClean (const uint8 *pHeader)
{
    const uint32 nAttributes = BE32 (pHeader + kPlusAttributes);
    return (nAttributes & kPlusUnmounted) != 0 && (nAttributes & kPlusInconsistent) == 0;
}

// Read drAtrb without mounting. Returns false both for "dirty" and for "not an
// HFS volume at all"; the caller finds out which from the log, and either way
// the answer to "may the Mac boot this as it stands" is no.
//
// bQuiet is for the inventory, which asks about every file whose name looks
// like an image — on a real card that includes kernel8.img — and must not
// report a miss. A warning that fires on every boot is the one nobody reads,
// and this is the same warning that reports a genuinely unreadable volume.
static bool InspectHandle (void *fh, const char *pName, bool bQuiet)
{
    uint8 MDB[512];
    loff_t nStart = FindVolumeStart (fh);

    if (Sys_read (fh, MDB, nStart + kMDBOffset, 512) != 512)
    {
        if (!bQuiet)
        {
            CLogger::Get ()->Write (FROM, LogWarning, "%s: cannot read the MDB", pName);
        }
        return false;
    }
    if (BE16 (MDB) != 0x4244)               // 'BD'
    {
        if (!bQuiet)
        {
            CLogger::Get ()->Write (FROM, LogWarning,
                                    "%s: no HFS volume at offset %lu",
                                    pName, (unsigned long) (nStart + kMDBOffset));
        }
        return false;
    }

    // An HFS+ volume in its wrapper: Mac OS mounts the HFS+ volume and never
    // the wrapper, whose MDB therefore never says "unmounted". The answer is
    // the HFS+ volume's own.
    uint8 Plus[512];
    loff_t nPlus;
    if (PlusVolumeHeader (fh, nStart, Plus, &nPlus))
    {
        if (PlusIsClean (Plus))
        {
            return true;
        }
        if (!bQuiet)
        {
            CLogger::Get ()->Write (FROM, LogWarning,
                                    "%s: HFS+ volume marked in use (attributes %08X) — the last "
                                    "session did not shut down",
                                    pName, (unsigned) BE32 (Plus + kPlusAttributes));
        }
        return false;
    }

    const uint16 nAtrb = BE16 (MDB + kDrAtrb);
    if ((nAtrb & (kUnmounted | kInconsistent)) == kUnmounted)
    {
        return true;
    }

    if (!bQuiet)
    {
        CLogger::Get ()->Write (FROM, LogWarning,
                                "%s: marked in use (drAtrb %04X) — the last session did not "
                                "shut down",
                                pName, (unsigned) nAtrb);
    }
    return false;
}

static bool InspectPath (const char *pPath, bool bQuiet)
{
    void *fh = Sys_open (CardPath (pPath), true, false);
    if (fh == 0)
    {
        if (!bQuiet)
        {
            CLogger::Get ()->Write (FROM, LogWarning, "%s: cannot open", pPath);
        }
        return false;
    }

    bool bClean = InspectHandle (fh, pPath, bQuiet);
    Sys_close (fh);
    return bClean;
}

bool HfsInspect (const char *pPath)
{
    return InspectPath (pPath, false);
}

/*
 *  Describe a volume without touching it.
 *
 *  hfs_vstat() answers everything the firmware needs to offer a choice of
 *  System, and one field answers it exactly rather than by guesswork: blessed
 *  is the CNID the Mac itself looks up to find the System folder, so a non-zero
 *  value means the ROM will find something to start. A file name never tells
 *  you that.
 */

// Mount whatever kind of image this is, without writing to it.
//
// libhfs takes a partition number, and the two kinds of image on a card answer
// to different ones: a flat disk image is partition 0 — the whole file is the
// volume — while a CD carries an Apple partition map and its HFS volume is
// partition 1. Asking for the wrong one fails outright ("not a Macintosh HFS
// volume" one way, "invalid partition map" the other), so both are tried.
//
// Measured on a Mac OS 8.6 install CD: partition 0 refused it, partition 1
// mounted "Mac OS 8.6", 600 MB, blessed folder and all. Its driver descriptor
// announces 2048-byte blocks while its partition map is written at 512, which
// is why the emulator's own find_hfs_partition() — 512 throughout,
// cdrom.cpp:194 — reads it correctly and a stricter reader does not.
static hfsvol *MountReadOnly (const char *pPath)
{
    hfsvol *pVolume = hfs_mount (CardPath (pPath), 0, HFS_MODE_RDONLY);
    if (pVolume == 0)
    {
        pVolume = hfs_mount (CardPath (pPath), 1, HFS_MODE_RDONLY);
    }
    return pVolume;
}

bool HfsDescribe (const char *pPath, THfsVolumeInfo *pInfo)
{
    memset (pInfo, 0, sizeof *pInfo);
    snprintf (pInfo->Path, sizeof pInfo->Path, "%s", pPath);

    // Whether libhfs can mount it is what makes a file a volume, so ask that
    // first: everything else is only meaningful once it answers yes, and the
    // inventory calls this on every file whose name looks like an image.
    hfsvol *pVolume = MountReadOnly (pPath);
    if (pVolume == 0)
    {
        return false;
    }

    // The clean bit is the one field libhfs does not report, so it is read by
    // hand. Order does not matter: a read-only mount writes nothing at all,
    // the scavenge included (volume.c:1059), so the bit on the card is
    // untouched either way.
    pInfo->bClean = InspectPath (pPath, true);

    hfsvolent Ent;
    bool bOk = hfs_vstat (pVolume, &Ent) == 0;
    if (bOk)
    {
        snprintf (pInfo->Name, sizeof pInfo->Name, "%s", Ent.name);
        pInfo->TotalKB  = (unsigned long) (Ent.totbytes / 1024);
        pInfo->FreeKB   = (unsigned long) (Ent.freebytes / 1024);
        pInfo->NumFiles = (unsigned long) Ent.numfiles;
        pInfo->NumDirs  = (unsigned long) Ent.numdirs;
        pInfo->Blessed  = (unsigned long) Ent.blessed;
        pInfo->nLastModified = (long) Ent.mddate;
    }
    hfs_umount (pVolume);

    // libhfs describes the wrapper of an HFS+ volume: a few megabytes, full,
    // two files. Size, free space and counts are the HFS+ volume's; the name
    // and the blessed folder stay the wrapper's (the installer gives both
    // volumes the same name, and a wrapper is blessed when its volume is).
    void *fh = bOk ? Sys_open (CardPath (pPath), true, false) : 0;
    if (fh != 0)
    {
        uint8 Plus[512];
        loff_t nPlus;
        if (PlusVolumeHeader (fh, FindVolumeStart (fh), Plus, &nPlus))
        {
            const uint64 nBlock = BE32 (Plus + kPlusBlockSize);
            pInfo->TotalKB  = (unsigned long) (BE32 (Plus + kPlusTotalBlocks) * nBlock / 1024);
            pInfo->FreeKB   = (unsigned long) (BE32 (Plus + kPlusFreeBlocks) * nBlock / 1024);
            pInfo->NumFiles = BE32 (Plus + kPlusFileCount);
            pInfo->NumDirs  = BE32 (Plus + kPlusFolderCount);
        }
        Sys_close (fh);
    }
    return bOk;
}

/*
 *  Every HFS volume in the root of the card.
 *
 *  Extensions are only a filter to keep the ROM and the preferences file out of
 *  the way; what makes an entry a volume is that libhfs mounts it. So a disk
 *  image under any of the names the Mac world uses is found, and nothing else
 *  is reported as one.
 */

static bool LooksLikeAnImage (const char *pName)
{
    // .toast and .iso are CD images and carry a partition map rather than being
    // a bare volume; MountReadOnly() takes both kinds, so what is behind the
    // name no longer decides what may be listed.
    static const char *Suffixes[] = { ".image", ".img", ".hda", ".dsk", ".hfv",
                                      ".iso", ".toast", ".cdr", 0 };

    const char *pDot = strrchr (pName, '.');
    if (pDot == 0)
    {
        return false;
    }
    for (unsigned i = 0; Suffixes[i] != 0; i++)
    {
        if (strcasecmp (pDot, Suffixes[i]) == 0)
        {
            return true;
        }
    }
    return false;
}

unsigned HfsInventory (THfsVolumeInfo *pList, unsigned nMax)
{
    DIR *pDir = opendir (CardPath ("/"));
    if (pDir == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "Cannot read the card's root directory");
        return 0;
    }

    unsigned nFound = 0;
    struct dirent *pEntry;
    while ((pEntry = readdir (pDir)) != 0)
    {
        if (!LooksLikeAnImage (pEntry->d_name))
        {
            continue;
        }
        // Said rather than done quietly: the directory's order decides which
        // images are left out, so the volume that goes missing is a different
        // one from card to card, and nothing on the screen would say why.
        if (nFound == nMax)
        {
            CLogger::Get ()->Write (FROM, LogWarning,
                                    "More than %u images on the card: %s and any after it are not listed",
                                    nMax, pEntry->d_name);
            break;
        }

        // Built by hand rather than with snprintf: a truncated path would
        // name a different file, so a name that does not fit is skipped.
        char Path[64];
        size_t nLen = strlen (pEntry->d_name);
        if (nLen + 2 > sizeof Path)
        {
            CLogger::Get ()->Write (FROM, LogWarning, "Name too long, skipped: %s",
                                    pEntry->d_name);
            continue;
        }
        Path[0] = '/';
        memcpy (Path + 1, pEntry->d_name, nLen + 1);

        if (HfsDescribe (Path, &pList[nFound]))
        {
            nFound++;
        }
    }

    closedir (pDir);
    return nFound;
}

/*
 *  Repair a volume the last session left mounted.
 *
 *  libhfs does the work by itself: mounting a volume without HFS_ATRB_UMOUNTED,
 *  or with HFS_ATRB_BVINCONSIS (patches/hfsutils/0001), runs v_scavenge()
 *  (volume.c:440), and unmounting sets bit 8 again (volume.c:140). So a
 *  mount/unmount pair is the whole repair — the same treatment the volume
 *  would get from another System, which is what makes it bootable again.
 *  Bit 11 stays set: Mac OS clears it at its next Shut Down, and its own check
 *  at mount, more thorough than the scavenge, runs as well. Until then the
 *  volume still reads as in use, and is scavenged again at the next start.
 *
 *  This writes to the user's volume, so it refuses anything it cannot mount
 *  read-write rather than guessing (docs/topics/storage.md).
 */

bool HfsFormat (const char *pPath, const char *pName)
{
    CLogger::Get ()->Write (FROM, LogNotice, "%s: formatting as \"%s\"", pPath, pName);

    // Mode 0: no options. HFS_OPT_2048 is for media whose blocks are 2048 bytes,
    // which a file on a FAT card is not.
    if (hfs_format (CardPath (pPath), 0, 0, pName, 0, 0) < 0)
    {
        CLogger::Get ()->Write (FROM, LogError, "%s: cannot format (%s)", pPath,
                                hfs_error != 0 ? hfs_error : "no reason given");
        return false;
    }

    // Mounted straight back, read-only, and asked what it is. A format that
    // wrote something the next mount cannot read is a volume that will be found
    // broken later, by somebody who has since put files on it — so it is found
    // here instead, while the only thing at stake is an empty file.
    hfsvol *pVolume = hfs_mount (CardPath (pPath), 0, HFS_MODE_RDONLY);
    if (pVolume == 0)
    {
        CLogger::Get ()->Write (FROM, LogError,
                                "%s: formatted but will not mount (%s)", pPath,
                                hfs_error != 0 ? hfs_error : "no reason given");
        return false;
    }
    hfsvolent Ent;
    if (hfs_vstat (pVolume, &Ent) == 0)
    {
        CLogger::Get ()->Write (FROM, LogNotice, "%s: \"%s\", %lu KB free of %lu KB",
                                pPath, Ent.name,
                                (unsigned long) (Ent.freebytes / 1024),
                                (unsigned long) (Ent.totbytes / 1024));
    }
    hfs_umount (pVolume);
    return true;
}

bool HfsRepair (const char *pPath)
{
    // The scavenge knows HFS only: on an HFS+ volume it would check the wrapper
    // — which Mac OS never mounts, so it is never "in use" for a reason —
    // rewrite its MDB and leave the HFS+ volume as it was. Nothing is written;
    // the volume reaches Mac OS still marked in use, as on a real Mac.
    if (void *fh = Sys_open (CardPath (pPath), true, false))
    {
        uint8 Plus[512];
        loff_t nPlus;
        const bool bPlus = PlusVolumeHeader (fh, FindVolumeStart (fh), Plus, &nPlus);
        Sys_close (fh);
        if (bPlus)
        {
            CLogger::Get ()->Write (FROM, LogWarning,
                                    "%s: an HFS+ volume, not repaired here: Mac OS gets it still "
                                    "marked in use", pPath);
            return false;
        }
    }

    CLogger::Get ()->Write (FROM, LogNotice, "%s: repairing", pPath);

    hfsvol *pVolume = hfs_mount (CardPath (pPath), 0, HFS_MODE_RDWR);
    if (pVolume == 0)
    {
        CLogger::Get ()->Write (FROM, LogError, "%s: cannot mount for repair (%s)",
                                pPath, hfs_error != 0 ? hfs_error : "no reason given");
        return false;
    }

    // Now that libhfs holds the volume, let it describe it: no point reparsing
    // fields it already understands, and it knows the blessed folder too.
    hfsvolent Ent;
    if (hfs_vstat (pVolume, &Ent) == 0)
    {
        CLogger::Get ()->Write (FROM, LogNotice,
                                "%s: \"%s\", %lu KB free of %lu KB, %lu files, "
                                "%lu folders, System folder %lu",
                                pPath, Ent.name,
                                (unsigned long) (Ent.freebytes / 1024),
                                (unsigned long) (Ent.totbytes / 1024),
                                (unsigned long) Ent.numfiles,
                                (unsigned long) Ent.numdirs,
                                (unsigned long) Ent.blessed);
    }

    // The scavenge already happened inside hfs_mount(); unmounting is what
    // records that the volume is consistent again.
    if (hfs_umount (pVolume) < 0)
    {
        CLogger::Get ()->Write (FROM, LogError, "%s: repair did not complete (%s)",
                                pPath, hfs_error != 0 ? hfs_error : "no reason given");
        return false;
    }

#ifdef OKAPIA_HOSTED
    // libhfs wrote through the host's cache: the repair is only done once it
    // is on the medium, before the Macintosh writes on top of it.
    if (!CardSync (pPath))
    {
        CLogger::Get ()->Write (FROM, LogError, "%s: the repair did not reach the disk", pPath);
        return false;
    }
#endif
    if (InspectPath (pPath, true))
    {
        CLogger::Get ()->Write (FROM, LogNotice, "%s: repaired and marked clean", pPath);
    }
    else
    {
        // Bit 11, which the scavenge leaves to Mac OS (above)
        CLogger::Get ()->Write (FROM, LogNotice,
                                "%s: repaired, still marked inconsistent for Mac OS to check at mount",
                                pPath);
    }
    return true;
}

/*
 *  Which System is installed on a volume
 *
 *  The Mac's model id has to match the System, not the ROM: a System 7.1 with
 *  its enabler checks the machine it is running on and stops on an empty
 *  Welcome box if it is told it is a Quadra 900. So the version has to be read
 *  before the emulator starts, from the volume itself.
 *
 *  Two things make this exact rather than a guess. The System file is found by
 *  type and creator ('zsys' or 'ZSYS' / 'MACS'), not by name — the name is
 *  localised, and a French System is called "Système" — and by its 'boot'
 *  resources, which only the System file has. And the version comes from its
 *  'vers' resource, which is where the Finder's Get Info reads it too.
 *
 *  Read-only throughout: libhfs writes nothing on a volume mounted that way,
 *  hfs_setfork's truncation included (file.c:16).
 */

// Classic resource fork layout. Offsets are from the start of the fork unless
// said otherwise; every multi-byte field is big-endian.
enum
{
    kResHeaderLen   = 16,
    kResMapTypeOff  = 24,       // in the map: offset to the type list
    kRefEntryLen    = 12,
    kTypeEntryLen   = 8
};

// A resource fork, wherever it lies: a file libhfs opened (an HFS volume), or
// a fork the HFS+ reader found (its definitions are further down). The parser
// below reads both through ReadAt and never asks which.
struct TPlusVolume;
struct TPlusFork;
static bool PlusForkRead (TPlusVolume *pVol, const TPlusFork *pFork, uint64 nOffset,
                          uint8 *pBuffer, uint32 nLength);

struct TResFork
{
    hfsfile         *pFile;
    TPlusVolume     *pVol;
    const TPlusFork *pFork;
};

static bool ReadAt (const TResFork &Fork, unsigned long nOffset, void *pBuffer, unsigned long nLength)
{
    if (Fork.pFile == 0)
    {
        return Fork.pVol != 0 && nLength <= 0xFFFFFFFFul
            && PlusForkRead (Fork.pVol, Fork.pFork, nOffset, (uint8 *) pBuffer, (uint32) nLength);
    }
    if (hfs_seek (Fork.pFile, (long) nOffset, HFS_SEEK_SET) == (unsigned long) -1)
    {
        return false;
    }
    return hfs_read (Fork.pFile, pBuffer, nLength) == nLength;
}

// Locate one resource type in the map: where its reference list is, how many
// references it holds, and where the data area starts. False when the fork is
// not a resource fork, or when the type is simply not in it.
//
// Split out of FindResource because presence is a question of its own: the
// System's flavour is read from two types whose data nobody wants.
static bool FindTypeList (const TResFork &Fork, const char *pType,
                          uint32 *pnDataOff, uint32 *pnRefList, unsigned *pnRefs)
{
    uint8 Header[kResHeaderLen];
    if (!ReadAt (Fork, 0, Header, sizeof Header))
    {
        return false;
    }

    *pnDataOff = BE32 (Header);
    const uint32 nMapOff = BE32 (Header + 4);

    uint8 MapHead[4];
    if (!ReadAt (Fork, nMapOff + kResMapTypeOff, MapHead, sizeof MapHead))
    {
        return false;
    }
    const uint32 nTypeList = nMapOff + BE16 (MapHead);

    uint8 Count[2];
    if (!ReadAt (Fork, nTypeList, Count, sizeof Count))
    {
        return false;
    }
    const unsigned nTypes = (unsigned) BE16 (Count) + 1;

    for (unsigned i = 0; i < nTypes; i++)
    {
        uint8 Entry[kTypeEntryLen];
        if (!ReadAt (Fork, nTypeList + 2 + i * kTypeEntryLen, Entry, sizeof Entry))
        {
            return false;
        }
        if (memcmp (Entry, pType, 4) != 0)
        {
            continue;
        }
        *pnRefs    = (unsigned) BE16 (Entry + 4) + 1;
        *pnRefList = nTypeList + BE16 (Entry + 6);
        return true;
    }
    return false;
}

// Is there at least one resource of this type? Not the same question as
// FindResource returning non-zero: that answers with a length, and a resource
// of length zero exists just as much as any other.
static bool HasResourceType (const TResFork &Fork, const char *pType)
{
    uint32   nDataOff, nRefList;
    unsigned nRefs;
    return FindTypeList (Fork, pType, &nDataOff, &nRefList, &nRefs);
}

// Find one resource of the given type — the one numbered nWant, or with
// nWant negative the lowest id — : its length, or 0, and where its data starts
// in the fork. A libhfs file is also left positioned on that data.
static unsigned long FindResource (const TResFork &Fork, const char *pType, uint32 *pnData = 0,
                                   int nWant = -1)
{
    uint32   nDataOff, nRefList;
    unsigned nRefs;
    if (!FindTypeList (Fork, pType, &nDataOff, &nRefList, &nRefs))
    {
        return 0;
    }

    // The lowest id is the resource that describes the file itself; higher ones
    // describe the package it belongs to, which is not what we are after.
    uint32 nBest = 0;
    bool bFound  = false;
    unsigned nBestId = 0;
    for (unsigned i = 0; i < nRefs; i++)
    {
        uint8 Ref[kRefEntryLen];
        if (!ReadAt (Fork, nRefList + i * kRefEntryLen, Ref, sizeof Ref))
        {
            return 0;
        }
        const unsigned nId = (unsigned) BE16 (Ref);
        if (nWant >= 0 ? nId != (unsigned) nWant : (bFound && nId >= nBestId))
        {
            continue;
        }
        bFound   = true;
        nBestId  = nId;
        nBest    = ((uint32) Ref[5] << 16) | ((uint32) Ref[6] << 8) | (uint32) Ref[7];
    }
    if (!bFound)
    {
        return 0;
    }

    uint8 Length[4];
    if (!ReadAt (Fork, nDataOff + nBest, Length, sizeof Length))
    {
        return 0;
    }
    if (pnData != 0)
    {
        *pnData = nDataOff + nBest + 4;
    }
    return BE32 (Length);       // a libhfs file is now positioned on the data itself
}

// A 'vers' resource's short version string, "1.1.2", from what was read of it:
// BCD major, minor and bugfix in one BCD byte, stage, prerelease, region, then
// the Pascal string. Its length byte is data from the volume, so it is clamped
// to what was actually read and to the destination — in that order, because a
// short read is the case where trusting it reads someone else's bytes.
static bool VersShort (const uint8 *pVers, unsigned long nGot, char *pOut, size_t nOutSize)
{
    if (nGot < 7 || nOutSize == 0)
    {
        return false;
    }
    unsigned long nShort = pVers[6];
    if (nShort > nGot - 7)
    {
        nShort = nGot - 7;
    }
    if (nShort > nOutSize - 1)
    {
        nShort = nOutSize - 1;
    }
    memcpy (pOut, pVers + 7, nShort);
    pOut[nShort] = '\0';
    return true;
}

// A "Mac OS ROM" file's version, or "" when it states none: its 'vers' 1, the
// one the Finder's Get Info shows, else its 'gvrs' 1, laid out as a 'vers',
// else its 'vers' 2. The number is asked for, never the lowest: 9.1's file
// holds 'vers' -21202 "6.1f9", 1 "6.1" and 2 "1.1"; the 9.2.2 CD's (Mac OS CPU
// Software 4.3) has no 'vers' 1, a 'gvrs' 1 "8.8.1" and a 'vers' 2 "1.0" — the
// package's, not the ROM's, so it comes last (both read with macOS and libhfs,
// 2026-12-03). 8.6's file has nothing but a 'vers' 2 "8.6" ("Mac OS 8.6"): the
// System it came with, which still tells one file from another (2026-12-04).
static void ForkVersion (const TResFork &Fork, char *pOut, size_t nOutSize)
{
    if (pOut == 0 || nOutSize == 0)
    {
        return;
    }
    pOut[0] = '\0';
    static const struct { const char *pType; int nId; } Wanted[] = { { "vers", 1 }, { "gvrs", 1 }, { "vers", 2 } };
    for (const auto &w : Wanted)
    {
        uint32 nData = 0;
        const unsigned long nLength = FindResource (Fork, w.pType, &nData, w.nId);
        uint8 Vers[7 + 32];
        const unsigned long nWanted = nLength < sizeof Vers ? nLength : sizeof Vers;
        if (nWanted >= 7 && ReadAt (Fork, nData, Vers, nWanted)
            && VersShort (Vers, nWanted, pOut, nOutSize) && pOut[0] != '\0')
        {
            return;
        }
    }
}

// Open a file of the blessed folder by type (and creator, unless null), on the
// fork asked for (0 data, 1 resource), and report its name and that fork's
// length. Names are localised — "Système" on the volumes staged here — so files
// are found by type and never by name. Null when the volume has no blessed
// folder, no such file in it, or the fork cannot be selected.
static hfsfile *OpenBlessedFile (hfsvol *pVolume, const char *pType, const char *pCreator,
                                 int nFork, char *pName, size_t nNameSize,
                                 unsigned long *pForkSize)
{
    hfsvolent Ent;
    if (hfs_vstat (pVolume, &Ent) < 0 || Ent.blessed == 0)
    {
        return 0;
    }
    if (hfs_setcwd (pVolume, Ent.blessed) < 0)
    {
        return 0;
    }

    // ":" is libhfs for "the current directory" (volume.c, v_resolve).
    hfsdir *pDir = hfs_opendir (pVolume, ":");
    if (pDir == 0)
    {
        return 0;
    }

    hfsfile *pFile = 0;
    hfsdirent DirEnt;
    while (hfs_readdir (pDir, &DirEnt) == 0)
    {
        if (DirEnt.flags & HFS_ISDIR)
        {
            continue;
        }
        if (strcmp (DirEnt.u.file.type, pType) != 0
            || (pCreator != 0 && strcmp (DirEnt.u.file.creator, pCreator) != 0))
        {
            continue;
        }

        if (pName != 0)
        {
            snprintf (pName, nNameSize, "%s", DirEnt.name);
        }
        if (pForkSize != 0)
        {
            *pForkSize = nFork == 0 ? DirEnt.u.file.dsize : DirEnt.u.file.rsize;
        }

        pFile = hfs_open (pVolume, DirEnt.name);
        if (pFile != 0 && hfs_setfork (pFile, nFork) < 0)
        {
            hfs_close (pFile);
            pFile = 0;
        }
        break;
    }

    hfs_closedir (pDir);
    return pFile;
}

// The System file of the blessed folder, resource fork selected, and its name.
// System 7 and later type it 'zsys'; System 6 types it 'ZSYS', and so are
// Backgrounder, MultiFinder and the Scrapbook File beside it, measured on 6.0.8:
// the System file is the one with 'boot' resources (every System from 6.0.8 to
// 8.1 on hand has them, none of the others). Before 4.1 no System file has one,
// the boot code being in the boot blocks only: a second pass takes the
// ZSYS/MACS file that holds menu definitions and packages, which every System
// file has and its neighbours (Scrapbook, Note Pad, Hard Disk 20) do not. Null
// when the volume has no blessed folder, no System file in it, or no resource
// fork.
static hfsfile *OpenSystemFile (hfsvol *pVolume, char *pName, size_t nNameSize)
{
    hfsvolent Ent;
    if (hfs_vstat (pVolume, &Ent) < 0 || Ent.blessed == 0 || hfs_setcwd (pVolume, Ent.blessed) < 0)
    {
        return 0;
    }

    hfsfile *pFile = 0;
    for (int nPass = 0; nPass < 2 && pFile == 0; nPass++)
    {
        // ":" is libhfs for "the current directory" (volume.c, v_resolve).
        hfsdir *pDir = hfs_opendir (pVolume, ":");
        if (pDir == 0)
        {
            return 0;
        }
        hfsdirent DirEnt;
        while (hfs_readdir (pDir, &DirEnt) == 0)
        {
            if (DirEnt.flags & HFS_ISDIR)
            {
                continue;
            }
            if (   (   strcmp (DirEnt.u.file.type, "zsys") != 0
                    && strcmp (DirEnt.u.file.type, "ZSYS") != 0)
                || strcmp (DirEnt.u.file.creator, "MACS") != 0)
            {
                continue;
            }

            pFile = hfs_open (pVolume, DirEnt.name);
            if (pFile != 0 && hfs_setfork (pFile, 1) == 0)    // 1 = resource fork
            {
                const TResFork Fork = { pFile, 0, 0 };
                if (nPass == 0 ? HasResourceType (Fork, "boot")
                               : HasResourceType (Fork, "MDEF") && HasResourceType (Fork, "PACK"))
                {
                    if (pName != 0)
                    {
                        snprintf (pName, nNameSize, "%s", DirEnt.name);
                    }
                    break;
                }
            }
            if (pFile != 0)
            {
                hfs_close (pFile);
                pFile = 0;
            }
        }
        hfs_closedir (pDir);
    }
    return pFile;
}

/*
 *  A System before 6.0 has no 'vers': it states its version in 'STR ' 0,
 *  "Version 3.2   2-Jun-86" up to 4.0, then "Macintosh System File Version 4.1".
 *  The file's version is not the package's: System Software 1.0 carries System
 *  .97, 5.0 and 5.1 carry 4.2 and 4.3. The package's is what people know, and
 *  what 'vers' says from 6.0 on, so it is the one reported. False when the
 *  string says nothing of the kind.
 */
static bool VersionFromString (hfsfile *pFile, THfsSystemVersion *pVersion)
{
    const TResFork Fork = { pFile, 0, 0 };
    const unsigned long nLength = FindResource (Fork, "STR ", 0, 0);
    char Str[64];
    const unsigned long nWanted = nLength < sizeof Str - 1 ? nLength : sizeof Str - 1;
    const unsigned long nGot = nWanted > 0 ? hfs_read (pFile, Str, nWanted) : 0;
    if (nGot == 0 || nGot > sizeof Str - 1)
    {
        return false;
    }
    Str[nGot] = '\0';
    for (unsigned long i = 0; i + 8 < nGot; i++)
    {
        if (memcmp (Str + i, "Version ", 8) != 0)
        {
            continue;
        }
        const char *p = Str + i + 8;
        while (*p == ' ')
        {
            p++;
        }
        unsigned nMajor = 0;
        while (*p >= '0' && *p <= '9')
        {
            nMajor = nMajor * 10 + (unsigned) (*p++ - '0');
        }
        if (*p != '.' || p[1] < '0' || p[1] > '9')
        {
            return false;
        }
        unsigned nMinor = (unsigned) (p[1] - '0');
        if (nMajor == 0)
        {
            nMajor = 1;                     // .97: System Software 1.0
            nMinor = 0;
        }
        else if (nMajor == 4 && nMinor >= 2)
        {
            nMajor = 5;                     // 4.2 and 4.3: 5.0 and 5.1
            nMinor -= 2;
        }
        pVersion->nMajor  = nMajor;
        pVersion->nMinor  = nMinor;
        pVersion->nBugfix = 0;
        snprintf (pVersion->Short, sizeof pVersion->Short, "%u.%u", nMajor, nMinor);
        return true;
    }
    return false;
}

/*
 *  The ROM file on an HFS+ volume
 *
 *  The Mac OS 8.5 installer formats in HFS+ by default, and libhfs reads only
 *  HFS. An HFS+ volume normally sits inside an HFS "wrapper" (TN1150, "HFS
 *  Wrapper"), so that a Mac whose ROM knows only HFS still finds a volume: a
 *  stub System and a text file, the real System Folder in the volume embedded
 *  behind them. Mounted by libhfs, such a disk shows the wrapper and no
 *  'tbxi'; a bare HFS+ volume does not mount at all.
 *
 *  What reading one file needs is therefore parsed here by hand, read-only,
 *  through the same Sys_read the emulator serves the disk with: the volume
 *  header, the catalog B-tree searched for the blessed folder's children, and
 *  the extents overflow B-tree when the catalog or the file holds more than
 *  the eight extents a fork record carries. Layouts and offsets are TN1150's.
 *  Every number taken from the disk is checked before it is used as an offset
 *  or a length: a damaged volume gives no ROM, never a fault. The two node
 *  buffers are allocated for the call and freed with it; this runs at startup
 *  and in the boot menu, never in the emulation loop.
 */
enum
{
    kHfsSignature    = 0x4244,      // 'BD', the wrapper's MDB
    kMdbAlBlkSiz     = 0x14,        // in it: allocation block size
    kMdbAlBlSt       = 0x1C,        //   first allocation block, in 512-byte sectors
    kMdbEmbedSig     = 0x7C,        //   signature of the embedded volume
    kMdbEmbedExtent  = 0x7E,        //   where it is, in allocation blocks

    kPlusSignature   = 0x482B,      // 'H+', the volume header
    kPlusFinderInfo  = 0x50,        //   finderInfo[0]: the blessed System Folder
    kPlusExtentsFork = 0xC0,
    kPlusCatalogFork = 0x110,
    kForkExtents     = 16,          // in an HFSPlusForkData: eight (start, count)
    kForkExtentsLen  = 64,

    kExtentsFileID   = 3,
    kCatalogFileID   = 4,

    kNodeDescLen     = 14,          // BTNodeDescriptor
    kNodeKind        = 8,
    kNodeRecords     = 10,
    kIndexNode       = 0x00,
    kHeaderNode      = 0x01,
    kLeafNode        = 0xFF,        // -1
    kHdrRootNode     = 2,           // in the header record, after the descriptor
    kHdrNodeSize     = 18,
    kHdrMaxKeyLength = 20,
    kHdrTotalNodes   = 22,
    kHdrAttributes   = 38,
    kVariableIndexKeys = 0x4,       // kBTVariableIndexKeysMask
    kMaxTreeDepth    = 16,          // treeDepth is a byte; a real catalog is under 10

    kFileRecord      = 2,           // HFSPlusCatalogFile, recordType
    kFileRecordLen   = 248,
    kFileID          = 8,
    kFileType        = 48,          // userInfo.fdType
    kFileDataFork    = 88,
    kFileResourceFork = 168,        // after the data fork's 80-byte HFSPlusForkData
    kDataForkType    = 0x00,        // HFSPlusExtentKey.forkType
    kResourceForkType = 0xFF
};

static uint64 BE64 (const uint8 *p)
{
    return ((uint64) BE32 (p) << 32) | BE32 (p + 4);
}

static bool IsPowerOfTwo (uint32 n, uint32 nMin, uint32 nMax)
{
    return n >= nMin && n <= nMax && (n & (n - 1)) == 0;
}

// One fork of one file: its length, and its first eight extents as the disk
// has them (big-endian start block and block count, in allocation blocks).
struct TPlusFork
{
    uint64 nSize;
    uint32 nFileID;
    uint8  nForkType;               // data or resource: the overflow file keys on it
    uint8  Extents[kForkExtentsLen];
};

struct TPlusTree
{
    TPlusFork Fork;
    uint8    *pNode;                // one node, nNodeSize bytes
    uint32    nNodeSize;
    uint32    nRoot;
    uint32    nNodes;               // totalNodes, or what the fork holds if fewer
    uint32    nIndexKeySpan;        // key bytes before an index record's pointer, when fixed
    bool      bVariableIndexKeys;
};

struct TPlusVolume
{
    void     *fh;
    loff_t    nBase;                // byte offset of the HFS+ volume in the image
    uint32    nBlockSize;
    uint32    nBlessed;
    TPlusTree Extents;
    TPlusTree Catalog;
};

static void PlusForkOf (const uint8 *pForkData, uint32 nFileID, TPlusFork *pFork,
                        uint8 nForkType = kDataForkType)
{
    pFork->nSize     = BE64 (pForkData);
    pFork->nFileID   = nFileID;
    pFork->nForkType = nForkType;
    memcpy (pFork->Extents, pForkData + kForkExtents, kForkExtentsLen);
}

static bool PlusFindOverflow (TPlusVolume *pVol, const TPlusFork *pFork, uint32 nStart, uint8 *pExtents);

// nLength bytes at nOffset in a fork, across as many extents as it takes. The
// first eight come with the fork; each further eight are an extents overflow
// record keyed by the fork block they start at.
static bool PlusForkRead (TPlusVolume *pVol, const TPlusFork *pFork, uint64 nOffset,
                          uint8 *pBuffer, uint32 nLength)
{
    if (nOffset > pFork->nSize || nLength > pFork->nSize - nOffset)
    {
        return false;
    }

    uint8  Extents[kForkExtentsLen];
    uint32 nFirst = 0;              // the fork block Extents[0] starts at
    memcpy (Extents, pFork->Extents, sizeof Extents);

    // A fork of 2^32 blocks is the format's own limit, so this many records of
    // eight is more than any volume holds.
    for (unsigned nGuard = 0; nLength > 0 && nGuard < 1u << 20; nGuard++)
    {
        const uint64 nBlock = nOffset / pVol->nBlockSize;
        if (nBlock < nFirst)
        {
            nFirst = 0;
            memcpy (Extents, pFork->Extents, sizeof Extents);
        }

        uint32 nCovered = nFirst;
        int    nFound   = -1;
        for (int e = 0; e < 8; e++)
        {
            const uint32 nCount = BE32 (Extents + 8 * e + 4);
            if (nCount == 0)
            {
                return false;       // a hole: the fork is shorter than it says
            }
            if (nBlock < (uint64) nCovered + nCount)
            {
                nFound = e;
                break;
            }
            nCovered += nCount;
        }

        if (nFound < 0)
        {
            if (!PlusFindOverflow (pVol, pFork, nCovered, Extents))
            {
                return false;
            }
            nFirst = nCovered;
            continue;
        }

        const uint32 nStart = BE32 (Extents + 8 * nFound);
        const uint32 nCount = BE32 (Extents + 8 * nFound + 4);
        const uint64 nInto  = nOffset % pVol->nBlockSize;
        const uint64 nLeft  = ((uint64) nCovered + nCount - nBlock) * pVol->nBlockSize - nInto;
        const uint32 nChunk = nLength < nLeft ? nLength : (uint32) nLeft;
        const loff_t nWhere = pVol->nBase
                            + (loff_t) ((uint64) nStart + (nBlock - nCovered)) * pVol->nBlockSize
                            + (loff_t) nInto;

        if (Sys_read (pVol->fh, pBuffer, nWhere, nChunk) != nChunk)
        {
            return false;
        }
        pBuffer += nChunk;
        nOffset += nChunk;
        nLength -= nChunk;
    }
    return nLength == 0;
}

static bool PlusReadNode (TPlusVolume *pVol, TPlusTree *pTree, uint32 nNode)
{
    return nNode < pTree->nNodes
        && PlusForkRead (pVol, &pTree->Fork, (uint64) nNode * pTree->nNodeSize, pTree->pNode, pTree->nNodeSize);
}

// Record nRecord of the node in pTree->pNode: where it starts (its key's length
// field), and how long the whole record is. False when the node's offsets do not
// hold together: each record lies between the descriptor and the offset table,
// after the one before it.
static bool PlusRecord (const TPlusTree *pTree, unsigned nRecord, const uint8 **ppRecord, unsigned *pnLength)
{
    const uint8   *pNode    = pTree->pNode;
    const unsigned nRecords = BE16 (pNode + kNodeRecords);
    const unsigned nTable   = pTree->nNodeSize - 2 * (nRecords + 1);
    if (nRecord >= nRecords || 2 * (nRecords + 1) > pTree->nNodeSize - kNodeDescLen)
    {
        return false;
    }

    const unsigned nFrom = BE16 (pNode + pTree->nNodeSize - 2 * (nRecord + 1));
    const unsigned nTo   = BE16 (pNode + pTree->nNodeSize - 2 * (nRecord + 2));
    if (nFrom < kNodeDescLen || nTo <= nFrom || nTo > nTable)
    {
        return false;
    }
    *ppRecord = pNode + nFrom;
    *pnLength = nTo - nFrom;
    return true;
}

// The bytes a record's key takes, length field included, rounded to even as
// the record's data starts on a word. 0 when the key overruns the record.
static unsigned PlusKeySpan (const uint8 *pRecord, unsigned nLength)
{
    if (nLength < 2)
    {
        return 0;
    }
    const unsigned nSpan = (2 + BE16 (pRecord) + 1) & ~1u;
    return nSpan <= nLength ? nSpan : 0;
}

// Compare a record's key with the one wanted: negative, zero, positive as the
// key sorts before, equal to, or after it.
typedef int (*TPlusCompare) (const uint8 *pKey, unsigned nSpan, const void *pWanted);

// Descend from the root to the leaf where the key wanted belongs: at each index
// node, the child of the last record whose key is not after it (the first, when
// all are). The leaf is left in pTree->pNode.
static bool PlusFindLeaf (TPlusVolume *pVol, TPlusTree *pTree, TPlusCompare Compare, const void *pWanted)
{
    uint32 nNode = pTree->nRoot;
    for (int nDepth = 0; nDepth < kMaxTreeDepth; nDepth++)
    {
        if (!PlusReadNode (pVol, pTree, nNode))
        {
            return false;
        }
        const uint8 nKind = pTree->pNode[kNodeKind];
        if (nKind == kLeafNode)
        {
            return true;
        }
        if (nKind != kIndexNode)
        {
            return false;
        }

        const unsigned nRecords = BE16 (pTree->pNode + kNodeRecords);
        bool bChild = false;
        for (unsigned r = 0; r < nRecords; r++)
        {
            const uint8 *pRecord;
            unsigned     nLength, nSpan;
            if (!PlusRecord (pTree, r, &pRecord, &nLength) || (nSpan = PlusKeySpan (pRecord, nLength)) == 0)
            {
                return false;
            }
            if (bChild && Compare (pRecord, nSpan, pWanted) > 0)
            {
                break;
            }
            const unsigned nPointer = pTree->bVariableIndexKeys ? nSpan : pTree->nIndexKeySpan;
            if (nPointer + 4 > nLength)
            {
                return false;
            }
            nNode  = BE32 (pRecord + nPointer);
            bChild = true;
        }
        if (!bChild)
        {
            return false;
        }
    }
    return false;
}

// Extents overflow keys: fork type, file, first fork block (TN1150,
// HFSPlusExtentKey), compared in that order.
struct TPlusExtentKey
{
    uint8  nForkType;
    uint32 nFileID;
    uint32 nStart;
};

static int PlusCompareExtent (const uint8 *pKey, unsigned nSpan, const void *pWanted)
{
    const TPlusExtentKey *pW = (const TPlusExtentKey *) pWanted;
    if (nSpan < 12)
    {
        return 1;
    }
    if (pKey[2] != pW->nForkType)
    {
        return pKey[2] < pW->nForkType ? -1 : 1;
    }
    if (BE32 (pKey + 4) != pW->nFileID)
    {
        return BE32 (pKey + 4) < pW->nFileID ? -1 : 1;
    }
    if (BE32 (pKey + 8) != pW->nStart)
    {
        return BE32 (pKey + 8) < pW->nStart ? -1 : 1;
    }
    return 0;
}

// The fork's eight extents that start at fork block nStart. The extents
// file has none of its own (TN1150): its fork record is all of it.
static bool PlusFindOverflow (TPlusVolume *pVol, const TPlusFork *pFork, uint32 nStart, uint8 *pExtents)
{
    if (pFork->nFileID == kExtentsFileID || pVol->Extents.pNode == 0)
    {
        return false;
    }
    const TPlusExtentKey Wanted = { pFork->nForkType, pFork->nFileID, nStart };
    if (!PlusFindLeaf (pVol, &pVol->Extents, PlusCompareExtent, &Wanted))
    {
        return false;
    }

    const unsigned nRecords = BE16 (pVol->Extents.pNode + kNodeRecords);
    for (unsigned r = 0; r < nRecords; r++)
    {
        const uint8 *pRecord;
        unsigned     nLength, nSpan;
        if (!PlusRecord (&pVol->Extents, r, &pRecord, &nLength) || (nSpan = PlusKeySpan (pRecord, nLength)) == 0)
        {
            return false;
        }
        if (PlusCompareExtent (pRecord, nSpan, &Wanted) == 0 && nLength - nSpan >= kForkExtentsLen)
        {
            memcpy (pExtents, pRecord + nSpan, kForkExtentsLen);
            return true;
        }
    }
    return false;
}

// Catalog keys sort by parent folder, then by name. A folder's thread record
// has the folder itself as parent and an empty name, so it sorts first among
// that folder's children: searching for it finds the leaf where they begin,
// with no Unicode name comparison to get right.
static int PlusCompareFolder (const uint8 *pKey, unsigned nSpan, const void *pWanted)
{
    const uint32 nFolder = *(const uint32 *) pWanted;
    if (nSpan < 8)
    {
        return 1;
    }
    const uint32 nParent = BE32 (pKey + 2);
    if (nParent != nFolder)
    {
        return nParent < nFolder ? -1 : 1;
    }
    return BE16 (pKey + 6) == 0 ? 0 : 1;
}

static bool PlusOpenTree (TPlusVolume *pVol, TPlusTree *pTree)
{
    uint8 Header[512];              // the smallest node there is
    if (!PlusForkRead (pVol, &pTree->Fork, 0, Header, sizeof Header) || Header[kNodeKind] != kHeaderNode)
    {
        return false;
    }
    const uint8 *pRec = Header + kNodeDescLen;
    pTree->nNodeSize = BE16 (pRec + kHdrNodeSize);
    if (!IsPowerOfTwo (pTree->nNodeSize, 512, 32768))
    {
        return false;
    }
    pTree->nRoot  = BE32 (pRec + kHdrRootNode);
    pTree->nNodes = BE32 (pRec + kHdrTotalNodes);
    if (pTree->nNodes > pTree->Fork.nSize / pTree->nNodeSize)
    {
        pTree->nNodes = (uint32) (pTree->Fork.nSize / pTree->nNodeSize);
    }
    pTree->nIndexKeySpan      = (2 + BE16 (pRec + kHdrMaxKeyLength) + 1) & ~1u;
    pTree->bVariableIndexKeys = (BE32 (pRec + kHdrAttributes) & kVariableIndexKeys) != 0;
    pTree->pNode = (uint8 *) malloc (pTree->nNodeSize);
    return pTree->pNode != 0;
}

static bool PlusVolumeHeader (void *fh, loff_t nStart, uint8 *pHeader, loff_t *pBase)
{
    *pBase = nStart;
    if (Sys_read (fh, pHeader, nStart + kMDBOffset, 512) != 512)
    {
        return false;
    }
    if (BE16 (pHeader) == kHfsSignature && BE16 (pHeader + kMdbEmbedSig) == kPlusSignature)
    {
        *pBase += (loff_t) BE16 (pHeader + kMdbAlBlSt) * 512
                + (loff_t) BE16 (pHeader + kMdbEmbedExtent) * BE32 (pHeader + kMdbAlBlkSiz);
        if (Sys_read (fh, pHeader, *pBase + kMDBOffset, 512) != 512)
        {
            return false;
        }
    }
    return BE16 (pHeader) == kPlusSignature;
}

static void PlusClose (TPlusVolume *pVol)
{
    free (pVol->Extents.pNode);
    free (pVol->Catalog.pNode);
    if (pVol->fh != 0)
    {
        Sys_close (pVol->fh);
    }
}

// Find the HFS+ volume — in the image, in its Apple_HFS partition, or behind an
// HFS wrapper — and open its two B-trees. False, silently, for anything that is
// not an HFS+ volume with a blessed folder: that is most volumes, and no error.
static bool PlusOpen (TPlusVolume *pVol, const char *pPath)
{
    memset (pVol, 0, sizeof *pVol);
    pVol->fh = Sys_open (CardPath (pPath), true, false);
    if (pVol->fh == 0)
    {
        return false;
    }

    uint8 Block[512];
    if (!PlusVolumeHeader (pVol->fh, FindVolumeStart (pVol->fh), Block, &pVol->nBase))
    {
        return false;
    }

    pVol->nBlockSize = BE32 (Block + kPlusBlockSize);
    pVol->nBlessed   = BE32 (Block + kPlusFinderInfo);
    if (!IsPowerOfTwo (pVol->nBlockSize, 512, 1u << 20) || pVol->nBlessed == 0)
    {
        return false;
    }
    PlusForkOf (Block + kPlusExtentsFork, kExtentsFileID, &pVol->Extents.Fork);
    PlusForkOf (Block + kPlusCatalogFork, kCatalogFileID, &pVol->Catalog.Fork);

    // Without the extents file only a fragmented catalog or file is out of reach.
    if (!PlusOpenTree (pVol, &pVol->Extents))
    {
        free (pVol->Extents.pNode);
        pVol->Extents.pNode = 0;
    }
    return PlusOpenTree (pVol, &pVol->Catalog);
}

// HFS+ names are UTF-16, decomposed (TN1150, "Unicode Subtleties"): an accented
// letter is its base letter and a combining mark. The menu shows MacRoman, as
// libhfs gives HFS names; ASCII is kept, a combining mark dropped ("é" reads
// "e"), and anything else becomes '?'.
static void PlusName (const uint8 *pUnicode, unsigned nChars, char *pName, size_t nNameSize)
{
    size_t nOut = 0;
    for (unsigned i = 0; i < nChars && nOut + 1 < nNameSize; i++)
    {
        const unsigned c = BE16 (pUnicode + 2 * i);
        if (c >= 0x0300 && c <= 0x036F)
        {
            continue;
        }
        pName[nOut++] = c >= 0x20 && c < 0x7F ? (char) c : '?';
    }
    pName[nOut] = '\0';
}

// The 'tbxi' of an HFS+ volume's blessed folder: its data fork into pFile, its
// resource fork into pResource, its name into pName. 1 found, 0 none, -1 the
// catalog could not be read.
static int PlusFindRomFile (TPlusVolume *pVol, TPlusFork *pFile, TPlusFork *pResource,
                            char *pName, size_t nNameSize)
{
    TPlusTree *pTree = &pVol->Catalog;
    if (!PlusFindLeaf (pVol, pTree, PlusCompareFolder, &pVol->nBlessed))
    {
        return -1;
    }

    // The folder's children follow its thread record, over as many leaves as
    // they fill; the walk ends at the first record of another folder.
    for (uint32 nVisited = 0; nVisited < pTree->nNodes; nVisited++)
    {
        const unsigned nRecords = BE16 (pTree->pNode + kNodeRecords);
        for (unsigned r = 0; r < nRecords; r++)
        {
            const uint8 *pRecord;
            unsigned     nLength, nSpan;
            if (!PlusRecord (pTree, r, &pRecord, &nLength) || (nSpan = PlusKeySpan (pRecord, nLength)) < 8)
            {
                return -1;
            }
            const uint32 nParent = BE32 (pRecord + 2);
            if (nParent < pVol->nBlessed)
            {
                continue;
            }
            if (nParent > pVol->nBlessed)
            {
                return 0;
            }

            const uint8 *pData = pRecord + nSpan;
            if (nLength - nSpan < kFileRecordLen || BE16 (pData) != kFileRecord
                || memcmp (pData + kFileType, "tbxi", 4) != 0)
            {
                continue;
            }
            const unsigned nChars = BE16 (pRecord + 6);
            if (8 + 2 * nChars > nSpan)
            {
                return -1;
            }
            PlusForkOf (pData + kFileDataFork, BE32 (pData + kFileID), pFile);
            PlusForkOf (pData + kFileResourceFork, BE32 (pData + kFileID), pResource,
                        kResourceForkType);
            if (pName != 0 && nNameSize > 0)
            {
                PlusName (pRecord + 8, nChars, pName, nNameSize);
            }
            return 1;
        }

        const uint32 nNext = BE32 (pTree->pNode);       // fLink
        if (nNext == 0)
        {
            return 0;
        }
        if (!PlusReadNode (pVol, pTree, nNext) || pTree->pNode[kNodeKind] != kLeafNode)
        {
            return -1;
        }
    }
    return -1;
}

// HfsReadRomFile and HfsRomFileName on an HFS+ volume. With pBuffer null, only
// the name, the size and the version (when pVersion is given); otherwise the
// file read whole, or 0.
static unsigned long PlusRomFile (const char *pPath, void *pBuffer, unsigned long nMax,
                                  char *pName, size_t nNameSize,
                                  char *pVersion = 0, size_t nVersionSize = 0)
{
    TPlusVolume Vol;
    TPlusFork   File, Resource;
    unsigned long nGot = 0;
    int nFound = 0;

    if (PlusOpen (&Vol, pPath))
    {
        nFound = PlusFindRomFile (&Vol, &File, &Resource, pName, nNameSize);
    }
    else if (Vol.nBlessed != 0)
    {
        nFound = -1;                // an HFS+ volume with a System, unreadable
    }

    if (nFound < 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "%s: the HFS+ catalog cannot be read", pPath);
    }
    else if (nFound > 0 && pBuffer == 0)
    {
        nGot = (unsigned long) File.nSize;
        if (pVersion != 0 && Resource.nSize > 0)
        {
            const TResFork Fork = { 0, &Vol, &Resource };
            ForkVersion (Fork, pVersion, nVersionSize);
        }
    }
    else if (nFound > 0)
    {
        if (File.nSize > 0 && File.nSize <= nMax)
        {
            if (PlusForkRead (&Vol, &File, 0, (uint8 *) pBuffer, (uint32) File.nSize))
            {
                nGot = (unsigned long) File.nSize;
            }
            else
            {
                CLogger::Get ()->Write (FROM, LogWarning, "%s: \"%s\" cannot be read whole",
                                        pPath, pName != 0 ? pName : "tbxi");
            }
        }
        else
        {
            CLogger::Get ()->Write (FROM, LogWarning, "%s: \"%s\" is %llu bytes, more than the %lu a ROM file can be",
                                    pPath, pName != 0 ? pName : "tbxi", (unsigned long long) File.nSize, nMax);
        }
    }

    PlusClose (&Vol);
    return nGot;
}

unsigned long HfsReadRomFile (const char *pPath, void *pBuffer, unsigned long nMax,
                              char *pName, size_t nNameSize)
{
    if (pName != 0 && nNameSize > 0)
    {
        pName[0] = '\0';
    }

    // libhfs first: a plain HFS volume, or the wrapper of an HFS+ one. A
    // volume libhfs cannot mount may still be HFS+ without a wrapper.
    hfsvol *pVolume = MountReadOnly (pPath);
    if (pVolume == 0)
    {
        return PlusRomFile (pPath, pBuffer, nMax, pName, nNameSize);
    }

    // Type 'tbxi', creator 'chrp' on every file Apple shipped; the creator is
    // not asked for, since the type alone is what Open Firmware looks for
    // (its boot-command loads the blessed folder's first 'tbxi').
    unsigned long nSize = 0, nGot = 0;
    hfsfile *pFile = OpenBlessedFile (pVolume, "tbxi", 0, 0, pName, nNameSize, &nSize);
    if (pFile != 0)
    {
        if (nSize > 0 && nSize <= nMax)
        {
            nGot = (unsigned long) hfs_read (pFile, pBuffer, nSize);
        }
        else
        {
            CLogger::Get ()->Write (FROM, LogWarning, "%s: \"%s\" is %lu bytes, more than the %lu a ROM file can be",
                                    pPath, pName != 0 ? pName : "tbxi", nSize, nMax);
        }
        hfs_close (pFile);
    }
    hfs_umount (pVolume);

    // None in the HFS view: an HFS wrapper shows only its stub System.
    if (pFile == 0)
    {
        return PlusRomFile (pPath, pBuffer, nMax, pName, nNameSize);
    }
    // A short read is a damaged volume or file: nothing half-read is handed on.
    return nGot == nSize ? nGot : 0;
}

unsigned long HfsRomFileName (const char *pPath, char *pName, size_t nNameSize,
                              char *pVersion, size_t nVersionSize)
{
    if (pName != 0 && nNameSize > 0)
    {
        pName[0] = '\0';
    }
    if (pVersion != 0 && nVersionSize > 0)
    {
        pVersion[0] = '\0';
    }

    hfsvol *pVolume = MountReadOnly (pPath);
    if (pVolume == 0)
    {
        return PlusRomFile (pPath, 0, 0, pName, nNameSize, pVersion, nVersionSize);
    }

    // Opened on its resource fork, where the Finder reads the version too; the
    // size asked for is the data fork's, the ROM itself.
    hfsfile *pFile = OpenBlessedFile (pVolume, "tbxi", 0, 1, pName, nNameSize, 0);
    unsigned long nSize = 0;
    if (pFile != 0)
    {
        hfsdirent Ent;
        nSize = hfs_fstat (pFile, &Ent) == 0 ? Ent.u.file.dsize : 0;
        if (pVersion != 0)
        {
            const TResFork Fork = { pFile, 0, 0 };
            ForkVersion (Fork, pVersion, nVersionSize);
        }
        hfs_close (pFile);
    }
    hfs_umount (pVolume);
    return pFile != 0 ? nSize
                      : PlusRomFile (pPath, 0, 0, pName, nNameSize, pVersion, nVersionSize);
}

bool HfsSystemVersion (const char *pPath, THfsSystemVersion *pVersion)
{
    memset (pVersion, 0, sizeof *pVersion);

    hfsvol *pVolume = MountReadOnly (pPath);
    if (pVolume == 0)
    {
        return false;
    }

    bool bOk = false;
    hfsfile *pFile = OpenSystemFile (pVolume, pVersion->File, sizeof pVersion->File);
    if (pFile != 0)
    {
        // Asked before 'vers', because FindResource leaves the fork positioned
        // on the data it found and the read below depends on that.
        const TResFork Fork = { pFile, 0, 0 };
        pVersion->bNativeCode = HasResourceType (Fork, "cfrg");

        {
            unsigned long nLength = FindResource (Fork, "vers");
            uint8 Vers[24];
            memset (Vers, 0, sizeof Vers);

            // Read no more than the resource holds, and trust only what came
            // back: hfs_read is free to return less, and the bytes past that
            // are neither the resource's nor initialised.
            unsigned long nWanted = nLength < sizeof Vers ? nLength : sizeof Vers;
            unsigned long nGot = nWanted > 0 ? hfs_read (pFile, Vers, nWanted) : 0;
            if (nGot >= 7)
            {
                // 'vers': BCD major, then minor and bugfix as one BCD byte,
                // stage, prerelease, region, then a Pascal short version string.
                pVersion->nMajor  = ((Vers[0] >> 4) & 0x0F) * 10 + (Vers[0] & 0x0F);
                pVersion->nMinor  = (Vers[1] >> 4) & 0x0F;
                pVersion->nBugfix = Vers[1] & 0x0F;
                VersShort (Vers, nGot, pVersion->Short, sizeof pVersion->Short);

                bOk = true;
            }
        }
        if (!bOk)
        {
            bOk = VersionFromString (pFile, pVersion);
        }
        hfs_close (pFile);
    }

    hfs_umount (pVolume);
    return bOk;
}

THfsSystemFlavour HfsFlavourOf (const THfsSystemVersion *pVersion)
{
    if (pVersion->nMajor == 0)
    {
        return HfsFlavourUnreadable;
    }

    // 7.6.1 becomes 761, 8.5 becomes 850. The two halves of the second BCD byte
    // are each one digit, so no version can collide with its neighbour.
    const unsigned nCode = pVersion->nMajor * 100 + pVersion->nMinor * 10
                         + pVersion->nBugfix;

    if (nCode < 752)
    {
        return HfsFlavour68k;
    }
    if (nCode >= 850)
    {
        return HfsFlavourPowerPC;
    }
    return pVersion->bNativeCode ? HfsFlavourUniversal : HfsFlavour68k;
}

bool HfsDateIsPlausible (long nWhen, long nBuildLocal)
{
    // >=, not >: the saturated value is representable, and that is precisely
    // why a first guard written as "beyond what HFS can hold" let it through.
    if (nWhen >= HFS_SATURATED_DATE)
    {
        return false;
    }
    return nWhen <= nBuildLocal + HFS_PLAUSIBLE_AHEAD;
}
