//
// okapia_rom.cpp — what a ROM file is, and which disks it can start.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//

#include "okapia_rom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const unsigned long PPC_ROM_SIZE  = 4ul * 1024 * 1024;
static const unsigned long NANOKERNEL_ID = 0x30D064;
// The largest file read whole: a New World "Mac OS ROM" is under 4 MB.
static const unsigned long ROM_READ_MAX  = 8ul * 1024 * 1024;

static const unsigned QUADRA_CHECKSUM = 0xF1ACAD13u;
static const unsigned SE_CHECKSUM     = 0xB2E362A8u;
static const unsigned MACII_CHECKSUM  = 0x9779D2C4u;

bool RomLooksLikeOne (const char *pName, unsigned long nBytes)
{
    const char *pDot = strrchr (pName, '.');
    const bool bNamed = pDot != 0 && strcasecmp (pDot, ".rom") == 0;
    // 64 KB (the first Macintosh) to 4 MB, and a New World file is under 4 MB.
    return bNamed || (nBytes >= 64ul * 1024 && nBytes <= PPC_ROM_SIZE
                      && (nBytes & (nBytes - 1)) == 0);
}

static unsigned Be16 (const unsigned char *p)
{
    return (unsigned) p[0] << 8 | p[1];
}

static unsigned Be32 (const unsigned char *p)
{
    return (unsigned) p[0] << 24 | (unsigned) p[1] << 16 | (unsigned) p[2] << 8 | p[3];
}

static void Say (char *pOut, size_t nSize, const char *pText)
{
    snprintf (pOut, nSize, "%s", pText);
}

