/*
 * check_fastseek_off.cpp — the board's fast seek over a FatFs built without it.
 *
 * On 2026-12-13 a Pi 4 kernel linked a libfatfs.a built before
 * patches/circle-stdlib/0003 under a fastseek_circle.cpp compiled after it.
 * f_lseek(CREATE_LINKMAP) was then a plain seek to 4 GiB - 1: every file of
 * 1 MB or more read as 0 bytes from its open, and a writable one would have
 * grown to 4 GiB (docs/topics/storage.md). The kernel's libs-check refuses
 * such libraries (check_lib_stamp.sh); this is the net behind it.
 *
 * The Makefile copies Circle's ff.c into fastseek-off/ with FF_USE_FASTSEEK 0
 * in its ffconf.h, as the old library had it, and links the board's
 * fastseek_circle.cpp, compiled with fast seek, over it. Checks:
 *
 * - a large file opened read-only, as the card check opens every image first,
 *   makes FastSeekOpened panic, which halts the board before any writable open;
 * - the file is left as it was;
 * - a small file is not looked at, and does not panic.
 *
 *   usage: check_fastseek_off <volume.img>      (the image is only read)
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

#if FF_USE_FASTSEEK
#error "check_fastseek_off is built against FatFs without fast seek (fastseek-off/)"
#endif

namespace
{
std::vector<unsigned char> s_Volume;
int s_nFailures;

void Check (bool bOK, const char *pWhat)
{
    if (!bOK)
    {
        printf ("FAIL: %s\n", pWhat);
        s_nFailures++;
    }
}

// A FIL as the old library knows it, with room for the field the board's
// fastseek_circle.cpp writes past where this FatFs's sector buffer begins
struct TFile
{
    FIL File;
    unsigned char Spare[64];
};
}

extern "C" DSTATUS disk_initialize (BYTE) { return 0; }
extern "C" DSTATUS disk_status (BYTE) { return 0; }

extern "C" DRESULT disk_read (BYTE, BYTE *pBuffer, LBA_t nSector, UINT nCount)
{
    if ((nSector + nCount) * 512 > s_Volume.size ())
    {
        return RES_PARERR;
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

extern "C" DWORD get_fattime (void) { return (DWORD) (46 << 25) | (12 << 21) | (13 << 16); }
extern "C" void *ff_memalloc (UINT nSize) { return malloc (nSize); }
extern "C" void ff_memfree (void *p) { free (p); }
extern "C" int ff_mutex_create (int) { return 1; }
extern "C" void ff_mutex_delete (int) {}
extern "C" int ff_mutex_take (int) { return 1; }
extern "C" void ff_mutex_give (int) {}

extern "C" FRESULT __real_f_unlink (const TCHAR *pPath) { return f_unlink (pPath); }
extern "C" FRESULT __real_f_truncate (FIL *pFile) { return f_truncate (pFile); }

static bool Write (const char *pPath, UINT nBytes)
{
    FIL File;
    std::vector<unsigned char> Data (nBytes, 0x5a);
    UINT nWritten = 0;
    return f_open (&File, pPath, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK
        && f_write (&File, Data.data (), nBytes, &nWritten) == FR_OK && nWritten == nBytes
        && f_close (&File) == FR_OK;
}

static FSIZE_t SizeOf (const char *pPath)
{
    FILINFO Info;
    return f_stat (pPath, &Info) == FR_OK ? Info.fsize : 0;
}

int main (int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf (stderr, "usage: check_fastseek_off <volume.img>\n");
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
    const UINT BIG = 3 * 1024 * 1024 + 333;
    Check (Write ("SD:/big.img", BIG) && Write ("SD:/small.txt", 5), "the files are written");

    TFile Small;
    Check (f_open (&Small.File, "SD:/small.txt", FA_READ) == FR_OK, "the small file opens");
    FastSeekOpened (&Small.File, "SD:/small.txt");
    Check (CLogger::Panics () == 0, "a small file is not looked at");
    FastSeekClosing (&Small.File);
    f_close (&Small.File);

    TFile Big;
    Check (f_open (&Big.File, "SD:/big.img", FA_READ) == FR_OK, "the large file opens read-only");
    FastSeekOpened (&Big.File, "SD:/big.img");
    Check (CLogger::Panics () == 1, "a FatFs without fast seek makes the first large open panic");
    FastSeekClosing (&Big.File);
    f_close (&Big.File);
    Check (SizeOf ("SD:/big.img") == BIG, "the large file keeps its size");

    if (s_nFailures != 0)
    {
        printf ("check_fastseek_off: %d failure(s)\n", s_nFailures);
        return 1;
    }
    printf ("check_fastseek_off: OK\n");
    return 0;
}
