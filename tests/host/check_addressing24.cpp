/*
 * check_addressing24.cpp — System 6's 24-bit addressing on the 68k engine.
 *
 * A 24-bit Macintosh ignores the high byte of every address, and System 6
 * keeps flags there. patches/macemu/0034 folds every access of uae_cpu_2021
 * into the 16 MB such a Mac sees; 0036 turns the ROM's InitMMUGlobals into a
 * 24-bit start with no MMU, found by pattern. Neither needs a Macintosh to be
 * checked: the first is pointer arithmetic, the second is bytes in a ROM.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sysdeps.h"
#include "cpu_emulation.h"

// The core's globals that the accessors read (uae_cpu_2021/basilisk_glue.cpp).
uintptr MEMBaseDiff;
uae_u32 MEMAddrMask = 0xffffffff;

// The Mac II's sound chip, which the accessors route while ASCBus is set
// (patches/macemu/0043): asc.cpp stood in for by a recorder of what reaches it.
bool ASCBus;
static unsigned s_nAscReads, s_nAscWrites;
static uint32 s_nAscLast;
bool ASCBusHit (uint32 addr)
{
    return ((addr & 0x0fffffff & MEMAddrMask) & 0xffffe000) == 0x00f14000;
}
uint32 ASCBusRead (uint32 addr, int size)
{
    s_nAscReads++;
    s_nAscLast = addr;
    return 0xA5;
}
void ASCBusWrite (uint32 addr, int size, uint32 v)
{
    s_nAscWrites++;
    s_nAscLast = addr;
}

static unsigned s_nFailures;

static void Expect (bool bOk, const char *pWhat)
{
    printf ("  %s  %s\n", bOk ? "ok  " : "FAIL", pWhat);
    if (!bOk)
    {
        s_nFailures++;
    }
}

/*
 *  The map: one byte under every high byte
 */

static void CheckMap (void)
{
    printf ("=== 24-bit: the high byte ignored ===\n");
    const size_t nSpace = 0x01000000;
    uint8 *pSpace = (uint8 *) calloc (1, nSpace);
    if (pSpace == 0)
    {
        Expect (false, "16 MB for the Mac's space");
        return;
    }
    MEMBaseDiff = (uintptr) pSpace;
    MEMAddrMask = 0x00ffffff;

    put_long (0x00123456, 0xCAFEBABE);
    Expect (get_long (0xAB123456) == 0xCAFEBABE, "$00123456 and $AB123456 are one long word");
    Expect (get_long (0xE0123456) == 0xCAFEBABE, "and $E0123456: a locked, purgeable resource's master pointer");
    put_word (0x40800010, 0x1234);
    Expect (get_word (0x00800010) == 0x1234, "$40800010, a IIci's ROMBase form, is the ROM window's $800010");
    put_byte (0xFF800001, 0x5A);
    Expect (get_byte (0x00800001) == 0x5A, "$FF800001 too");
    put_long (0x7FE00000, 0x0F0F0F0F);
    Expect (get_long (0x00E00000) == 0x0F0F0F0F, "$7FE00000 is slot E's window, the frame buffer");
    put_long (0x00000010, 0x01020304);
    Expect (memcmp (pSpace + 0x10, "\x01\x02\x03\x04", 4) == 0, "big-endian in host memory");
    Expect (Mac2HostAddr (0x80123456) == pSpace + 0x123456, "Mac2HostAddr() of a dirty pointer lands in the space");
    Expect (get_virtual_address (pSpace + 0x123456) == 0x123456, "and back, a clean Mac address");
    Expect (get_real_address (0xFFFFFFFC) == pSpace + 0xFFFFFC, "nothing leaves the 16 MB: the last long is $FFFFFC");

    printf ("=== the Mac II's sound chip, routed ===\n");
    put_byte (0x00f14000, 0x11);
    Expect (s_nAscWrites == 0 && pSpace[0xf14000] == 0x11, "with ASCBus off its window is memory, as before");
    ASCBus = true;
    put_byte (0x00f14000, 0x22);
    Expect (s_nAscWrites == 1 && pSpace[0xf14000] == 0x11, "on: a write to FIFO A reaches the chip, not memory");
    Expect (get_byte (0x50f14804) == 0xA5 && s_nAscReads == 1 && s_nAscLast == 0x50f14804,
            "a read of its status, by the IIci's 32-bit form, reaches it too");
    put_long (0x00123456, 0x0BADF00D);
    Expect (get_long (0x00123456) == 0x0BADF00D && s_nAscReads == 1 && s_nAscWrites == 1,
            "anything else is memory still");
    ASCBus = false;

    MEMAddrMask = 0xffffffff;
    Expect (do_get_real_address (0xAB123456) == (uint8 *) MEMBaseDiff + 0xAB123456u,
            "32-bit mode: the high byte counts again (no access, only the address)");
    free (pSpace);
}

