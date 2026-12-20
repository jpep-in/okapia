/*
 * check_hfs_check.cpp — hfs_check finds what it says it finds.
 *
 * A volume made here with libhfs, with a folder and files in it, must pass
 * clean; copies of it damaged one way each must give the line expected and
 * the exit status that goes with it. The damage is the kind an abrupt stop
 * leaves: a block in use marked free, a next catalog ID behind the IDs in use,
 * counts not updated, a broken B-tree link.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

#include <string>
#include <vector>

extern "C" {
#include "libhfs.h"
}

static unsigned s_nFailures;

static void Expect (bool bOk, const char *pWhat)
{
    printf ("  %s  %s\n", bOk ? "ok  " : "FAIL", pWhat);
    s_nFailures += !bOk;
}

static const char *IMAGE = "hfs_check_volume.img";
static const char *DAMAGED = "hfs_check_damaged.img";
static const size_t VOLUME_SIZE = 1440 * 1024;

static std::vector<unsigned char> s_Volume;

static bool MakeVolume (void)
{
    FILE *pFile = fopen (IMAGE, "wb");
    if (pFile == 0)
    {
        return false;
    }
    std::vector<unsigned char> Zeros (VOLUME_SIZE, 0);
    fwrite (Zeros.data (), 1, Zeros.size (), pFile);
    fclose (pFile);
    if (hfs_format (IMAGE, 0, 0, "Checked", 0, 0) != 0)
    {
        return false;
    }
    hfsvol *pVolume = hfs_mount (IMAGE, 0, HFS_MODE_RDWR);
    if (pVolume == 0 || hfs_mkdir (pVolume, ":Folder") != 0)
    {
        return false;
    }
    static char Data[20000];
    for (size_t i = 0; i < sizeof Data; i++)
    {
        Data[i] = (char) i;
    }
    const char *Names[] = { ":Read Me", ":Folder:Inside", ":Folder:Also inside" };
    for (const char *pName : Names)
    {
        hfsfile *pFile = hfs_create (pVolume, pName, "TEXT", "ttxt");
        if (pFile == 0 || hfs_write (pFile, Data, sizeof Data) != (long) sizeof Data)
        {
            return false;
        }
        hfs_close (pFile);
    }
    if (hfs_umount (pVolume) != 0)
    {
        return false;
    }
    pFile = fopen (IMAGE, "rb");
    s_Volume.resize (VOLUME_SIZE);
    const bool bRead = fread (s_Volume.data (), 1, VOLUME_SIZE, pFile) == VOLUME_SIZE;
    fclose (pFile);
    return bRead;
}

static unsigned BE16 (const std::vector<unsigned char> &V, size_t n) { return (V[n] << 8) | V[n + 1]; }
static void Put16 (std::vector<unsigned char> &V, size_t n, unsigned v) { V[n] = v >> 8; V[n + 1] = v; }
static void Put32 (std::vector<unsigned char> &V, size_t n, unsigned long v)
{
    Put16 (V, n, v >> 16);
    Put16 (V, n + 2, v & 0xffff);
}

// Runs hfs_check on the volume given; its output and exit status.
static std::string Check (const std::vector<unsigned char> &V, int *pnStatus)
{
    FILE *pFile = fopen (DAMAGED, "wb");
    fwrite (V.data (), 1, V.size (), pFile);
    fclose (pFile);
    std::string Output;
    FILE *pPipe = popen ((std::string ("./hfs_check ") + DAMAGED).c_str (), "r");
    char Line[256];
    while (fgets (Line, sizeof Line, pPipe) != 0)
    {
        Output += Line;
    }
    const int nStatus = pclose (pPipe);
    *pnStatus = WIFEXITED (nStatus) ? WEXITSTATUS (nStatus) : -1;
    return Output;
}

static void Damaged (const char *pWhat, const std::vector<unsigned char> &V, int nStatus, const char *pLine)
{
    int nGot;
    const std::string Output = Check (V, &nGot);
    char Label[256];
    snprintf (Label, sizeof Label, "%s: \"%s\", status %d", pWhat, pLine, nStatus);
    Expect (nGot == nStatus && Output.find (std::string (pLine) + "\n") != std::string::npos, Label);
    if (nGot != nStatus || Output.find (pLine) == std::string::npos)
    {
        printf ("        got status %d: %s", nGot, Output.empty () ? "(nothing)\n" : Output.c_str ());
    }
}

int main (void)
{
    printf ("=== hfs_check ===\n");
    if (!MakeVolume ())
    {
        Expect (false, "a volume made with libhfs");
        return 1;
    }

    const size_t MDB = 1024;
    int nStatus;
    const std::string Clean = Check (s_Volume, &nStatus);
    Expect (nStatus == 0 && Clean.empty (), "a volume made with libhfs passes clean");
    if (!Clean.empty ())
    {
        printf ("        %s", Clean.c_str ());
    }

    // Allocation block 0, the extents file's first, marked free.
    std::vector<unsigned char> V = s_Volume;
    const size_t nBitmap = BE16 (V, MDB + 14) * 512;
    V[nBitmap] &= 0x7f;
    Damaged ("a block in use marked free", V, 2, "bad: blocks in use are free in the volume bitmap");

    // A block marked in use that no file has: the last one.
    V = s_Volume;
    const unsigned nBlocks = BE16 (V, MDB + 18);
    V[nBitmap + (nBlocks - 1) / 8] |= 0x80 >> ((nBlocks - 1) % 8);
    Damaged ("a block leaked", V, 1, "minor: blocks marked in use belong to no file");

    // drNxtCNID back at the first ID a volume gives.
    V = s_Volume;
    Put32 (V, MDB + 30, 16);
    Damaged ("the next catalog ID taken", V, 2, "bad: next catalog ID already in use");

    // drFilCnt one short.
    V = s_Volume;
    Put32 (V, MDB + 84, 2);
    Damaged ("the file count not updated", V, 1, "minor: volume's file and folder counts wrong");

    // The catalog's first leaf linked back to a node that is not before it.
    V = s_Volume;
    // drAlBlSt in 512-byte blocks, the catalog's first extent in allocation
    // blocks of drAlBlkSiz (its low word: at most 64 KB on a floppy-sized volume).
    const size_t nCatalog = (BE16 (V, MDB + 28) + (size_t) BE16 (V, MDB + 150) * (BE16 (V, MDB + 22) / 512)) * 512;
    const unsigned nNodeSize = BE16 (V, nCatalog + 14 + 18);
    const unsigned long nFirstLeaf = (V[nCatalog + 14 + 10] << 24) | (V[nCatalog + 14 + 11] << 16)
                                   | (V[nCatalog + 14 + 12] << 8) | V[nCatalog + 14 + 13];
    Expect (nNodeSize == 512 && nFirstLeaf != 0, "the catalog's header read");
    Put32 (V, nCatalog + nFirstLeaf * nNodeSize + 4, 7);
    Damaged ("a leaf's back link wrong", V, 2, "bad: B-tree leaf back link wrong");

    // An MFS volume is not this check's.
    V = s_Volume;
    Put16 (V, MDB, 0xD2D7);
    Damaged ("an MFS signature", V, 3, "unchecked: an MFS volume, which this check does not read");

    remove (IMAGE);
    remove (DAMAGED);
    printf ("\n%u failure(s)\n", s_nFailures);
    return s_nFailures != 0;
}