void RomIdentifyBytes (const unsigned char *pData, unsigned long nBytes, TRomFacts *pFacts)
{
    memset (pFacts, 0, sizeof *pFacts);
    pFacts->nBytes = (unsigned) nBytes;
    pFacts->Kind = RomUnusable;

    if (nBytes < 16)
    {
        pFacts->Verdict = RomTooSmall;
        Say (pFacts->Identity, sizeof pFacts->Identity, "not a ROM");
        Say (pFacts->Detail, sizeof pFacts->Detail, "too small");
        return;
    }

    // New World: a "Mac OS ROM" file. SheepShaver decodes it at start
    // (DecodeROM, rom_patches.cpp:148); every one starts Mac OS 8.1 to 9.0.4.
    if (memcmp (pData, "<CHRP-BOOT>", 11) == 0)
    {
        pFacts->Kind = RomPowerPCNewWorld;
        pFacts->Verdict = RomUsable;
        pFacts->bRecommended = true;
        pFacts->nFirstSystem = 810;
        pFacts->nLastSystem = ROM_LAST_SYSTEM;
        Say (pFacts->Identity, sizeof pFacts->Identity, "New World Mac OS ROM");
        Say (pFacts->Detail, sizeof pFacts->Detail, "NewWorld");
        return;
    }

    // Old World: the nanokernel's name decides (SheepShaver/src/rom_patches.cpp:682).
    if (nBytes == PPC_ROM_SIZE)
    {
        static const char *const Names[] =
            { "Boot TNT", "Boot Alchemy", "Boot Zanzibar", "Boot Gazelle", "Boot Gossamer", "NewWorld" };
        const char *pId = (const char *) pData + NANOKERNEL_ID;
        for (const char *pName : Names)
        {
            if (strncmp (pId, pName, strlen (pName)) == 0)
            {
                const char *pShort = strncmp (pName, "Boot ", 5) == 0 ? pName + 5 : pName;
                const bool bNew = strcmp (pShort, "NewWorld") == 0;
                pFacts->Kind = bNew ? RomPowerPCNewWorld : RomPowerPCOldWorld;
                pFacts->Verdict = RomUsable;
                pFacts->bRecommended = true;
                pFacts->nFirstSystem = bNew ? 810 : 752;
                pFacts->nLastSystem = ROM_LAST_SYSTEM;
                snprintf (pFacts->Identity, sizeof pFacts->Identity, "PowerPC ROM, %s nanokernel", pShort);
                Say (pFacts->Detail, sizeof pFacts->Detail, pShort);
                return;
            }
        }
        pFacts->Verdict = RomUnknownNanokernel;
        Say (pFacts->Identity, sizeof pFacts->Identity, "PowerPC ROM with an unknown nanokernel");
        Say (pFacts->Detail, sizeof pFacts->Detail, "4 MB, unknown nanokernel");
        return;
    }

    // 68k: the version word at offset 8 (BasiliskII/src/rom_patches.cpp:838),
    // and the checksum, the sum of every 16-bit word from offset 4.
    const unsigned nStored = Be32 (pData);
    unsigned nSum = 0;
    for (unsigned long i = 4; i + 1 < nBytes; i += 2)
    {
        nSum += Be16 (pData + i);
    }
    const unsigned nVersion = Be16 (pData + 8);
    pFacts->nChecksum = nStored;

    const char *pIdentity = "unknown ROM";
    switch (nVersion)
    {
    case 0x0000: pIdentity = "64K ROM, original Macintosh";  break;
    case 0x0075: pIdentity = "Mac Plus ROM";                 break;
    case 0x0276: pIdentity = "SE / Classic ROM";             break;
    case 0x0178: pIdentity = "Mac II ROM, not 32-bit clean"; break;
    case 0x067C: pIdentity = "32-bit clean ROM";             break;
    default:                                                 break;
    }
    // Only checksums read from real files are named; the rest is said by the
    // version word alone.
    if (nStored == QUADRA_CHECKSUM)     pIdentity = "Quadra/Centris 610, 650, 800 ROM (1993)";
    else if (nStored == 0x368CADFEu)    pIdentity = "Mac IIci ROM";
    else if (nStored == SE_CHECKSUM)    pIdentity = "Macintosh SE ROM (1987)";
    else if (nStored == MACII_CHECKSUM) pIdentity = "Macintosh II ROM (1987)";
    Say (pFacts->Identity, sizeof pFacts->Identity, pIdentity);

    // The two that are not 32-bit clean and still start, on the 24-bit mask:
    // their patches are at fixed offsets, so only these very ROMs, whole.
    if (   (nVersion == 0x0276 && nStored == SE_CHECKSUM)
        || (nVersion == 0x0178 && nStored == MACII_CHECKSUM))
    {
        if (nSum != nStored || nBytes != 256 * 1024)
        {
            pFacts->Verdict = RomChecksumMismatch;
            Say (pFacts->Detail, sizeof pFacts->Detail, "damaged (checksum)");
            return;
        }
        const bool bSE = nVersion == 0x0276;
        pFacts->Kind = bSE ? Rom68kSE : Rom68kMacII;
        pFacts->Verdict = RomUsable;
        pFacts->nFirstSystem = bSE ? 100 : 410;
        pFacts->nLastSystem = bSE ? 400 : 608;
        Say (pFacts->Detail, sizeof pFacts->Detail,
             bSE ? "Systems 1.0 to 4.0" : "Systems 4.1 to 6.0.8");
        return;
    }

    if (nVersion != 0x067C)
    {
        pFacts->Verdict = nVersion == 0x0000 || nVersion == 0x0075 || nVersion == 0x0276
                          || nVersion == 0x0178 ? RomNot32BitClean : RomUnknown;
        Say (pFacts->Detail, sizeof pFacts->Detail,
             pFacts->Verdict == RomNot32BitClean ? "not 32-bit clean" : "not a ROM Okapia knows");
        return;
    }
    if (nSum != nStored)
    {
        pFacts->Verdict = RomChecksumMismatch;
        Say (pFacts->Detail, sizeof pFacts->Detail, "damaged (checksum)");
        return;
    }
    pFacts->Kind = Rom68k;
    pFacts->Verdict = RomUsable;
    pFacts->bRecommended = nStored == QUADRA_CHECKSUM;
    pFacts->nFirstSystem = 701;
    pFacts->nLastSystem = 810;
    Say (pFacts->Detail, sizeof pFacts->Detail, "32-bit clean");
}

TRomKind RomForSystem (unsigned nSystem, bool bMFS, bool bSE, bool bMacII)
{
    if (bMFS)
    {
        return bSE ? Rom68kSE : Rom68k;
    }
    if (nSystem == 0 || nSystem >= 700)
    {
        return Rom68k;
    }
    if (nSystem < 410)
    {
        return bSE ? Rom68kSE : bMacII && nSystem >= 300 ? Rom68kMacII : Rom68k;
    }
    // Without the Mac II's: System 6 from 6.0.4 in 24-bit mode on the 32-bit
    // clean ROM, as the IIci it is announced as (its PTCH $67C came with 6.0.4)
    return bMacII ? Rom68kMacII : nSystem >= 604 || !bSE ? Rom68k : Rom68kSE;
}