/*
 *  The ROM facts 0036 relies on
 */

static long Find (const uint8 *pRom, long nFrom, long nTo, const uint8 *pPattern, size_t nLen, unsigned *pCount)
{
    long nFirst = -1;
    *pCount = 0;
    for (long i = nFrom; i + (long) nLen <= nTo; i++)
    {
        if (memcmp (pRom + i, pPattern, nLen) == 0)
        {
            if (nFirst < 0)
            {
                nFirst = i;
            }
            (*pCount)++;
        }
    }
    return nFirst;
}

static unsigned Word (const uint8 *p) { return (p[0] << 8) | p[1]; }

static void CheckRom (const char *pFile)
{
    FILE *f = fopen (pFile, "rb");
    if (f == 0)
    {
        printf ("  skip  %s (not in this tree)\n", pFile + 6);
        return;
    }
    static uint8 Rom[0x100000];
    const long nSize = (long) fread (Rom, 1, sizeof Rom, f);
    fclose (f);
    char What[200];
    snprintf (What, sizeof What, "%s: a ROM, checksum %02X%02X%02X%02X, version %04X", pFile + 22,
              Rom[0], Rom[1], Rom[2], Rom[3], Word (Rom + 8));
    Expect (nSize >= 0x80000 && Word (Rom + 8) == 0x067C, What);

    static const uint8 StartMode[] = {0x08, 0x29, 0x00, 0x00, 0xff, 0xe7, 0x67, 0x06, 0x41, 0xfa};
    static const uint8 SwapTable[] = {0x30, 0x3b, 0x02, 0x0c};
    static const uint8 Mmu32Bit[]  = {0x11, 0xfc, 0x00, 0x01, 0x0c, 0xb2};
    unsigned nCount;
    const long nStart = Find (Rom, 0x2000, 0x10000, StartMode, sizeof StartMode, &nCount);
    Expect (nStart > 0 && nCount == 1, "  InitMMUGlobals' start-mode test, once");
    if (nStart <= 0)
    {
        return;
    }
    const long nSwap32 = nStart + 10 + (int16) Word (Rom + nStart + 10);
    Expect (Word (Rom + nSwap32) == 0x7001 && Word (Rom + nSwap32 + 2) == 0x4E75,
            "  its lea reaches Swap32Only: moveq #1,d0; rts");
    const long nTable = Find (Rom, nStart, nStart + 0x40, SwapTable, sizeof SwapTable, &nCount);
    Expect (nTable > 0, "  the swap table follows");
    if (nTable > 0)
    {
        const long nEntries = nTable + 2 + 0x0c;
        const long nNoMmu = nEntries + (int16) Word (Rom + nEntries);
        Expect (Word (Rom + nNoMmu) == 0x4E75, "  its \"No MMU\" entry is an rts, which 0036 replaces");
    }
    const long nMmu32 = Find (Rom, nStart - 0x40, nStart, Mmu32Bit, sizeof Mmu32Bit, &nCount);
    Expect (nMmu32 > 0 && nCount == 1, "  move.b #true32b,MMU32bit precedes it, once");
}

int main (void)
{
    CheckMap ();

    printf ("=== the ROMs of qemu/sd-contents, when present ===\n");
    CheckRom ("../../qemu/sd-contents/okapia.rom");
    CheckRom ("../../qemu/sd-contents/macIIci.rom");

    printf ("\n%u failure(s)\n", s_nFailures);
    return s_nFailures == 0 ? 0 : 1;
}
