//
// check_rom.cpp — what a ROM file is, and which disks the ROMs start.
//
// The installer's cases (okapia-installer core/src/rom.rs), on bytes built
// here, and its disk verdicts (verdict_for), on every flavour against every
// pair of ROMs; then the ROMs of qemu/sd-contents, when the tree has them.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//

#include "okapia_rom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static unsigned s_nFailures;

static void Expect (bool bOK, const char *pWhat)
{
    printf ("  %s  %s\n", bOK ? "ok  " : "FAIL", pWhat);
    if (!bOK)
        s_nFailures++;
}

// A 68k ROM of this version word and size, its checksum right unless damaged.
static std::vector<unsigned char> Make68k (unsigned nVersion, size_t nSize, bool bDamaged = false)
{
    std::vector<unsigned char> D (nSize, 0);
    for (size_t i = 16; i < nSize; i++)
        D[i] = (unsigned char) (i * 7 + 3);
    D[8] = (unsigned char) (nVersion >> 8);
    D[9] = (unsigned char) nVersion;
    unsigned nSum = 0;
    for (size_t i = 4; i + 1 < nSize; i += 2)
        nSum += (unsigned) D[i] << 8 | D[i + 1];
    const unsigned nStored = bDamaged ? nSum + 1 : nSum;
    D[0] = (unsigned char) (nStored >> 24);
    D[1] = (unsigned char) (nStored >> 16);
    D[2] = (unsigned char) (nStored >> 8);
    D[3] = (unsigned char) nStored;
    return D;
}

// A 256 KB ROM of this version word whose stored checksum is a given one, and
// right (its words made to sum to it), unless damaged: the SE's and the Mac
// II's are recognised by theirs.
static std::vector<unsigned char> MakeKnown (unsigned nVersion, unsigned nChecksum, bool bDamaged = false)
{
    std::vector<unsigned char> D (256 * 1024, 0);
    D[8] = (unsigned char) (nVersion >> 8);
    D[9] = (unsigned char) nVersion;
    unsigned nLeft = nChecksum - nVersion;
    size_t i = 16;
    while (nLeft >= 0xFFFF)
    {
        D[i] = D[i + 1] = 0xFF;
        nLeft -= 0xFFFF;
        i += 2;
    }
    D[i] = (unsigned char) (nLeft >> 8);
    D[i + 1] = (unsigned char) nLeft;
    if (bDamaged)
        D[i + 3] ^= 1;
    D[0] = (unsigned char) (nChecksum >> 24);
    D[1] = (unsigned char) (nChecksum >> 16);
    D[2] = (unsigned char) (nChecksum >> 8);
    D[3] = (unsigned char) nChecksum;
    return D;
}

static TRomFacts Facts (const std::vector<unsigned char> &D)
{
    TRomFacts F;
    RomIdentifyBytes (D.data (), D.size (), &F);
    return F;
}