bool RomIdentify (const char *pHostPath, TRomFacts *pFacts)
{
    memset (pFacts, 0, sizeof *pFacts);
    FILE *pFile = fopen (pHostPath, "rb");
    if (pFile == 0)
    {
        return false;
    }
    // Unbuffered, so that fread below is one f_read of the whole file, which
    // FatFs reads a cluster at a time. Buffered it was one card command per KB:
    // Circle's newlib is built without HAVE_BLKSIZE, so a FILE's buffer is
    // BUFSIZ, 1 KB, and a 4 MB ROM took 2 s (docs/topics/storage.md).
    setvbuf (pFile, 0, _IONBF, 0);
    fseek (pFile, 0, SEEK_END);
    const long nSize = ftell (pFile);
    fseek (pFile, 0, SEEK_SET);
    if (nSize <= 0 || (unsigned long) nSize > ROM_READ_MAX)
    {
        fclose (pFile);
        RomIdentifyBytes ((const unsigned char *) "", 0, pFacts);
        pFacts->nBytes = nSize > 0 ? (unsigned) nSize : 0;
        if (nSize > 0)
        {
            pFacts->Verdict = RomUnknown;
            Say (pFacts->Identity, sizeof pFacts->Identity, "too large to be a ROM");
            Say (pFacts->Detail, sizeof pFacts->Detail, "too large to be a ROM");
        }
        return true;
    }
    unsigned char *pData = (unsigned char *) malloc ((size_t) nSize);
    const bool bRead = pData != 0 && fread (pData, 1, (size_t) nSize, pFile) == (size_t) nSize;
    fclose (pFile);
    if (!bRead)
    {
        free (pData);
        return false;
    }
    RomIdentifyBytes (pData, (unsigned long) nSize, pFacts);
    free (pData);
    return true;
}

/*
 *  A disk, against the ROMs at hand
 */
TDiskJudgement DiskJudge (bool bHfs, bool bBootable, unsigned nSystem, TDiskFlavour Flavour,
                          const TRomFacts *p68k, const TRomFacts *pPowerPC)
{
    TDiskJudgement J;
    memset (&J, 0, sizeof J);
    if (!bHfs)
    {
        J.Verdict = DiskData;
        return J;
    }
    if (!bBootable)
    {
        J.Verdict = DiskNoSystem;
        return J;
    }
    if (Flavour == FlavourUnreadable || nSystem == 0)
    {
        J.Verdict = DiskUnreadable;
        return J;
    }
    if (nSystem > ROM_LAST_SYSTEM)
    {
        J.Verdict = DiskTooNew;
        return J;
    }
    const bool b68k = p68k != 0 && p68k->Verdict == RomUsable;
    const bool bPpc = pPowerPC != 0 && pPowerPC->Verdict == RomUsable;
    const bool bPpcStarts = bPpc && pPowerPC->nFirstSystem <= nSystem;

    switch (Flavour)
    {
    case Flavour68k:
        J.Verdict = b68k ? DiskStarts68k : DiskNeeds68k;
        J.bOtherPowerPCUseless = !b68k && bPpc;
        break;

    case FlavourPowerPC:
        if (bPpcStarts)
        {
            J.Verdict = DiskStartsPowerPC;
        }
        else if (bPpc)
        {
            J.Verdict = DiskPowerPCTooOld;
            J.nPowerPCFloor = pPowerPC->nFirstSystem;
        }
        else
        {
            J.Verdict = DiskNeedsPowerPC;
            J.bOther68kUseless = b68k;
        }
        break;

    default:                            // universal: either engine
        if (b68k && bPpcStarts)
            J.Verdict = DiskStartsBoth;
        else if (b68k)
            J.Verdict = DiskStarts68k;
        else if (bPpcStarts)
            J.Verdict = DiskStartsPowerPC;
        else if (bPpc)
        {
            J.Verdict = DiskPowerPCTooOld;
            J.nPowerPCFloor = pPowerPC->nFirstSystem;
        }
        else
            J.Verdict = DiskNeedsAny;
        break;
    }
    return J;
}

bool DiskJudgementStarts (const TDiskJudgement &J)
{
    return J.Verdict == DiskStarts68k || J.Verdict == DiskStartsPowerPC
        || J.Verdict == DiskStartsBoth;
}

/*
 *  A ROM's short name and version, for the boot menu
 */
