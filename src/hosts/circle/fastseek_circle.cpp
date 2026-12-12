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
    FIL  *pFile;
    DWORD Table[TABLE_WORDS];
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
    TSlot *pSlot = SlotOf (0);
    if (pSlot == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "Fast seek: no free slot for %s, read the slow way",
                                pPath != 0 ? pPath : "?");
        return;
    }

    pSlot->Table[0] = TABLE_WORDS;
    pFile->cltbl = pSlot->Table;
    const FRESULT Result = f_lseek (pFile, CREATE_LINKMAP);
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
        pFile->cltbl = 0;
        pSlot->pFile = 0;
    }
}