int main ()
{
    printf ("=== ROMs ===\n");
    {
        // A NanoKernel 2 is found from ConfigInfo's KernelCodeOffset; a damaged
        // offset, even one that would wrap past 4 GB, is no kernel and no read
        // outside the image.
        std::vector<unsigned char> R (4 << 20, 0);
        const unsigned long ci = 0x30d000, k = 0x310000;
        auto Put32 = [&R] (unsigned long a, unsigned long v) { R[a] = v >> 24; R[a + 1] = v >> 16; R[a + 2] = v >> 8; R[a + 3] = v; };
        Put32 (ci + 0x4c, k - ci);
        Put32 (k, 0x48000100);                          // b +0x100
        R[k + 4] = 0x02; R[k + 5] = 0x21;
        unsigned long nAt = 0;
        Expect (RomNanoKernel2 (R.data (), R.size (), &nAt) == 0x0221 && nAt == k, "NanoKernel 2.21 found at its offset");
        R[k + 4] = 0x01;
        Expect (RomNanoKernel2 (R.data (), R.size (), 0) == 0, "NanoKernel 1 is not 2");
        R[k + 4] = 0x02;
        Put32 (ci + 0x4c, 0x7f000000);
        Expect (RomNanoKernel2 (R.data (), R.size (), 0) == 0, "an offset past the image is refused");
        Put32 (ci + 0x4c, 0xfffffffc);
        Expect (RomNanoKernel2 (R.data (), R.size (), 0) == 0, "an offset that would wrap is refused");
        Put32 (ci + 0x4c, (4 << 20) - ci - 4);
        Expect (RomNanoKernel2 (R.data (), R.size (), 0) == 0, "a kernel whose version word is past the end is refused");
        Expect (RomNanoKernel2 (R.data (), 0x300000, 0) == 0, "an image too short for ConfigInfo is refused");
    }
    {
        const TRomFacts F = Facts (Make68k (0x067C, 1024 * 1024));
        Expect (F.Kind == Rom68k && F.Verdict == RomUsable && !F.bRecommended,
                "a 32-bit clean ROM is usable, and not the Quadra's by its checksum");
        Expect (F.nFirstSystem == 701 && F.nLastSystem == 810, "a 68k ROM starts System 7.0.1 to Mac OS 8.1");
    }
    {
        const TRomFacts F = Facts (Make68k (0x0178, 256 * 1024));
        Expect (F.Kind == RomUnusable && F.Verdict == RomNot32BitClean,
                "a $0178 ROM other than the Mac II's (the IIx's) is refused: its patches are at fixed offsets");
    }
    {
        const TRomFacts F = Facts (MakeKnown (0x0276, 0xB2E362A8u));
        Expect (F.Kind == Rom68kSE && F.Verdict == RomUsable && F.nFirstSystem == 100 && F.nLastSystem == 400,
                "the SE's ROM (B2E362A8) is usable, for Systems 1.0 to 4.0");
        const TRomFacts G = Facts (MakeKnown (0x0178, 0x9779D2C4u));
        Expect (G.Kind == Rom68kMacII && G.Verdict == RomUsable && G.nFirstSystem == 410 && G.nLastSystem == 608,
                "the Mac II's (9779D2C4), for Systems 4.1 to 6.0.8");
        const TRomFacts H = Facts (MakeKnown (0x0178, 0x9779D2C4u, true));
        Expect (H.Kind == RomUnusable && H.Verdict == RomChecksumMismatch, "a damaged one is refused by its checksum");
    }
    {
        const TRomFacts F = Facts (Make68k (0x067C, 512 * 1024, true));
        Expect (F.Kind == RomUnusable && F.Verdict == RomChecksumMismatch, "a damaged ROM is refused by its checksum");
    }
    {
        std::vector<unsigned char> D (4 * 1024 * 1024, 0);
        memcpy (D.data () + 0x30D064, "Boot Gazelle", 12);
        const TRomFacts F = Facts (D);
        Expect (F.Kind == RomPowerPCOldWorld && F.Verdict == RomUsable && F.nFirstSystem == 752,
                "a 4 MB ROM is read for its nanokernel: Gazelle, Mac OS 7.5.2 and later");
        Expect (strcmp (F.Detail, "Gazelle") == 0, "and named by it");
        memcpy (D.data () + 0x30D064, "Boot Mystery", 12);
        Expect (Facts (D).Verdict == RomUnknownNanokernel, "an unknown nanokernel is refused");
    }
    {
        std::vector<unsigned char> D (2 * 1024 * 1024, 0);
        memcpy (D.data (), "<CHRP-BOOT>", 11);
        const TRomFacts F = Facts (D);
        Expect (F.Kind == RomPowerPCNewWorld && F.nFirstSystem == 810,
                "a <CHRP-BOOT> file is New World: Mac OS 8.1 and later");
    }
    {
        std::vector<unsigned char> D (8, 0);
        Expect (Facts (D).Verdict == RomTooSmall, "eight bytes are not a ROM");
    }

    printf ("=== disks against the ROMs ===\n");
    TRomFacts M68k = Facts (Make68k (0x067C, 1024 * 1024));
    std::vector<unsigned char> Old (4 * 1024 * 1024, 0);
    memcpy (Old.data () + 0x30D064, "Boot TNT", 8);
    TRomFacts OldWorld = Facts (Old);
    std::vector<unsigned char> New (1024 * 1024, 0);
    memcpy (New.data (), "<CHRP-BOOT>", 11);
    TRomFacts NewWorld = Facts (New);

    Expect (DiskJudge (false, false, 0, FlavourUnreadable, &M68k, &OldWorld).Verdict == DiskData,
            "not HFS: a data disk");
    Expect (DiskJudge (true, false, 0, FlavourUnreadable, &M68k, 0).Verdict == DiskNoSystem,
            "HFS without a System Folder: a data disk");
    Expect (DiskJudge (true, true, 0, FlavourUnreadable, &M68k, 0).Verdict == DiskUnreadable,
            "a System whose version cannot be read");
    Expect (DiskJudge (true, true, 922, FlavourPowerPC, &M68k, &OldWorld).Verdict == DiskTooNew,
            "Mac OS 9.2.2 is later than Okapia starts");
    Expect (DiskJudge (true, true, 712, Flavour68k, &M68k, 0).Verdict == DiskStarts68k,
            "System 7.1.2 starts with the 68k ROM");
    {
        const TDiskJudgement J = DiskJudge (true, true, 712, Flavour68k, 0, &OldWorld);
        Expect (J.Verdict == DiskNeeds68k && J.bOtherPowerPCUseless,
                "and without it needs one, the PowerPC ROM of no use to it");
    }
    Expect (DiskJudge (true, true, 860, FlavourPowerPC, 0, &OldWorld).Verdict == DiskStartsPowerPC,
            "Mac OS 8.6 starts with an Old World ROM");
    {
        const TDiskJudgement J = DiskJudge (true, true, 860, FlavourPowerPC, &M68k, 0);
        Expect (J.Verdict == DiskNeedsPowerPC && J.bOther68kUseless,
                "and without one needs it, the 68k ROM of no use to it");
    }
    Expect (DiskJudge (true, true, 761, FlavourUniversal, &M68k, &OldWorld).Verdict == DiskStartsBoth,
            "7.6.1, universal, starts with either: the boot menu chooses");
    {
        const TDiskJudgement J = DiskJudge (true, true, 761, FlavourUniversal, 0, &NewWorld);
        Expect (J.Verdict == DiskPowerPCTooOld && J.nPowerPCFloor == 810,
                "a New World ROM does not start 7.6.1: it needs 8.1 or later");
    }
    Expect (DiskJudge (true, true, 761, FlavourUniversal, &M68k, &NewWorld).Verdict == DiskStarts68k,
            "but the 68k ROM beside it does");
    Expect (DiskJudge (true, true, 761, FlavourUniversal, 0, 0).Verdict == DiskNeedsAny,
            "with no ROM at all it needs one or the other");

    printf ("=== which 68k ROM starts a System ===\n");
    Expect (RomForSystem (330, false, true, true) == Rom68kSE, "3.3: the SE's, with both at hand");
    Expect (RomForSystem (330, false, false, true) == Rom68kMacII, "3.3 without it: the Mac II's, which starts 3.0 and later");
    Expect (RomForSystem (210, false, false, true) == Rom68k, "2.1 without it: not the Mac II's, whose QuickDraw stops 1.x and 2.x");
    Expect (RomForSystem (410, false, true, true) == Rom68kMacII, "4.1, the first Mac II System: the Mac II's");
    Expect (RomForSystem (608, false, true, true) == Rom68kMacII, "6.0.8: the Mac II's");
    Expect (RomForSystem (608, false, true, false) == Rom68k, "6.0.8 without it: the 32-bit clean one, in 24-bit mode");
    Expect (RomForSystem (603, false, true, false) == Rom68kSE, "6.0.3 without it: the SE's (no PTCH $67C before 6.0.4)");
    Expect (RomForSystem (701, false, true, true) == Rom68k, "7.0.1: the 32-bit clean one");
    Expect (RomForSystem (0, true, true, true) == Rom68kSE, "an MFS volume: the SE's, which reads MFS");
    Expect (RomForSystem (0, false, true, true) == Rom68k, "an unknown System: what the preferences name");

    printf ("=== the ROMs of qemu/sd-contents, when present ===\n");
    static const struct { const char *pFile; TRomKind Kind; } Real[] =
    {
        { "../../qemu/sd-contents/okapia.rom", Rom68k },
        { "../../qemu/sd-contents/macIIci.rom", Rom68k },
        { "../../qemu/sd-contents/macse.rom", Rom68kSE },
        { "../../qemu/sd-contents/powermac9600v1.rom", RomPowerPCOldWorld },
        { "../../qemu/sd-contents/macosrom16.rom", RomPowerPCNewWorld },
    };
    for (const auto &R : Real)
    {
        TRomFacts F;
        if (!RomIdentify (R.pFile, &F))
        {
            printf ("  skip  %s (not in this tree)\n", R.pFile + 6);
            continue;
        }
        char What[160];
        snprintf (What, sizeof What, "%s: %s", R.pFile + 22, F.Identity);
        Expect (F.Kind == R.Kind, What);
    }

    printf ("\nA ROM's name and version, for the boot menu\n");
    {
        auto Label = [] (const std::vector<unsigned char> &D, const char *pNk, const char *pName, const char *pVers)
        {
            char Name[32], Version[16];
            RomLabelBytes (D.data (), D.size (), pNk, Name, sizeof Name, Version, sizeof Version);
            return strcmp (Name, pName) == 0 && strcmp (Version, pVers) == 0;
        };
        std::vector<unsigned char> H (32, 0);
        auto Header = [&] (unsigned nSum, unsigned nMajor, unsigned nMinor)
        {
            H.assign (32, 0);
            H[0] = nSum >> 24; H[1] = nSum >> 16; H[2] = nSum >> 8; H[3] = nSum;
            H[8] = nMajor >> 8; H[9] = nMajor;
            H[0x12] = nMinor >> 8; H[0x13] = nMinor;
            return H;
        };
        Expect (Label (Header (0xF1ACAD13, 0x067C, 0x23F2), "", "Quadra 650", "$067C.23F2"),
                "the Quadra ROM: its name and $major.minor");
        Expect (Label (Header (0x96CD923D, 0x077D, 0x28F1), "Boot TNT 0.1p", "Power Mac 9500", "$077D.28F1"),
                "the 9500's: named by checksum before its nanokernel");
        Expect (Label (Header (0x12345678, 0x077D, 0x40F2), "Boot Gazelle 1.0", "Power Mac Gazelle", "$077D.40F2"),
                "another Old World: its board's code name");
        Expect (Label (Header (0x12345678, 0x067C, 0x1234), "", "", "$067C.1234"),
                "an unknown 32-bit clean ROM: the version alone");
        Expect (Label (Header (0x9779D2C4, 0x0178, 0x0000), "", "Mac II", "$0178"),
                "a Mac II ROM: no minor version before the 32-bit clean ones");
        std::vector<unsigned char> Chrp (32, 0);
        memcpy (Chrp.data (), "<CHRP-BOOT>", 11);
        Expect (Label (Chrp, "", "Mac OS ROM", ""), "a New World file copied plain: its name, no version");
        std::vector<unsigned char> Short (8, 0);
        Expect (Label (Short, "", "", ""), "eight bytes: nothing said");
    }

    printf ("\n%u failure(s)\n", s_nFailures);
    return s_nFailures == 0 ? 0 : 1;
}
