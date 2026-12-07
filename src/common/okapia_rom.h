//
// okapia_rom.h — what a ROM file is, and which disks it can start.
//
// The rules of scripts/check-rom.py, in C++ so the welcome page can say at once
// what a file it is given will do (docs/topics/desktop.md):
//
// - 68k, for Basilisk II: the word at offset 8 must be 0x067C, 32-bit clean,
//   which DIRECT_ADDRESSING demands (BasiliskII/src/rom_patches.cpp:838), and
//   the longword at 0 must be the sum of every 16-bit word from offset 4. The
//   Quadra/Centris ROM of 1993 (F1ACAD13) is the one Okapia is tuned for
//   (docs/project/decisions.md). Two that are not 32-bit clean start on the
//   24-bit mask too, the SE's (B2E362A8) and the Mac II's (9779D2C4), for the
//   Systems before 7.0 (patches/macemu/0039, 0041; RomForSystem below).
// - PowerPC, for SheepShaver: a 4 MB image whose nanokernel name, at offset
//   0x30d064, is one of SheepShaver's six (Old World, Mac OS 7.5.2 and later);
//   or a "Mac OS ROM" file, <CHRP-BOOT> (New World), which starts 8.1 and later.
//
// And the disks: which ROM a System needs (HfsFlavourOf), and whether the ROMs
// at hand can start it — the installer's verdict, moved here
// (okapia-installer's verdict_for).
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//
#ifndef _okapia_rom_h
#define _okapia_rom_h

#include <stddef.h>

enum TRomKind
{
    RomUnusable,                        // not a ROM either engine can start
    Rom68k,                             // 32-bit clean: Basilisk II's `rom`
    RomPowerPCOldWorld,                 // 4 MB, a known nanokernel: SheepShaver's `romppc`
    RomPowerPCNewWorld,                 // <CHRP-BOOT>: `romppc`, Mac OS 8.1 and later
    Rom68kSE,                           // the SE's: `romse`, Systems 1.0 to 4.0
    Rom68kMacII                         // the Mac II's: `romii`, Systems 4.1 to 6.x
};

// Why a file is not usable, or that it is.
enum TRomVerdict
{
    RomUsable,
    RomNot32BitClean,                   // a Mac Plus ROM, or an SE or Mac II one Okapia does not patch
    RomChecksumMismatch,                // 32-bit clean but damaged
    RomUnknown,                         // not a ROM anyone knows
    RomUnknownNanokernel,               // 4 MB, but not SheepShaver's
    RomTooSmall
};

struct TRomFacts
{
    TRomKind    Kind;
    TRomVerdict Verdict;
    unsigned    nBytes;
    unsigned    nChecksum;              // 68k: the stored longword at 0
    bool        bRecommended;           // the Quadra ROM; any usable PowerPC one
    // What it starts, as System codes (7.6.1 is 761): 701 to 810 for 68k,
    // 752 (Old World) or 810 (New World) to 904 for PowerPC, 100 to 400 for
    // the SE's, 410 to 608 for the Mac II's; 0 when unusable.
    unsigned    nFirstSystem, nLastSystem;
    char        Identity[64];           // "Quadra/Centris 610, 650, 800 (1993)"
    char        Detail[48];             // "Gazelle", "32-bit clean", or why not
};

// Which 68k ROM starts a System (docs/notes/research/macii-rom.md, "Which ROM
// for which System"): the SE's before 4.1, the Mac II's from 4.1 to 6.x, the
// 32-bit clean one from 7.0, each when the card has it, else the next that
// starts the System: the Mac II's from 3.0, the SE's to 6.0.3, the 32-bit clean
// one System 6 from 6.0.4 in 24-bit mode. nSystem is the System's code, 0 when unknown;
// bMFS an MFS volume, which no inventory reads and only the SE ROM starts.
// Rom68k for the one the preferences name as "rom", what an unknown System gets.
TRomKind RomForSystem (unsigned nSystem, bool bMFS, bool bSE, bool bMacII);

// Reads the file at a host path. False when it cannot be read at all.
bool RomIdentify (const char *pHostPath, TRomFacts *pFacts);

// The same from bytes already read (and the rules' tests).
void RomIdentifyBytes (const unsigned char *pData, unsigned long nBytes, TRomFacts *pFacts);

// What the boot menu says of a ROM file beside the emulator, read from its
// header alone (32 bytes, and a 4 MB file's nanokernel name): a short name,
// "Quadra 650", "Power Mac 9500", "Power Mac Gazelle", or "Mac OS ROM" for a
// New World file; and its version, "$067C.23F2" — the major version at offset
// 8 and the minor at 0x12, as the Macintosh Technical Notes' ROM table and
// Apple System Profiler give it ("$77D.28F1"). Either is "" when the file does
// not say. False when it cannot be read.
bool RomLabel (const char *pHostPath, char *pName, size_t nNameSize,
               char *pVersion, size_t nVersionSize);
void RomLabelBytes (const unsigned char *pHeader, unsigned long nBytes, const char *pNanokernel,
                    char *pName, size_t nNameSize, char *pVersion, size_t nVersionSize);

// A decoded 4 MB PowerPC ROM image's NanoKernel 2: a branch at KernelCodeOffset
// (ConfigInfo +0x4c, ConfigInfo at 0x30d000), its version word (2.xx) after it.
// Returns the version, 0x0221 for 2.21, or 0 for any other kernel, NanoKernel 1
// included, or an offset that leads outside the image; *pOffset gets where it is.
unsigned RomNanoKernel2 (const unsigned char *pImage, unsigned long nBytes, unsigned long *pOffset);

// Whether a file of this size and name is worth asking about: a directory
// listing has disk images and logs too.
bool RomLooksLikeOne (const char *pName, unsigned long nBytes);

// The latest System Okapia starts: Mac OS 9.0.4 (docs/topics/engine-powerpc.md).
static const unsigned ROM_LAST_SYSTEM = 904;

/*
 *  A disk, against the ROMs at hand
 */
enum TDiskVerdict
{
    DiskData,                           // not a startup disk: mounted as data
    DiskNoSystem,                       // HFS, no System Folder
    DiskUnreadable,                     // a System Folder whose version cannot be read
    DiskTooNew,                         // later than 9.0.4
    DiskStarts68k,
    DiskStartsPowerPC,
    DiskStartsBoth,                     // the boot menu chooses
    DiskNeeds68k,                       // a 68k System, no 68k ROM
    DiskNeedsPowerPC,                   // a PowerPC System, no PowerPC ROM
    DiskNeedsAny,
    DiskPowerPCTooOld                   // the PowerPC ROM starts later Systems only
};

struct TDiskJudgement
{
    TDiskVerdict Verdict;
    // The ROM that is there and of no use to this disk, for the sentence that
    // says so ("The PowerPC ROM cannot start it").
    bool         bOther68kUseless, bOtherPowerPCUseless;
    unsigned     nPowerPCFloor;         // DiskPowerPCTooOld: the System it needs
};

// nSystem: the System's code (0 when unreadable), its flavour from
// HfsFlavourOf (0 68k, 1 PowerPC, 2 universal, 3 unreadable, as given by the
// caller); p68k and pPowerPC the usable ROMs at hand, or 0.
enum TDiskFlavour { Flavour68k, FlavourPowerPC, FlavourUniversal, FlavourUnreadable };
TDiskJudgement DiskJudge (bool bHfs, bool bBootable, unsigned nSystem, TDiskFlavour Flavour,
                          const TRomFacts *p68k, const TRomFacts *pPowerPC);

// Whether the judgement lets the disk start.
bool DiskJudgementStarts (const TDiskJudgement &J);

#endif