void RomLabelBytes (const unsigned char *pHeader, unsigned long nBytes, const char *pNanokernel,
                    char *pName, size_t nNameSize, char *pVersion, size_t nVersionSize)
{
    Say (pName, nNameSize, "");
    Say (pVersion, nVersionSize, "");
    if (nBytes >= 11 && memcmp (pHeader, "<CHRP-BOOT>", 11) == 0)
    {
        // A "Mac OS ROM" copied as a plain file: its version was in the
        // resource fork ('vers' 1), which a copy to the card does not keep.
        Say (pName, nNameSize, "Mac OS ROM");
        return;
    }
    if (nBytes < 0x14)
    {
        return;
    }

    // Named by checksum only where the machine is established: the ROMs
    // Okapia was measured with (docs/topics/engine-68k.md), and the Power
    // Macintosh 7200/7500/8500/9500's in the Technical Notes' ROM table
    // (96CD923D, $077D.28F1). Any other is named by its family.
    const unsigned nChecksum = Be32 (pHeader);
    const unsigned nMajor    = Be16 (pHeader + 8);
    const unsigned nMinor    = Be16 (pHeader + 0x12);
    static const struct { unsigned nChecksum; const char *pName; } Known[] =
    {
        { QUADRA_CHECKSUM, "Quadra 650" },
        { 0x368CADFEu,     "Mac IIci" },
        { 0xB2E362A8u,     "Mac SE" },
        { 0x96CD923Du,     "Power Mac 9500" },
    };
    const char *pKnown = 0;
    for (const auto &k : Known)
    {
        if (k.nChecksum == nChecksum)
        {
            pKnown = k.pName;
        }
    }
    if (pKnown != 0)
    {
        Say (pName, nNameSize, pKnown);
    }
    else if (nMajor == 0x077D && pNanokernel != 0 && strncmp (pNanokernel, "Boot ", 5) == 0)
    {
        // The nanokernel's name is the board's code name: TNT, Gazelle...
        char Code[16];
        size_t n = 0;
        while (n + 1 < sizeof Code && pNanokernel[5 + n] > ' ' && pNanokernel[5 + n] < 0x7F)
        {
            Code[n] = pNanokernel[5 + n];
            n++;
        }
        Code[n] = '\0';
        snprintf (pName, nNameSize, "Power Mac %s", Code);
    }
    else
    {
        switch (nMajor)
        {
        case 0x0075: Say (pName, nNameSize, "Mac Plus"); break;
        case 0x0276: Say (pName, nNameSize, "Mac SE");   break;
        case 0x0178: Say (pName, nNameSize, "Mac II");   break;
        default:                                         break;
        }
    }

    // The minor version came with the 32-bit clean ROMs; the older ones leave
    // the word at 0, and their major version is all there is.
    if (nMajor == 0x067C || nMajor == 0x077D)
    {
        snprintf (pVersion, nVersionSize, "$%04X.%04X", nMajor, nMinor);
    }
    else if (pName != 0 && nNameSize > 0 && pName[0] != '\0')
    {
        snprintf (pVersion, nVersionSize, "$%04X", nMajor);
    }
}

bool RomLabel (const char *pHostPath, char *pName, size_t nNameSize,
               char *pVersion, size_t nVersionSize)
{
    Say (pName, nNameSize, "");
    Say (pVersion, nVersionSize, "");
    FILE *pFile = fopen (pHostPath, "rb");
    if (pFile == 0)
    {
        return false;
    }
    unsigned char Header[32];
    const unsigned long nGot = (unsigned long) fread (Header, 1, sizeof Header, pFile);
    char Nanokernel[24] = "";
    if (fseek (pFile, 0, SEEK_END) == 0 && (unsigned long) ftell (pFile) == PPC_ROM_SIZE
        && fseek (pFile, (long) NANOKERNEL_ID, SEEK_SET) == 0)
    {
        const size_t n = fread (Nanokernel, 1, sizeof Nanokernel - 1, pFile);
        Nanokernel[n] = '\0';
    }
    fclose (pFile);
    RomLabelBytes (Header, nGot, Nanokernel, pName, nNameSize, pVersion, nVersionSize);
    return true;
}

unsigned RomNanoKernel2 (const unsigned char *pImage, unsigned long nBytes, unsigned long *pOffset)
{
    const unsigned long CONFIG_INFO = 0x30d000;
    if (nBytes < CONFIG_INFO + 0x50)
    {
        return 0;
    }
    const unsigned long nCode = Be32 (pImage + CONFIG_INFO + 0x4c);
    // Checked before it is added: a damaged image's offset must not wrap.
    if (nCode > nBytes - CONFIG_INFO || nBytes - CONFIG_INFO - nCode < 6)
    {
        return 0;
    }
    const unsigned long nKernel = CONFIG_INFO + nCode;
    const unsigned nVersion = (unsigned) pImage[nKernel + 4] << 8 | pImage[nKernel + 5];
    if ((Be32 (pImage + nKernel) >> 26) != 18 || (nVersion >> 8) != 2)
    {
        return 0;
    }
    if (pOffset != 0)
    {
        *pOffset = nKernel;
    }
    return nVersion;
}
