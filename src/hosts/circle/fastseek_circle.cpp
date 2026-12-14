/*
 * fastseek_circle.cpp — FatFs's fast seek for the large files on the card.
 *
 * See fastseek_circle.h. A link map is a table of (length, first cluster)
 * pairs, one per run of consecutive clusters: a disk image copied whole onto
 * a card is one run, four words. FatFs builds it with f_lseek(CREATE_LINKMAP)
 * into a table its caller provides, and answers FR_NOT_ENOUGH_CORE, the table
 * untouched beyond its first word, when the file has more runs than the table
 * holds; the file then simply stays out of fast seek.
 *
 * The tables come from a static pool rather than the heap: images are opened
 * at every start of the Macintosh, and the start path runs more than once
 * (docs/topics/startup-and-shutdown.md). A slot belongs to one FIL from its
 * open to its close. What the map changes for data is nothing: it says where
 * the clusters are, reads and writes still go to the card as before, and a
 * file that would grow drops its map first (patches/circle-stdlib/0003).
 *
 * Building a map reads the file's whole FAT chain, a sector per 128 clusters
 * read one at a time: 440 sectors and 0.12 s for a 1.7 GB image. The card
 * check opens each image three or four times per pass and makes three passes
 * per start, so a slot keeps its map after the close, with what it belongs to
 * (the mount, the first cluster, the size), and an open of the same file takes
 * it back. A chain changes under an unchanged first cluster and size only
 * when clusters are freed and taken again, so every kept map is forgotten
 * before anything that may free one: f_unlink, f_truncate, and an f_open with
 * FA_CREATE_ALWAYS of a file large enough to have a map (wlan_circle.cpp).
 * A file only shrinks through one of those, so a kept map's file stays large
 * enough until its map is forgotten.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fastseek_circle.h"

#include <circle/logger.h>

#define FROM "okapia-card"

namespace
{
// Below this, a file's chain is short enough to follow: a slot is worth more.
const FSIZE_t MIN_BYTES = 1024 * 1024;

// Disk images, a ROM while it is read, the odd large file of the shared
// folder: eight at once is more than a card holds open.
const unsigned SLOTS = 8;

// 2 words per run and 2 more: 127 runs. A card whose image is cut into more
// pieces than that reads it the slow way and says so.
const unsigned TABLE_WORDS = 256;

struct TSlot
{
    FIL     *pFile;             // the FIL it serves, 0 when free
    // The file its map describes, kept after the close; nMountId 0: none
    WORD     nMountId;
    DWORD    nFirstCluster;
    FSIZE_t  nBytes;
    DWORD    Table[TABLE_WORDS];
};

TSlot s_Slots[SLOTS];

TSlot *SlotOf (const FIL *pFile)
{
    for (unsigned i = 0; i < SLOTS; i++)
    {
        if (s_Slots[i].pFile == pFile)
        {
            return &s_Slots[i];
        }
    }
    return 0;
}

// A free slot that keeps the map of this very file
TSlot *SlotKeeping (const FIL *pFile)
{
    for (unsigned i = 0; i < SLOTS; i++)
    {
        const TSlot &Slot = s_Slots[i];
        if (   Slot.pFile == 0 && Slot.nMountId != 0 && Slot.nMountId == pFile->obj.id
            && Slot.nFirstCluster == pFile->obj.sclust && Slot.nBytes == f_size (pFile))
        {
            return &s_Slots[i];
        }
    }
    return 0;
}

// A free slot for a new map: one that keeps none, else the one that keeps the
// smallest file's, the cheapest to build again
TSlot *SlotToFill (void)
{
    TSlot *pBest = 0;
    for (unsigned i = 0; i < SLOTS; i++)
    {
        TSlot &Slot = s_Slots[i];
        if (Slot.pFile != 0)
        {
            continue;
        }
        if (Slot.nMountId == 0)
        {
            return &Slot;
        }
        if (pBest == 0 || Slot.nBytes < pBest->nBytes)
        {
            pBest = &Slot;
        }
    }
    return pBest;
}
}

void FastSeekOpened (FIL *pFile, const TCHAR *pPath)
{
    if (pFile == 0)
    {
        return;
    }
    // A FIL opened again without a close in between: its old slot is stale
    FastSeekClosing (pFile);

    if (f_size (pFile) < MIN_BYTES)
    {
        return;
    }
    TSlot *pSlot = SlotKeeping (pFile);
    if (pSlot != 0)
    {
        pSlot->pFile = pFile;
        pFile->cltbl = pSlot->Table;
        CLogger::Get ()->Write (FROM, LogDebug, "Fast seek: %s, the map kept from the last open",
                                pPath != 0 ? pPath : "?");
        return;
    }
    pSlot = SlotToFill ();
    if (pSlot == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "Fast seek: no free slot for %s, read the slow way",
                                pPath != 0 ? pPath : "?");
        return;
    }

    pSlot->nMountId = 0;
    pSlot->Table[0] = TABLE_WORDS;
    pFile->cltbl = pSlot->Table;
    // At 0, or at the end for FA_OPEN_APPEND; building the map leaves it there
    const FSIZE_t nPointer = pFile->fptr;
    const FRESULT Result = f_lseek (pFile, CREATE_LINKMAP);
    // A FatFs built without fast seek takes CREATE_LINKMAP for an offset: the
    // pointer is then at the end, every read returns 0 bytes, and a writable
    // file has grown to 4 GiB - 1. The card check opens every image read-only
    // before the Macintosh opens one to write, so stopping here stops before
    // anything grows (docs/topics/storage.md). The kernel's libs-check is
    // meant to make this unreachable.
    if (pFile->fptr != nPointer)
    {
        CLogger::Get ()->Write (FROM, LogPanic, "Fast seek: FatFs was built without it (%s at %lu): "
                                "the libraries are not this kernel's tree's, run scripts/build-libs.sh",
                                pPath != 0 ? pPath : "?", (unsigned long) pFile->fptr);
        pFile->cltbl = 0;
        return;
    }
    if (Result != FR_OK)
    {
        pFile->cltbl = 0;
        CLogger::Get ()->Write (FROM, LogWarning, "Fast seek: %s %s (%u words needed, %u held), read the slow way",
                                pPath != 0 ? pPath : "?",
                                Result == FR_NOT_ENOUGH_CORE ? "is in too many pieces" : "has no link map",
                                (unsigned) pSlot->Table[0], TABLE_WORDS);
        return;
    }
    pSlot->pFile = pFile;
    pSlot->nMountId = pFile->obj.id;
    pSlot->nFirstCluster = pFile->obj.sclust;
    pSlot->nBytes = f_size (pFile);
    // Debug: the card check opens every large file several times per start
    CLogger::Get ()->Write (FROM, LogDebug, "Fast seek: %s, %lu bytes in %u piece(s)",
                            pPath != 0 ? pPath : "?", (unsigned long) f_size (pFile),
                            (unsigned) (pSlot->Table[0] - 2) / 2);
}

void FastSeekClosing (FIL *pFile)
{
    TSlot *pSlot = pFile != 0 ? SlotOf (pFile) : 0;
    if (pSlot != 0)
    {
        // Kept only as FatFs left it: a file that grew dropped its map
        // (patches/circle-stdlib/0003) and has another size
        if (pFile->cltbl != pSlot->Table || f_size (pFile) != pSlot->nBytes)
        {
            pSlot->nMountId = 0;
        }
        pFile->cltbl = 0;
        pSlot->pFile = 0;
    }
}

void FastSeekCreating (const TCHAR *pPath)
{
    FILINFO Info;
    if (pPath != 0 && f_stat (pPath, &Info) == FR_OK && Info.fsize >= MIN_BYTES)
    {
        FastSeekForget ();
    }
}

void FastSeekForget (void)
{
    // Open files keep the map they have: theirs is forgotten at their close
    for (unsigned i = 0; i < SLOTS; i++)
    {
        s_Slots[i].nMountId = 0;
    }
}

// Final link (FINAL_WRAPS): calls from the newlib glue's unlink, remove and
// ftruncate come here too
extern "C" FRESULT __real_f_unlink (const TCHAR *pPath);
extern "C" FRESULT __real_f_truncate (FIL *pFile);

extern "C" FRESULT __wrap_f_unlink (const TCHAR *pPath)
{
    FastSeekForget ();
    return __real_f_unlink (pPath);
}

extern "C" FRESULT __wrap_f_truncate (FIL *pFile)
{
    FastSeekForget ();
    return __real_f_truncate (pFile);
}
