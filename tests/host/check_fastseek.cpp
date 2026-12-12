/*
 * check_fastseek.cpp — FatFs's fast seek as the board uses it.
 *
 * Circle's ff.c, patched (patches/circle-stdlib/0003), runs here over an empty
 * FAT32 volume in memory that mformat made (Makefile), with two clusters of
 * two sectors so that offsets inside a cluster count. Two large files are
 * written there in turns, which cuts each in pieces as a well-used card does.
 * fastseek_circle.cpp gives them a link map as the board's f_open wrapper
 * does, and the checks hold the patch to its promise:
 *
 * - in fast seek mode every read, at any offset and length, returns the bytes
 *   the slow way returns, and a seek reads no FAT sector;
 * - a write inside the file stays in fast seek and lands where it should;
 * - a write that grows the file, a seek past its end, a truncation all leave
 *   fast seek and do what FatFs always did — unpatched, the write stops at
 *   the last cluster the map knows and says nothing, which is lost data;
 * - a file in more pieces than its table holds is read the slow way.
 *
 *   usage: check_fastseek <volume.img>      (the Makefile's rule; the image is only read)
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "fastseek_circle.h"

namespace
{
std::vector<unsigned char> s_Volume;
unsigned long s_nReads;                 // disk_read calls
unsigned long s_nFatReads;              // ... of a sector inside the FATs
LBA_t s_FatStart, s_FatEnd;             // [start, end) once mounted
int s_nFailures;

void Check (bool bOK, const char *pWhat)
{
    if (!bOK)
    {
        printf ("FAIL: %s\n", pWhat);
        s_nFailures++;
    }
}

unsigned char Pattern (unsigned long nOffset)
{
    return (unsigned char) ((nOffset * 2654435761UL) >> 13);
}

const char BIG[] = "SD:/big.img";
}

// The disk: the volume image, in memory
extern "C" DSTATUS disk_initialize (BYTE) { return 0; }
extern "C" DSTATUS disk_status (BYTE) { return 0; }

extern "C" DRESULT disk_read (BYTE, BYTE *pBuffer, LBA_t nSector, UINT nCount)
{
    if ((nSector + nCount) * 512 > s_Volume.size ())
    {
        return RES_PARERR;
    }
    s_nReads++;
    if (nSector < s_FatEnd && nSector + nCount > s_FatStart)
    {
        s_nFatReads++;
    }
    memcpy (pBuffer, &s_Volume[nSector * 512], nCount * 512);
    return RES_OK;
}

extern "C" DRESULT disk_write (BYTE, const BYTE *pBuffer, LBA_t nSector, UINT nCount)
{
    if ((nSector + nCount) * 512 > s_Volume.size ())
    {
        return RES_PARERR;
    }
    memcpy (&s_Volume[nSector * 512], pBuffer, nCount * 512);
    return RES_OK;
}

extern "C" DRESULT disk_ioctl (BYTE, BYTE nCommand, void *pBuffer)
{
    switch (nCommand)
    {
    case CTRL_SYNC:        return RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t *) pBuffer = s_Volume.size () / 512; return RES_OK;
    case GET_SECTOR_SIZE:  *(WORD *) pBuffer = 512; return RES_OK;
    case GET_BLOCK_SIZE:   *(DWORD *) pBuffer = 1; return RES_OK;
    }
    return RES_PARERR;
}

// What Circle's ffsystem.cpp provides on the board
extern "C" DWORD get_fattime (void) { return (DWORD) (46 << 25) | (12 << 21) | (12 << 16); }
extern "C" void *ff_memalloc (UINT nSize) { return malloc (nSize); }
extern "C" void ff_memfree (void *p) { free (p); }
extern "C" int ff_mutex_create (int) { return 1; }
extern "C" void ff_mutex_delete (int) {}
extern "C" int ff_mutex_take (int) { return 1; }
extern "C" void ff_mutex_give (int) {}

// The board's f_open and f_close, as wlan_circle.cpp wraps them
static FRESULT Open (FIL *pFile, const char *pPath, BYTE nMode, bool bFast)
{
    const FRESULT Result = f_open (pFile, pPath, nMode);
    if (Result == FR_OK && bFast)
    {
        FastSeekOpened (pFile, pPath);
    }
    return Result;
}

static FRESULT Close (FIL *pFile)
{
    FastSeekClosing (pFile);
    return f_close (pFile);
}

static bool ReadAt (FIL *pFile, FSIZE_t nOffset, unsigned char *pBuffer, UINT nLength)
{
    UINT nRead = 0;
    return f_lseek (pFile, nOffset) == FR_OK && f_read (pFile, pBuffer, nLength, &nRead) == FR_OK && nRead == nLength;
}

static bool WriteAt (FIL *pFile, FSIZE_t nOffset, const unsigned char *pBuffer, UINT nLength, UINT *pWritten)
{
    *pWritten = 0;
    return f_lseek (pFile, nOffset) == FR_OK && f_write (pFile, pBuffer, nLength, pWritten) == FR_OK;
}

// Two files written in turns, chunk by chunk: FatFs gives each chunk the next
// free clusters, so each file ends in as many pieces as it had turns
static bool WriteInTurns (const char *pA, unsigned long nA, unsigned nTurns, const char *pB, unsigned long nB)
{
    FIL A, B;
    if (f_open (&A, pA, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK || f_open (&B, pB, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        return false;
    }
    std::vector<unsigned char> Chunk (nA / nTurns + 1);
    unsigned long nDoneA = 0, nDoneB = 0;
    bool bOK = true;
    for (unsigned t = 0; t < nTurns && bOK; t++)
    {
        const unsigned long nPartA = t + 1 == nTurns ? nA - nDoneA : nA / nTurns;
        for (unsigned long i = 0; i < nPartA; i++)
        {
            Chunk[i] = Pattern (nDoneA + i);
        }
        UINT nWritten = 0;
        bOK = f_write (&A, Chunk.data (), nPartA, &nWritten) == FR_OK && nWritten == nPartA;
        nDoneA += nPartA;
        const unsigned long nPartB = t + 1 == nTurns ? nB - nDoneB : nB / nTurns;
        std::vector<unsigned char> Other (nPartB, (unsigned char) t);
        bOK = bOK && f_write (&B, Other.data (), nPartB, &nWritten) == FR_OK && nWritten == nPartB;
        nDoneB += nPartB;
    }
    return f_close (&A) == FR_OK && f_close (&B) == FR_OK && bOK;
}

// The whole file read the slow way, as the reference
static std::vector<unsigned char> Slurp (const char *pPath)
{
    FIL File;
    std::vector<unsigned char> Data;
    if (Open (&File, pPath, FA_READ, false) != FR_OK)
    {
        return Data;
    }
    Data.resize (f_size (&File));
    UINT nRead = 0;
    if (f_read (&File, Data.data (), Data.size (), &nRead) != FR_OK || nRead != Data.size ())
    {
        Data.clear ();
    }
    f_close (&File);
    return Data;
}

int main (int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf (stderr, "usage: check_fastseek <volume.img>\n");
        return 2;
    }
    FILE *pIn = fopen (argv[1], "rb");
    if (pIn == 0)
    {
        perror (argv[1]);
        return 2;
    }
    fseek (pIn, 0, SEEK_END);
    s_Volume.resize (ftell (pIn));
    fseek (pIn, 0, SEEK_SET);
    if (fread (s_Volume.data (), 1, s_Volume.size (), pIn) != s_Volume.size ())
    {
        perror (argv[1]);
        return 2;
    }
    fclose (pIn);

    static FATFS FileSystem;
    if (f_mount (&FileSystem, "SD:", 1) != FR_OK)
    {
        printf ("FAIL: the volume does not mount\n");
        return 1;
    }
    s_FatStart = FileSystem.fatbase;
    s_FatEnd = FileSystem.fatbase + (LBA_t) FileSystem.fsize * FileSystem.n_fats;

    Check (FileSystem.fs_type == FS_FAT32, "the volume is FAT32, as a card is");
    Check (WriteInTurns (BIG, 3 * 1024 * 1024 + 333, 4, "SD:/filler1.bin", 40 * 1024), "the large file is written in four turns");
    Check (WriteInTurns ("SD:/frag.img", 2 * 1024 * 1024, 20, "SD:/filler2.bin", 20 * 1024), "the second one in twenty");
    {
        FIL Small;
        UINT n = 0;
        Check (f_open (&Small, "SD:/small.txt", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK
               && f_write (&Small, "small", 5, &n) == FR_OK && f_close (&Small) == FR_OK, "a small file");
    }

    // The reference, read the slow way
    const std::vector<unsigned char> Ref = Slurp (BIG);
    Check (Ref.size () > 1024 * 1024, "the large file is there and large");
    bool bPattern = true;
    for (size_t i = 0; i < Ref.size (); i++)
    {
        bPattern = bPattern && Ref[i] == Pattern (i);
    }
    Check (bPattern, "the slow way reads the bytes that were written");

    // A link map, through the board's code
    FIL File;
    Check (Open (&File, BIG, FA_READ | FA_WRITE, true) == FR_OK, "the large file opens");
    Check (File.cltbl != 0, "the large file gets a link map");
    const unsigned nPieces = File.cltbl != 0 ? (unsigned) (File.cltbl[0] - 2) / 2 : 0;
    Check (nPieces == 4, "the large file is in four pieces");

    // Reads anywhere: the same bytes, and no FAT sector for any seek
    srand (1);
    std::vector<unsigned char> Buffer (200 * 1024);
    bool bSame = true;
    unsigned long nSeekFatReads = 0;
    for (int i = 0; i < 2000; i++)
    {
        const FSIZE_t nOffset = (FSIZE_t) (((unsigned long) rand () << 8 ^ rand ()) % Ref.size ());
        UINT nLength = (UINT) (rand () % (i % 10 == 0 ? Buffer.size () : 1500)) + 1;
        if (nOffset + nLength > Ref.size ())
        {
            nLength = (UINT) (Ref.size () - nOffset);
        }
        const unsigned long nFat = s_nFatReads;
        bool bOK = f_lseek (&File, nOffset) == FR_OK;
        nSeekFatReads += s_nFatReads - nFat;
        UINT nRead = 0;
        bOK = bOK && f_read (&File, Buffer.data (), nLength, &nRead) == FR_OK && nRead == nLength;
        bSame = bSame && bOK && memcmp (Buffer.data (), &Ref[nOffset], nLength) == 0;
    }
    Check (bSame, "fast seek reads the bytes the slow way reads");
    Check (nSeekFatReads == 0, "a seek in fast seek mode reads no FAT sector");
    printf ("  fast seek: %u piece(s), 2000 reads compared, %lu FAT sector(s) read by seeks\n", nPieces, nSeekFatReads);

    // A write inside the file keeps the map and lands where it should
    std::vector<unsigned char> Expect = Ref;
    const unsigned char Mark[] = "written in fast seek mode, across a piece boundary or not";
    for (int i = 0; i < 50; i++)
    {
        const FSIZE_t nOffset = (FSIZE_t) (((unsigned long) rand () << 8 ^ rand ()) % (Ref.size () - sizeof Mark));
        UINT nWritten = 0;
        Check (WriteAt (&File, nOffset, Mark, sizeof Mark, &nWritten) && nWritten == sizeof Mark, "a write inside the file");
        memcpy (&Expect[nOffset], Mark, sizeof Mark);
    }
    Check (File.cltbl != 0, "a write inside the file keeps the link map");

    // A write that grows the file leaves fast seek and writes everything
    const FSIZE_t nOldSize = f_size (&File);
    std::vector<unsigned char> Tail (100 * 1024 + 7);
    for (size_t i = 0; i < Tail.size (); i++)
    {
        Tail[i] = (unsigned char) (i * 7 + 3);
    }
    UINT nWritten = 0;
    Check (WriteAt (&File, nOldSize - 1000, Tail.data (), Tail.size (), &nWritten), "a write past the end");
    Check (nWritten == Tail.size (), "a write past the end writes every byte");
    Check (File.cltbl == 0, "a write past the end leaves fast seek");
    Check (f_size (&File) == nOldSize - 1000 + Tail.size (), "a write past the end grows the file");
    Expect.resize (nOldSize - 1000);
    Expect.insert (Expect.end (), Tail.begin (), Tail.end ());
    Check (Close (&File) == FR_OK, "the file closes");
    Check (Slurp (BIG) == Expect, "after a growing write, the slow way reads what was written");

    // A seek past the end of a writable file leaves fast seek and expands it
    Check (Open (&File, BIG, FA_READ | FA_WRITE, true) == FR_OK && File.cltbl != 0, "the file opens again with a map");
    const FSIZE_t nSize2 = f_size (&File);
    Check (f_lseek (&File, nSize2 + 50000) == FR_OK, "a seek past the end");
    Check (File.cltbl == 0, "a seek past the end leaves fast seek");
    Check (f_tell (&File) == nSize2 + 50000 && f_size (&File) == nSize2 + 50000, "a seek past the end expands the file");
    Check (Close (&File) == FR_OK, "the file closes");

    // A truncation leaves fast seek
    Check (Open (&File, BIG, FA_READ | FA_WRITE, true) == FR_OK && File.cltbl != 0, "the file opens a third time with a map");
    Check (f_lseek (&File, 1536 * 1024 + 11) == FR_OK && f_truncate (&File) == FR_OK, "a truncation");
    Check (File.cltbl == 0, "a truncation leaves fast seek");
    Check (Close (&File) == FR_OK, "the file closes");
    const std::vector<unsigned char> After = Slurp (BIG);
    Check (After.size () == 1536 * 1024 + 11 && memcmp (After.data (), Expect.data (), After.size ()) == 0,
           "after a truncation, the slow way reads the part kept");

    // Read only: a seek past the end clips, as FatFs always did, and keeps the map
    Check (Open (&File, BIG, FA_READ, true) == FR_OK && File.cltbl != 0, "the file opens read-only with a map");
    Check (f_lseek (&File, f_size (&File) + 4096) == FR_OK && f_tell (&File) == f_size (&File) && File.cltbl != 0,
           "read-only, a seek past the end clips and keeps the map");
    Check (Close (&File) == FR_OK, "the file closes");

    // A table too small for the pieces: FR_NOT_ENOUGH_CORE, read the slow way
    Check (Open (&File, "SD:/frag.img", FA_READ, false) == FR_OK, "the second large file opens");
    DWORD Small[4] = {4};
    File.cltbl = Small;
    Check (f_lseek (&File, CREATE_LINKMAP) == FR_NOT_ENOUGH_CORE, "a table too small says so");
    File.cltbl = 0;
    unsigned char Probe[64];
    Check (ReadAt (&File, 12345, Probe, sizeof Probe), "without a map the file still reads");
    f_close (&File);
    Check (Open (&File, "SD:/frag.img", FA_READ, true) == FR_OK && File.cltbl != 0, "the board's code maps it");
    Close (&File);

    // Small files are left alone, and the pool gets its slots back
    Check (Open (&File, "SD:/small.txt", FA_READ, true) == FR_OK && File.cltbl == 0, "a small file gets no map");
    Close (&File);
    FIL Many[9];
    unsigned nMapped = 0;
    for (FIL &f : Many)
    {
        if (Open (&f, "SD:/frag.img", FA_READ, true) == FR_OK && f.cltbl != 0)
        {
            nMapped++;
        }
    }
    Check (nMapped == 8, "eight large files at once get a map, the ninth does not");
    for (FIL &f : Many)
    {
        Close (&f);
    }
    Check (Open (&File, "SD:/frag.img", FA_READ, true) == FR_OK && File.cltbl != 0, "closed files give their slots back");
    Close (&File);

    if (s_nFailures == 0)
    {
        printf ("fast seek: OK\n");
    }
    return s_nFailures == 0 ? 0 : 1;
}
