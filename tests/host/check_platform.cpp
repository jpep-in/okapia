/*
 * check_platform.cpp — the platform answers nobody sees going wrong.
 *
 * All three are decidable without a card, an emulator or a screen, and all
 * three fail quietly: a preferences line that disappears is noticed the day the
 * setting was needed, a System read as the wrong sort after the boot menu has
 * offered the wrong emulator, and a memory plan that is out by a megabyte gives
 * a Macintosh reading someone else's bytes rather than an error.
 *
 * The preferences half runs against the *real* keyword tables — upstream's
 * common_prefs_items and our platform_prefs_items are linked in, not mocked —
 * so a keyword added to either is covered by these checks the day it is added.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <stdio.h>
#include <initializer_list>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

#include "hfs_volume_okapia.h"
#include "hfsplus_image.h"
extern "C" {
#include "hfs.h"
}
#include "mac_layout.h"
#include "mac_ram_okapia.h"
#include "compositor_okapia.h"
#include "okapia_memmove.h"
#include "video_sizes_okapia.h"
#include "sysdeps.h"
#include "prefs.h"
#include "rom_chime.h"

// prefs_okapia.cpp. Declared here rather than in a header of its own: it has
// exactly one caller in the kernel, SavePrefs(), a few lines below it.
extern unsigned PrefsCollectUnknown (const char *pPath, char *pBuffer, size_t nSize,
                                     unsigned *pnKept);

// prefs_items.cpp calls it from AddPrefsDefaults(); the serial ports are not
// what is under test.
void SysAddSerialPrefs (void) {}

// hfs_volume_okapia.cpp reaches the card through these. Nothing below mounts a
// volume — the flavour rule is asked about a version, not about an image — so
// they only have to exist.
size_t Sys_read (void *fh, void *buffer, long long offset, size_t length)
{
    return pread ((int) (long) fh, buffer, length, (off_t) offset);
}
void *Sys_open (const char *pName, bool, bool)
{
    int nFD = open (pName, O_RDONLY);
    return nFD < 0 ? 0 : (void *) (long) nFD;
}
void Sys_close (void *fh) { close ((int) (long) fh); }

static unsigned s_nFailures;

static void Expect (bool bOK, const char *pWhat)
{
    printf ("  %s %s\n", bOK ? "ok  " : "FAIL ", pWhat);
    if (!bOK)
    {
        s_nFailures++;
    }
}

/*
 *  Preferences: the lines this build does not understand
 */

static const char TMP[] = "check_platform.tmp";

static void Write (const char *pContents)
{
    FILE *f = fopen (TMP, "w");
    fputs (pContents, f);
    fclose (f);
}

static void CheckUnknownLines (void)
{
    printf ("\npreference lines nobody declared\n");

    char     Buffer[512];
    unsigned nKept  = 0;
    unsigned nFound = 0;

    // "ramsize" is upstream's, "hfsrepair" is ours: both tables are consulted,
    // and a line is only kept when neither claims its keyword.
    Write ("ramsize 268435456\n"
           "hfsrepair true\n"
           "gfxaccel true\n");
    nFound = PrefsCollectUnknown (TMP, Buffer, sizeof Buffer, &nKept);
    Expect (nFound == 1 && nKept == 1, "only one line of three is unknown");
    Expect (strcmp (Buffer, "gfxaccel true\n") == 0,
            "and it comes back whole, value included");

    // A value with spaces in it, which is the case a keyword-and-value split
    // gets wrong: everything after the keyword belongs to the value.
    Write ("machine /Mac OS 9.image | sheepshaver | /macosrom\n");
    nFound = PrefsCollectUnknown (TMP, Buffer, sizeof Buffer, &nKept);
    Expect (nKept == 1
            && strcmp (Buffer, "machine /Mac OS 9.image | sheepshaver | /macosrom\n") == 0,
            "the spaces in a value are kept");

    // The header SavePrefs() writes is regenerated at every save, so keeping
    // its comments would double the file line by line.
    Write ("# a comment\n"
           "; another\n"
           "\n"
           "   \n"
           "ramsize 42\n");
    nFound = PrefsCollectUnknown (TMP, Buffer, sizeof Buffer, &nKept);
    Expect (nFound == 0 && nKept == 0,
            "comments, empty lines and blank lines are ignored");

    // Nothing may be lost quietly: what does not fit is still counted, and
    // SavePrefs() warns on the difference.
    Write ("aaaa 1\nbbbb 2\ncccc 3\n");
    nFound = PrefsCollectUnknown (TMP, Buffer, 10, &nKept);
    Expect (nFound == 3, "lines that do not fit are counted");
    Expect (nKept < nFound, "and not written");
    Expect (strlen (Buffer) < 10, "the buffer is never overrun");

    // A save on a card that has no preferences file yet, which is the first
    // boot: SavePrefs() calls this before creating the file.
    unlink (TMP);
    nFound = PrefsCollectUnknown (TMP, Buffer, sizeof Buffer, &nKept);
    Expect (nFound == 0 && nKept == 0 && Buffer[0] == '\0',
            "a missing file reports nothing");
}

/*
 *  Which emulator can boot this System
 */

static THfsSystemFlavour Flavour (unsigned nMajor, unsigned nMinor, unsigned nBugfix,
                                  bool bNative)
{
    THfsSystemVersion Version;
    memset (&Version, 0, sizeof Version);
    Version.nMajor      = nMajor;
    Version.nMinor      = nMinor;
    Version.nBugfix     = nBugfix;
    Version.bNativeCode = bNative;
    return HfsFlavourOf (&Version);
}

static void CheckFlavour (void)
{
    printf ("\nwhat sort of System\n");

    // The two volumes staged in qemu/sd-contents/, measured 2026-09-04: these
    // two lines are the ones that have a right answer outside this file.
    Expect (Flavour (7, 1, 2, false) == HfsFlavour68k,
            "7.1.2 with no native fragment: 68k, nothing to ask");
    Expect (Flavour (7, 6, 1, true) == HfsFlavourUniversal,
            "7.6.1 with native fragments: universal, so ask");

    // The lower bound is SheepShaver's earliest correctives, 7.5.2. Below it,
    // a native fragment changes nothing: no emulator would take the volume.
    Expect (Flavour (7, 5, 0, true) == HfsFlavour68k,
            "7.5 is still below, fragments or not");
    Expect (Flavour (7, 5, 2, true) == HfsFlavourUniversal,
            "7.5.2 is the first version both cover");

    // The upper bound is where Basilisk's own patch list stops.
    Expect (Flavour (8, 1, 0, true) == HfsFlavourUniversal,
            "8.1 is the last both cover");
    Expect (Flavour (8, 5, 0, true) == HfsFlavourPowerPC,
            "8.5 is PowerPC, nothing to ask");
    Expect (Flavour (9, 0, 4, true) == HfsFlavourPowerPC,
            "so is 9.0.4");

    // Deliberately not "PowerPC": Mac OS stayed largely 68k code inside, so a
    // fragment says the PowerPC half is installed and never that it is alone.
    Expect (Flavour (8, 0, 0, false) == HfsFlavour68k,
            "inside the band, with no native fragment, it is 68k");

    // A System whose version cannot be read leaves the structure zeroed — System
    // 6 did until its 'ZSYS' System file was read too. Answering "68k" there
    // would be right by accident; the rule has to say it does not know.
    Expect (Flavour (0, 0, 0, false) == HfsFlavourUnreadable,
            "no readable version: the rule draws no conclusion");

    // 24-bit addressing: System 6 cannot run without it, System 7 starts in
    // 32-bit here, and an unreadable System decides nothing.
    Expect (Flavour (6, 0, 8, false) == HfsFlavour68k, "6.0.8: 68k");
    THfsSystemVersion V;
    memset (&V, 0, sizeof V);
    V.nMajor = 6; V.nBugfix = 8;
    Expect (HfsSystemWants24Bit (&V), "6.0.8 wants 24-bit addressing");
    V.nMajor = 7; V.nBugfix = 1;
    Expect (!HfsSystemWants24Bit (&V), "7.0.1 does not");
    V.nMajor = 0;
    Expect (!HfsSystemWants24Bit (&V), "nor does a version that could not be read");
}

/*
 *  Which file is the System
 */

static void ResPut16 (uint8_t *p, unsigned v) { p[0] = (uint8_t) (v >> 8); p[1] = (uint8_t) v; }
static void ResPut32 (uint8_t *p, unsigned long v) { ResPut16 (p, (unsigned) (v >> 16)); ResPut16 (p + 2, (unsigned) v); }

// A resource fork holding, for each type given, one resource of id 1: a 'vers'
// with that version, or four bytes of nothing for any other type.
static unsigned long ResourceFork (uint8_t *pOut, std::initializer_list<const char *> Types,
                                   unsigned nMajor, unsigned nMinor, unsigned nBugfix)
{
    const unsigned nRes = (unsigned) Types.size ();
    unsigned long Offsets[4];
    unsigned long nData = 0;
    unsigned i = 0;
    for (const char *pType : Types)
    {
        uint8_t *p = pOut + 256 + nData;
        Offsets[i++] = nData;
        if (memcmp (pType, "vers", 4) == 0)
        {
            // BCD major, minor and bugfix, final stage, region 0, then the
            // short and long version strings as Pascal strings.
            char Short[16];
            const int nShort = snprintf (Short, sizeof Short, "%u.%u.%u", nMajor, nMinor, nBugfix);
            const uint8_t Head[6] = { (uint8_t) ((nMajor / 10) << 4 | nMajor % 10),
                                      (uint8_t) (nMinor << 4 | nBugfix), 0x80, 0, 0, 0 };
            ResPut32 (p, 6 + 1 + nShort + 1);
            memcpy (p + 4, Head, 6);
            p[10] = (uint8_t) nShort;
            memcpy (p + 11, Short, nShort);
            p[11 + nShort] = 0;
            nData += 4 + 6 + 1 + nShort + 1;
        }
        else
        {
            ResPut32 (p, 4);
            memset (p + 4, 0, 4);
            nData += 8;
        }
    }

    // The map: a copy of the header, a handle, a file reference and attributes,
    // the offsets of the type list (28) and of the name list (its end, empty),
    // then the type list, then one reference per type.
    const unsigned long nMap = 256 + nData;
    uint8_t *m = pOut + nMap;
    const unsigned nRefs = 2 + 8 * nRes;
    const unsigned long nMapLen = 28 + nRefs + 12 * nRes;
    memset (m, 0, nMapLen);
    ResPut16 (m + 24, 28);
    ResPut16 (m + 26, (unsigned) nMapLen);
    uint8_t *t = m + 28;
    ResPut16 (t, nRes - 1);
    i = 0;
    for (const char *pType : Types)
    {
        memcpy (t + 2 + 8 * i, pType, 4);
        ResPut16 (t + 2 + 8 * i + 4, 0);
        ResPut16 (t + 2 + 8 * i + 6, nRefs + 12 * i);
        uint8_t *r = t + nRefs + 12 * i;
        ResPut16 (r, 1);
        ResPut16 (r + 2, 0xFFFF);
        ResPut32 (r + 4, Offsets[i]);      // attributes 0, then the offset in 24 bits
        i++;
    }
    ResPut32 (pOut, 256);
    ResPut32 (pOut + 4, nMap);
    ResPut32 (pOut + 8, nData);
    ResPut32 (pOut + 12, nMapLen);
    memcpy (m, pOut, 16);
    return nMap + nMapLen;
}

static bool AddFile (hfsvol *pVol, const char *pName, const char *pType,
                     std::initializer_list<const char *> Types, unsigned nMajor, unsigned nMinor,
                     unsigned nBugfix)
{
    char Path[64];
    snprintf (Path, sizeof Path, ":System Folder:%s", pName);
    hfsfile *pFile = hfs_create (pVol, Path, pType, "MACS");
    if (pFile == 0 || hfs_setfork (pFile, 1) != 0)
    {
        return false;
    }
    static uint8_t Fork[1024];
    const unsigned long nLen = ResourceFork (Fork, Types, nMajor, nMinor, nBugfix);
    const bool bOK = hfs_write (pFile, Fork, nLen) == nLen;
    return hfs_close (pFile) == 0 && bOK;
}

// A blessed System Folder holding the files given, made with libhfs over a
// formatted image: what the boot menu and the model choice read on a card.
static bool MakeSystemVolume (const char *pPath, bool (*pFill) (hfsvol *))
{
    unlink (pPath);
    int nFD = open (pPath, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (nFD < 0 || ftruncate (nFD, 2L * 1024 * 1024) != 0)
    {
        return false;
    }
    close (nFD);
    if (!HfsFormat (pPath, "Macintosh HD"))
    {
        return false;
    }
    hfsvol *pVol = hfs_mount (pPath, 0, HFS_MODE_RDWR);
    if (pVol == 0)
    {
        return false;
    }
    hfsdirent Folder;
    hfsvolent Ent;
    bool bOK = hfs_mkdir (pVol, ":System Folder") == 0 && pFill (pVol)
            && hfs_stat (pVol, ":System Folder", &Folder) == 0 && hfs_vstat (pVol, &Ent) == 0;
    if (bOK)
    {
        Ent.blessed = Folder.cnid;
        bOK = hfs_vsetattr (pVol, &Ent) == 0;
    }
    return hfs_umount (pVol) == 0 && bOK;
}

// 6.0.8's System Folder as measured (2026-11-29): four ZSYS/MACS files, the
// System the only one with 'boot', and Backgrounder first in the catalogue.
static bool FillSystem6 (hfsvol *pVol)
{
    return AddFile (pVol, "Backgrounder", "ZSYS", { "vers" }, 1, 3, 0)
        && AddFile (pVol, "MultiFinder", "ZSYS", { "vers" }, 6, 0, 8)
        && AddFile (pVol, "Scrapbook File", "ZSYS", { "vers" }, 6, 0, 1)
        && AddFile (pVol, "System", "ZSYS", { "boot", "vers" }, 6, 0, 8);
}

static bool FillSystem7 (hfsvol *pVol)
{
    return AddFile (pVol, "Clipboard", "ZSYS", { "vers" }, 7, 0, 0)
        && AddFile (pVol, "Syst\x8Fme", "zsys", { "vers", "boot" }, 7, 5, 5);
}

static bool FillNoSystem (hfsvol *pVol)
{
    return AddFile (pVol, "MultiFinder", "ZSYS", { "vers" }, 6, 0, 8);
}

static void CheckSystemFile (void)
{
    printf ("\nwhich file is the System\n");
    const char *pPath = "/tmp/okapia-check-system.image";
    THfsSystemVersion Version;

    Expect (MakeSystemVolume (pPath, FillSystem6), "a System 6.0.8 folder made");
    Expect (HfsSystemVersion (pPath, &Version), "its System is found");
    Expect (strcmp (Version.File, "System") == 0,
            "the ZSYS file with 'boot', not Backgrounder or MultiFinder before it");
    Expect (Version.nMajor == 6 && Version.nMinor == 0 && Version.nBugfix == 8, "6.0.8");
    Expect (HfsSystemWants24Bit (&Version), "so 24-bit");

    Expect (MakeSystemVolume (pPath, FillSystem7), "a System 7.5.5 folder made");
    Expect (HfsSystemVersion (pPath, &Version) && strcmp (Version.File, "Syst\x8Fme") == 0,
            "its zsys file found by type, creator and 'boot', whatever its name");
    Expect (Version.nMajor == 7 && Version.nMinor == 5 && Version.nBugfix == 5, "7.5.5");
    Expect (!HfsSystemWants24Bit (&Version), "so 32-bit");

    Expect (MakeSystemVolume (pPath, FillNoSystem), "a folder with MultiFinder alone made");
    Expect (!HfsSystemVersion (pPath, &Version), "no file with 'boot': no System");
    unlink (pPath);
}

/*
 *  Where SheepShaver's Macintosh lands in memory
 */

static void CheckLayout (void)
{
    printf ("\nSheepShaver's memory layout\n");

    TMacLayout L;
    Expect (MacLayoutPlan (256 * 1024 * 1024, &L), "256 MB fit");

    Expect (L.nRAMBase == 0x10000000, "the RAM starts where upstream puts it");
    Expect (L.nROMBase == L.nRAMBase + L.nRAMSize,
            "the ROM follows the RAM immediately");
    Expect ((L.nROMBase & 0xFFFFF) == 0, "and on a megabyte boundary");
    Expect (L.nSigStack == L.nROMBase + OKAPIA_ROM_AREA_SIZE,
            "the signal stack follows the ROM area, five megabytes and not four");
    Expect (L.nSheepBase == L.nSigStack + OKAPIA_SIG_STACK_SIZE,
            "then SheepShaver's own block");
    Expect (L.nFrameBase == L.nSheepBase + OKAPIA_SHEEP_SIZE,
            "and the screen, which must be at a Mac address like the rest");
    Expect (L.nHostBytes == (size_t) (L.nEnd - L.nRAMBase),
            "the host block covers exactly the guest, with no hole");

    // 256 MB + 5 (ROM) + 0.0625 (stack) + 0.5 (SheepMem) + 16 (screen).
    Expect (L.nHostBytes == 256u * 1024 * 1024 + OKAPIA_ROM_AREA_SIZE
                            + OKAPIA_SIG_STACK_SIZE + OKAPIA_SHEEP_SIZE + OKAPIA_FRAME_SIZE,
            "that is 277.6 MB for 256 MB of Mac RAM");
    // And the overhead mac_ram_okapia.h claims for both engines must cover this
    // layout, or the second engine asks for a block again.
    Expect (L.nHostBytes - L.nRAMSize <= OKAPIA_MAC_BLOCK_OVERHEAD,
            "the shared overhead covers the hungriest layout");

    // An alignment that does nothing when there is nothing to do.
    TMacLayout M;
    Expect (MacLayoutPlan (255 * 1024 * 1024 + 1, &M)
            && M.nROMBase == 0x10000000 + 256u * 1024 * 1024,
            "an unaligned size pushes the ROM to the next megabyte");

    // The three refusals. They say no at startup, the only moment a wrong
    // memory layout can still be explained.
    Expect (!MacLayoutPlan (0, &M), "zero bytes of RAM are refused");
    Expect (!MacLayoutPlan (0xF0000000u, &M),
            "so is a size that would overflow the 32-bit space");

    // The Kernel Data is at 0x68ffe000 and the ROM places it, not us: the block
    // must end below it, not merely start below it.
    Expect (!MacLayoutPlan (0x58ffe000u, &M),
            "and a RAM that would reach the ROM's Kernel Data");
    // The largest RAM that still fits, computed rather than written down: it
    // moves whenever the screen or the ROM changes size.
    const uint32_t nTail = OKAPIA_ROM_AREA_SIZE + OKAPIA_SIG_STACK_SIZE
                         + OKAPIA_SHEEP_SIZE + OKAPIA_FRAME_SIZE;
    const uint32_t nLargest = (OKAPIA_KERNEL_DATA_BASE - 0x10000000u - nTail) & ~0xFFFFFu;
    Expect (MacLayoutPlan (nLargest, &M) && M.nEnd <= OKAPIA_KERNEL_DATA_BASE,
            "just below, it still fits");
    Expect (!MacLayoutPlan (nLargest + 0x100000u, &M),
            "and one megabyte more no longer does");
}

/*
 *  The resolutions offered
 *
 *  Both Macintosh get the same list; only the identifiers differ. A fixed size
 *  keeps its identifier whatever the display, because Mac OS 7.5 and later
 *  remember the Monitors control panel's choice by identifier.
 */

static void CheckSizes (void)
{
    printf ("\nthe resolutions offered to both Macintosh\n");

    u32 Ids[VIDEO_SCREEN_STANDARD];
    for (unsigned i = 0; i < VIDEO_SCREEN_STANDARD; i++)
    {
        Ids[i] = 0x100 + i;
    }
    const u32 Extra[VIDEO_SCREEN_EXTRA] = { 0x200, 0x201, 0x202, 0x203 };
    TVideoScreenSize L[VIDEO_SCREEN_SIZES_MAX];

    bool bOrdered = true;
    for (unsigned i = 1; i < VIDEO_SCREEN_STANDARD; i++)
    {
        const unsigned *a = VideoScreenStandard[i - 1], *b = VideoScreenStandard[i];
        bOrdered = bOrdered && (a[0] < b[0] || (a[0] == b[0] && a[1] < b[1]));
    }
    Expect (bOrdered, "the fixed list is ordered like the Monitors control panel, with no duplicate");

    unsigned n = VideoScreenSizeList (Ids, Extra, 2560, 1440, 1280, 720, L);
    bool bSame = n == VIDEO_SCREEN_STANDARD + 1;
    for (unsigned i = 0; bSame && i < VIDEO_SCREEN_STANDARD; i++)
    {
        bSame = L[i].nWidth == VideoScreenStandard[i][0]
             && L[i].nHeight == VideoScreenStandard[i][1] && L[i].nId == Ids[i];
    }
    Expect (bSame && L[VIDEO_SCREEN_STANDARD].nWidth == 1704 && L[VIDEO_SCREEN_STANDARD].nHeight == 960 && L[VIDEO_SCREEN_STANDARD].nId == 0x200,
            "a 1440p display and screen 1280/720: the fixed list, each size under its identifier, then two thirds");

    n = VideoScreenSizeList (Ids, Extra, 1366, 768, 1280, 720, L);
    Expect (n == VIDEO_SCREEN_STANDARD + 3 && L[VIDEO_SCREEN_STANDARD].nWidth == 1366
            && L[VIDEO_SCREEN_STANDARD].nHeight == 768 && L[VIDEO_SCREEN_STANDARD].nId == 0x200,
            "the own size of a display not in the list comes after, under the first free identifier");
    Expect (L[VIDEO_SCREEN_STANDARD + 1].nWidth == 680 && L[VIDEO_SCREEN_STANDARD + 1].nHeight == 384 && L[VIDEO_SCREEN_STANDARD + 1].nId == 0x201,
            "then half the display, its width down to whole bytes, under the next");
    Expect (L[VIDEO_SCREEN_STANDARD + 2].nWidth == 904 && L[VIDEO_SCREEN_STANDARD + 2].nHeight == 512 && L[VIDEO_SCREEN_STANDARD + 2].nId == 0x202,
            "then two thirds of it, the same way");

    n = VideoScreenSizeList (Ids, Extra, 1366, 768, 1000, 700, L);
    Expect (n == VIDEO_SCREEN_LEGACY_MAX && L[VIDEO_SCREEN_STANDARD].nId == 0x200
            && L[VIDEO_SCREEN_STANDARD + 1].nWidth == 1000 && L[VIDEO_SCREEN_STANDARD + 1].nId == 0x201
            && L[VIDEO_SCREEN_STANDARD + 2].nId == 0x202 && L[VIDEO_SCREEN_STANDARD + 3].nId == 0x203,
            "then the one the preferences ask for, under the second, and half and two thirds last");

    n = VideoScreenSizeList (Ids, Extra, 0, 0, 1000, 700, L);
    Expect (n == VIDEO_SCREEN_STANDARD + 1 && L[n - 1].nWidth == 1000 && L[n - 1].nId == 0x200,
            "with no usable display size, the preference takes the first");

    n = VideoScreenSizeList (Ids, Extra, 1366, 768, 1366, 768, L);
    Expect (n == VIDEO_SCREEN_STANDARD + 3, "a preference equal to the display is not offered twice");

    n = VideoScreenSizeList (Ids, Extra, 1920, 1080, 0, 0, L);
    Expect (n == VIDEO_SCREEN_STANDARD + 1 && L[n - 1].nWidth == 960 && L[n - 1].nHeight == 540,
            "with no preference, half the display more (two thirds is 1280x720, listed)");

    TVideoScreenConfig Config = {};
    Config.Custom[2] = {960, 600};
    Config.Custom[4] = {1000, 700};
    const u32 First = 0x300;
    for (const TVideoSize Output : {TVideoSize {1920, 1200}, TVideoSize {960, 600}})
    {
        n = VideoScreenSizeList (Ids, Extra, Output.nWidth, Output.nHeight, 960, 600, L,
                                 &Config, First);
        Expect (L[n - 2].nWidth == 960 && L[n - 2].nId == First + 2
                && L[n - 1].nWidth == 1000 && L[n - 1].nId == First + 4,
                "custom slots keep their IDs over a display change and a duplicate starting mode");
    }
    Expect (!VideoModeSetHidden (&Config, {640, 480}, true)
            && VideoModeSetHidden (&Config, {960, 600}, true)
            && VideoModeHidden (Config, {960, 600})
            && VideoModeSetHidden (&Config, {960, 600}, false)
            && !VideoModeHidden (Config, {960, 600}),
            "hide and restore a mode by its dimensions while keeping VGA");
    Expect (VideoCustomSizeValid ({960, 600}) && !VideoCustomSizeValid ({961, 600})
            && !VideoScreenFits ({1920, 1200}, {1280, 720})
            && VideoScreenBufferBytes ({3840, 2160}) == VIDEO_SCREEN_BUFFER,
            "custom dimensions fit the output and preserve the framebuffer limit");

    VideoModeSetHidden (&Config, {1280, 720}, true);
    VideoPrefsWrite (Config);
    FILE *pStream = tmpfile ();
    Expect (pStream != nullptr, "open a temporary preference stream");
    if (pStream != nullptr)
    {
        SavePrefsToStream (pStream);
        rewind (pStream);
        VideoPrefsWrite (TVideoScreenConfig {});
        LoadPrefsFromStream (pStream);
        fclose (pStream);
    }
    TVideoScreenConfig Restored;
    VideoPrefsRead (&Restored);
    Expect (Restored.Custom[0].nWidth == 0 && VideoSizeEqual (Restored.Custom[2], {960, 600})
            && VideoSizeEqual (Restored.Custom[4], {1000, 700})
            && VideoModeHidden (Restored, {1280, 720}),
            "preference round trip preserves explicit custom slots and hidden sizes");
    VideoPrefsWrite (TVideoScreenConfig {});

}

/*
 *  The chime, read from the ROM
 *
 *  ROMs fabricated here, one per way of keeping the chime: a Power Macintosh's
 *  'beep' 0, a sampled 'snd ' laid down as data (Quadra), the ASC chip's table
 *  (Macintosh II, IIci). No Apple ROM in the repository; the ones on the machine
 *  are tried as well when they are there.
 */

static void Put32 (unsigned char *p, u32 v)
{
    p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}

static void Put16 (unsigned char *p, u32 v)
{
    p[0] = v >> 8; p[1] = v;
}

static void PutCommand (unsigned char *p, unsigned nLength, unsigned nCommand, u32 nAddress)
{
    memset (p, 0, 16);
    p[0] = nLength; p[1] = nLength >> 8; p[2] = nCommand; p[3] = nCommand >> 8;
    p[4] = nAddress; p[5] = nAddress >> 8; p[6] = nAddress >> 16; p[7] = nAddress >> 24;
}

// The amplitude of one frequency in the left channel, by Goertzel's algorithm.
static double Tone (const s16 *pStereo, unsigned nFrom, unsigned nCount, double fHz)
{
    const double w = 2.0 * 3.14159265358979 * fHz / ROM_CHIME_OUTPUT_RATE;
    const double c = 2.0 * cos (w);
    double s1 = 0.0, s2 = 0.0;
    for (unsigned i = nFrom; i < nFrom + nCount; i++)
    {
        const double s0 = pStereo[i * 2] + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) / nCount;
}

static double Rms (const s16 *pStereo, unsigned nFrom, unsigned nCount)
{
    double f = 0.0;
    for (unsigned i = nFrom; i < nFrom + nCount; i++)
    {
        f += (double) pStereo[i * 2] * pStereo[i * 2];
    }
    return sqrt (f / nCount);
}

static void CheckRomChime (void)
{
    printf ("\nthe chime read from the ROM\n");

    const u32 nSize = 0x100000;
    unsigned char *pImage = (unsigned char *) calloc (nSize, 1);
    TRomChime Chime;
    const unsigned MAX_FRAMES = 262144;
    s16 *pOut = (s16 *) malloc (MAX_FRAMES * 2 * sizeof (s16));

    // 1. The 'beep' 0: map at 0x800, 8-byte headers, 'snd ' 1 then 'beep' 0.
    Put32 (pImage + 0x1A, 0x800);
    pImage[0x805] = 8;
    Put32 (pImage + 0x800, 0x900);
    Put32 (pImage + 0x908, 0xA00);  Put32 (pImage + 0x90C, 0x5000);
    Put32 (pImage + 0x910, 0x736E6420); pImage[0x915] = 1;
    Put32 (pImage + 0xA08, 0);      Put32 (pImage + 0xA0C, 0x6000);
    Put32 (pImage + 0xA10, 0x62656570);

    const u32 nTop = 0xFFF00000, nSamples = 0x6040;
    Put32 (pImage + 0x6000, 0x10); Put32 (pImage + 0x6004, 2);
    Put32 (pImage + 0x6008, 0x1800); Put32 (pImage + 0x600C, nTop + nSamples);
    PutCommand (pImage + 0x6010, 0x1000, 0x0000, nTop + nSamples);
    PutCommand (pImage + 0x6020, 0x0800, 0x1000, nTop + nSamples + 0x1000);
    PutCommand (pImage + 0x6030, 0, 0x7000, 0);

    Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeFound
            && Chime.Kind == RomChimeBeep && Chime.nOffset == nSamples
            && Chime.nFrames == 0x1800 / 4,
            "the 'beep' 0 is found, its samples in the right place");
    Expect (RomChimeRender (pImage, nSize, &Chime, pOut, MAX_FRAMES) == 0x1800 / 4 * 2,
            "and rendered at 44.1 kHz, twice the frames of 22.05");

    PutCommand (pImage + 0x6020, 0x0800, 0x1000, nTop + nSamples + 0x1004);
    Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeMalformed,
            "a command that does not follow the previous one is refused");
    PutCommand (pImage + 0x6020, 0x0800, 0x1000, nTop + nSamples + 0x1000);

    Put32 (pImage + 0x6008, 0x1804);
    Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeMalformed,
            "so is a byte count the commands do not cover");

    Put32 (pImage + 0x908, 0x800);  // a map that loops
    Expect (RomChimeFind (pImage, nSize, &Chime) != RomChimeFound,
            "a map that loops ends");
    memset (pImage, 0, nSize);

    // 2. A sampled 'snd ' laid down as data: 1 s of A at 440 Hz, 22,254.5 Hz.
    const u32 nSnd = 0x20000, nFrames8 = 22254;
    Put16 (pImage + nSnd, 1); Put16 (pImage + nSnd + 2, 1); Put16 (pImage + nSnd + 4, 5);
    Put32 (pImage + nSnd + 6, 0xA0); Put16 (pImage + nSnd + 10, 1);
    Put16 (pImage + nSnd + 12, 0x8051); Put32 (pImage + nSnd + 16, 20);
    Put32 (pImage + nSnd + 24, nFrames8); Put32 (pImage + nSnd + 28, 0x56EE8BA3);
    pImage[nSnd + 41] = 60;
    for (u32 i = 0; i < nFrames8; i++)
    {
        pImage[nSnd + 42 + i] = (u8) (128 + 100 * sin (2 * 3.14159265358979 * 440 * i / 22254.5454));
    }
    Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeFound
            && Chime.Kind == RomChimeSampled && Chime.nOffset == nSnd + 42
            && Chime.nFrames == nFrames8 && Chime.nRate == 0x56EE8BA3,
            "a 'snd ' outside the resource map is found by its header");
    unsigned n = RomChimeRender (pImage, nSize, &Chime, pOut, MAX_FRAMES);
    Expect (n > 44090 && n < 44110, "and rendered at 44.1 kHz, still one second");
    Expect (Tone (pOut, 4410, 8820, 440) > 10 * Tone (pOut, 4410, 8820, 523),
            "at the same pitch: 440 Hz, not another");

    Put32 (pImage + nSnd + 24, 2720);  // the system beep, a tenth of a second
    Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeNone,
            "a sound too short for a chime is not one");
    memset (pImage, 0, nSize);

    // 3. The ASC table: two voices at 0x20000 (347.8 Hz), the second 300 steps
    //    later, 30,000 steps.
    const u32 nTable = 0x7158;
    Put16 (pImage + nTable, 0x0204); Put32 (pImage + nTable + 2, 13);
    Put32 (pImage + nTable + 6, 300); Put32 (pImage + nTable + 10, 30000);
    Put16 (pImage + nTable + 14, 2);
    Put32 (pImage + nTable + 16, 0x20000); Put32 (pImage + nTable + 20, 0x20000);
    Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeFound
            && Chime.Kind == RomChimeSynthesised && Chime.nOffset == nTable,
            "the ASC chip's table is found");
    n = RomChimeRender (pImage, nSize, &Chime, pOut, MAX_FRAMES);
    Expect (n > 30300 && n < 30420, "30,000 steps of 22.95 us: 0.69 s");
    // The stairs put the energy on the second harmonic: 695.6 Hz.
    Expect (Tone (pOut, 2205, 4410, 695.6) > 5 * Tone (pOut, 2205, 4410, 600),
            "the 0x20000 increment sounds at 347.8 Hz, mostly through its second harmonic");
    Expect (Rms (pOut, n - 3000, 3000) < 0.3 * Rms (pOut, 2205, 4410),
            "and the step-by-step smoothing makes it die away");

    pImage[nTable + 15] = 5;
    Expect (RomChimeFind (pImage, nSize, &Chime) != RomChimeFound,
            "more than four voices is not an ASC table");
    memset (pImage, 0, nSize);

    // 4. The compacts' boot beep: the routine's landmarks where the SE has them,
    //    its fill long, and the boot's moveq #40,d0; bsr.w to it.
    {
        static const u8 Entry[]  = { 0x36, 0x00, 0x4B, 0xF9 };
        static const u8 Fill[]   = { 0x70, 0x04, 0x22, 0x3C, 0xC0, 0x06, 0xFA, 0x40, 0x74, 0x13, 0x10, 0x81,
                                     0x54, 0x48, 0x53, 0x42, 0x66, 0xF8, 0xE0, 0x89, 0x66, 0xF2, 0x51, 0xC8, 0xFF, 0xEA };
        static const u8 Smooth[] = { 0x43, 0xE8, 0x00, 0x92, 0x70, 0x49 };
        static const u8 Repeat[] = { 0x30, 0x3C, 0x01, 0x27, 0x10, 0xA8, 0xFF, 0xB6 };
        const u32 nEntry = 0x29EA, nFill = nEntry + 0x3E;
        memcpy (pImage + nEntry, Entry, sizeof Entry);
        memcpy (pImage + nFill, Fill, sizeof Fill);
        memcpy (pImage + nFill + 0x24, Smooth, sizeof Smooth);
        memcpy (pImage + nFill + 0x46, Repeat, sizeof Repeat);
        const u32 nCall = 0x68;
        Put16 (pImage + nCall, 0x7028); Put16 (pImage + nCall + 2, 0x6100);
        Put16 (pImage + nCall + 4, (u16) (nEntry - (nCall + 4)));
        Expect (RomChimeFind (pImage, nSize, &Chime) == RomChimeFound
                && Chime.Kind == RomChimeCompact && Chime.nOffset == nFill + 4 && Chime.nFrames == 40,
                "the compacts' boot beep is found, with its caller's 40 frames");
        n = RomChimeRender (pImage, nSize, &Chime, pOut, MAX_FRAMES);
        Expect (n > 30700 && n < 30900, "42 frames of 370 words at 22,255 Hz: 0.70 s");
        Expect (Tone (pOut, 441, 2205, 601.5) > 5 * Tone (pOut, 441, 2205, 500),
                "a period of 37 words: 601.5 Hz");
        Expect (Tone (pOut, n - 4410, 2205, 1804.5) < 0.5 * Tone (pOut, 441, 2205, 1804.5),
                "whose third harmonic the smoothing takes away");

        Put16 (pImage + nCall + 4, 0x1000);
        Expect (RomChimeFind (pImage, nSize, &Chime) != RomChimeFound,
                "without the boot's call, no beep: the frame count is not guessed");
    }
    free (pImage);

    // The machine's own, if they are there: never in the repository.
    static const struct { const char *pPath; u32 nBytes; TRomChimeKind Kind; unsigned nMin, nMax; } ROMS[] =
    {
        { "../../qemu/sd-contents/powermac9600v1.rom", 0x400000, RomChimeBeep,        103000, 104000 },
        { "../../qemu/sd-contents/okapia.rom",         0x100000, RomChimeSampled,      61500,  62000 },
        { "../../qemu/sd-contents/macIIci.rom",        0x080000, RomChimeSynthesised,  30300,  30420 },
    };
    for (unsigned r = 0; r < sizeof ROMS / sizeof ROMS[0]; r++)
    {
        FILE *pFile = fopen (ROMS[r].pPath, "rb");
        if (pFile == 0)
        {
            continue;
        }
        u8 *pRom = (u8 *) malloc (ROMS[r].nBytes);
        const bool bRead = fread (pRom, 1, ROMS[r].nBytes, pFile) == ROMS[r].nBytes;
        fclose (pFile);
        n = 0;
        const bool bFound = bRead && RomChimeFind (pRom, ROMS[r].nBytes, &Chime) == RomChimeFound
                            && Chime.Kind == ROMS[r].Kind;
        if (bFound)
        {
            n = RomChimeRender (pRom, ROMS[r].nBytes, &Chime, pOut, MAX_FRAMES);
        }
        char Label[128];
        snprintf (Label, sizeof Label, "%s on this machine: chime found, %u frames", ROMS[r].pPath + 22, n);
        Expect (bFound && n >= ROMS[r].nMin && n <= ROMS[r].nMax, Label);
        free (pRom);
    }
    free (pOut);
}

/*
 *  The ROM file on an HFS+ volume
 *
 *  What the Mac OS 8.5 installer writes by default, and what libhfs cannot
 *  read: the reader in hfs_volume_okapia.cpp parses the catalog by hand, so it
 *  is checked here against volumes built to TN1150 (hfsplus_image.cpp) in every
 *  shape it has to read, and against damaged ones it has to refuse without a
 *  fault. Stand-in bytes, not a ROM, as for the HFS reader above.
 */
static bool WriteImage (const char *pPath, const std::vector<uint8_t> &Image)
{
    FILE *pFile = fopen (pPath, "wb");
    const bool bOK = pFile != 0 && fwrite (Image.data (), 1, Image.size (), pFile) == Image.size ();
    if (pFile != 0)
    {
        fclose (pFile);
    }
    return bOK;
}

static void PutBE16 (uint8_t *p, unsigned v) { p[0] = (uint8_t) (v >> 8); p[1] = (uint8_t) v; }
static void PutBE32 (uint8_t *p, unsigned long v) { PutBE16 (p, (unsigned) (v >> 16)); PutBE16 (p + 2, (unsigned) v); }
static unsigned GetBE16 (const uint8_t *p) { return (unsigned) p[0] << 8 | p[1]; }
static unsigned long GetBE32 (const uint8_t *p) { return (unsigned long) GetBE16 (p) << 16 | GetBE16 (p + 2); }

// A driver descriptor and a two-entry Apple partition map, the volume in the
// second entry at block 64: the layout of a CD or a partitioned disk.
static std::vector<uint8_t> InPartitionMap (const std::vector<uint8_t> &Volume)
{
    std::vector<uint8_t> Image (64 * 512, 0);
    PutBE16 (&Image[0], 0x4552);                    // 'ER'
    PutBE16 (&Image[2], 512);
    const struct { unsigned long nStart, nCount; const char *pName, *pType; } Map[] =
    {
        { 1,  63,                   "Apple",     "Apple_partition_map" },
        { 64, Volume.size () / 512, "Okapia HD", "Apple_HFS" }
    };
    for (unsigned i = 0; i < 2; i++)
    {
        uint8_t *p = &Image[512 * (i + 1)];
        PutBE16 (p, 0x504D);                        // 'PM'
        PutBE32 (p + 4, 2);
        PutBE32 (p + 8, Map[i].nStart);
        PutBE32 (p + 12, Map[i].nCount);
        strcpy ((char *) p + 16, Map[i].pName);
        strcpy ((char *) p + 48, Map[i].pType);
    }
    Image.insert (Image.end (), Volume.begin (), Volume.end ());
    return Image;
}

// An HFS wrapper as the Mac OS installer leaves one: a real HFS volume, made
// and blessed by libhfs, whose System Folder holds a stub System and no ROM
// file, the HFS+ volume embedded in its upper half and announced in the MDB.
static bool MakeWrapped (const char *pPath, const std::vector<uint8_t> &Volume)
{
    const unsigned long nBytes = 8UL * 1024 * 1024;
    unlink (pPath);
    int nFD = open (pPath, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (nFD < 0 || ftruncate (nFD, (off_t) nBytes) != 0)
    {
        return false;
    }
    close (nFD);
    if (hfs_format (pPath, 0, 0, "Mac HD", 0, 0) != 0)
    {
        return false;
    }

    hfsvol *pVolume = hfs_mount (pPath, 0, HFS_MODE_RDWR);
    bool bOK = pVolume != 0 && hfs_mkdir (pVolume, ":System Folder") == 0;
    hfsfile *pFile = bOK ? hfs_create (pVolume, ":System Folder:System", "zsys", "MACS") : 0;
    bOK = pFile != 0 && hfs_write (pFile, "stub", 4) == 4;
    if (pFile != 0)
    {
        hfs_close (pFile);
    }
    hfsdirent Folder;
    hfsvolent Ent;
    bOK = bOK && hfs_stat (pVolume, ":System Folder", &Folder) == 0 && hfs_vstat (pVolume, &Ent) == 0;
    Ent.blessed = Folder.cnid;
    bOK = bOK && hfs_vsetattr (pVolume, &Ent) == 0;
    if (pVolume != 0)
    {
        hfs_umount (pVolume);
    }
    if (!bOK)
    {
        return false;
    }

    nFD = open (pPath, O_RDWR);
    uint8_t Mdb[512];
    bOK = nFD >= 0 && pread (nFD, Mdb, sizeof Mdb, 1024) == (ssize_t) sizeof Mdb;
    const unsigned long nAlBlkSiz = GetBE32 (Mdb + 0x14);
    const unsigned      nAlBlSt   = GetBE16 (Mdb + 0x1C);
    const unsigned      nBlocks   = GetBE16 (Mdb + 0x12);
    const unsigned      nStart    = nBlocks / 2;
    const unsigned      nCount    = (unsigned) ((Volume.size () + nAlBlkSiz - 1) / nAlBlkSiz);
    bOK = bOK && nStart + nCount <= nBlocks;
    const off_t nWhere = (off_t) nAlBlSt * 512 + (off_t) nStart * nAlBlkSiz;
    bOK = bOK && pwrite (nFD, Volume.data (), Volume.size (), nWhere) == (ssize_t) Volume.size ();
    PutBE16 (Mdb + 0x7C, 0x482B);                   // drEmbedSigWord
    PutBE16 (Mdb + 0x7E, nStart);                   // drEmbedExtent
    PutBE16 (Mdb + 0x80, nCount);
    bOK = bOK && pwrite (nFD, Mdb, sizeof Mdb, 1024) == (ssize_t) sizeof Mdb;
    if (nFD >= 0)
    {
        close (nFD);
    }
    return bOK;
}

// A resource fork holding one 'vers' (id 1) whose short version is pShort, as
// Inside Macintosh: More Macintosh Toolbox lays one out (1-122). nPadding bytes
// of nothing come first in the data area, to make the fork as long as a test
// needs it.
static std::vector<uint8_t> VersFork (const char *pShort, uint32_t nPadding = 0,
                                      const char *pType = "vers", uint16_t nId = 1)
{
    const size_t nShort = strlen (pShort);
    std::vector<uint8_t> Vers = { 0x01, 0x12, 0x80, 0x00, 0x00, 0x00, (uint8_t) nShort };
    Vers.insert (Vers.end (), pShort, pShort + nShort);
    Vers.push_back (0);                     // the long version, empty
    const uint32_t nDataOff = 256;
    const uint32_t nDataLen = nPadding + 4 + (uint32_t) Vers.size ();
    const uint32_t nMapOff  = nDataOff + nDataLen;
    const uint32_t nMapLen  = 28 + 2 + 8 + 12;

    std::vector<uint8_t> Fork (nMapOff + nMapLen, 0);
    auto Put32 = [&] (size_t n, uint32_t v)
    { Fork[n] = v >> 24; Fork[n + 1] = v >> 16; Fork[n + 2] = v >> 8; Fork[n + 3] = v; };
    auto Put16 = [&] (size_t n, uint32_t v) { Fork[n] = v >> 8; Fork[n + 1] = v; };
    Put32 (0, nDataOff);
    Put32 (4, nMapOff);
    Put32 (8, nDataLen);
    Put32 (12, nMapLen);
    Put32 (nDataOff + nPadding, (uint32_t) Vers.size ());
    memcpy (&Fork[nDataOff + nPadding + 4], Vers.data (), Vers.size ());
    memcpy (&Fork[nMapOff], &Fork[0], 16);
    Put16 (nMapOff + 24, 28);               // the type list, from the map
    Put16 (nMapOff + 26, nMapLen);          // the name list: empty, at the end
    Put16 (nMapOff + 28, 0);                // one type
    memcpy (&Fork[nMapOff + 30], pType, 4);
    Put16 (nMapOff + 34, 0);                // one resource
    Put16 (nMapOff + 36, 10);               // its reference, from the type list
    Put16 (nMapOff + 38, nId);
    Put16 (nMapOff + 40, 0xFFFF);           // no name
    Put32 (nMapOff + 42, nPadding);         // attributes 0, then the data offset
    return Fork;
}

static void CheckHfsPlusRom (void)
{
    printf ("\nthe startup volume's ROM file, on HFS+\n");
    const char *pPath = "/tmp/okapia-check-hfsplus.image";

    static uint8_t Rom[70000], Got[80000];
    memcpy (Rom, "<CHRP-BOOT>", 11);
    for (unsigned i = 11; i < sizeof Rom; i++)
    {
        Rom[i] = (uint8_t) (i * 13 + (i >> 9));
    }
    static const uint8_t Decoy[] = "not this one";
    static const uint8_t Stub[] = "a file";

    // The System Folder is 16; a folder before it (10) and one after it (40)
    // each hold a 'tbxi' that is not the ROM file. File ids fall between, so
    // their thread records sort among the folders' children.
    enum { kSystemFolder = 16, kRomID = 22 };
    std::vector<THfsPlusEntry> Entries =
    {
        { 10, 2, "Elsewhere", true, 0, 0, 0, 0 },
        { 30, 10, "Mac OS ROM", false, "tbxi", Decoy, sizeof Decoy, 1 },
        { kSystemFolder, 2, "System Folder", true, 0, 0, 0, 0 },
        { 18, kSystemFolder, "Extensions", true, 0, 0, 0, 0 },
        { 20, kSystemFolder, "Finder", false, "FNDR", Stub, sizeof Stub, 1 },
        { 21, kSystemFolder, "System", false, "zsys", Stub, sizeof Stub, 1 },
        { kRomID, kSystemFolder, "Mac OS ROM", false, "tbxi", Rom, sizeof Rom, 1 },
        { 40, 2, "Later", true, 0, 0, 0, 0 },
        { 41, 40, "Mac OS ROM", false, "tbxi", Decoy, sizeof Decoy, 1 },
    };
    const std::vector<uint8_t> Vers = VersFork ("1.1.2");
    Entries[6].pResource     = Vers.data ();
    Entries[6].nResourceSize = (uint32_t) Vers.size ();
    THfsPlusSpec Spec = { 4096, 4096, true, kSystemFolder, 1, false, Entries.data (), (unsigned) Entries.size () };
    THfsPlusLayout Layout;
    const std::vector<uint8_t> Plain = MakeHfsPlus (Spec, &Layout);

    char Name[32];
    auto ReadsRom = [&] (const char *pWant)
    {
        memset (Got, 0, sizeof Got);
        Name[0] = 'x';
        return HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == sizeof Rom
            && memcmp (Got, Rom, sizeof Rom) == 0 && strcmp (Name, pWant) == 0;
    };
    auto NamesRom = [&] (const char *pWant)
    {
        Name[0] = 'x';
        return HfsRomFileName (pPath, Name, sizeof Name) == sizeof Rom && strcmp (Name, pWant) == 0;
    };

    Expect (WriteImage (pPath, Plain) && ReadsRom ("Mac OS ROM"),
            "a bare HFS+ volume: the blessed folder's 'tbxi', read whole, byte for byte");
    Expect (NamesRom ("Mac OS ROM"), "and named, with its size, without reading it");
    {
        char Version[16] = "x";
        Expect (HfsRomFileName (pPath, Name, sizeof Name, Version, sizeof Version) == sizeof Rom
                && strcmp (Version, "1.1.2") == 0,
                "its version from the resource fork's 'vers', as the Finder shows it");
        char Short[4] = "x";
        Expect (HfsRomFileName (pPath, Name, sizeof Name, Short, sizeof Short) == sizeof Rom
                && strcmp (Short, "1.1") == 0, "cut to the room given, never past it");
    }
    // The 9.2.2 CD's file: no 'vers' 1, its version in 'gvrs' 1; 8.6's: a
    // 'vers' 2 alone, the package's version, taken as the last resort.
    {
        struct { const char *pType; uint16_t nId; const char *pWant; const char *pWhat; } Cases[] =
        {
            { "gvrs", 1, "8.8.1", "no 'vers' 1: the 'gvrs' 1, laid out the same" },
            { "vers", 2, "8.6",   "a 'vers' 2 alone (8.6's file): the package's version, the last resort" },
            { "vers", 3, "",      "no 'vers' 1 or 2 and no 'gvrs' 1: none given" },
        };
        for (const auto &c : Cases)
        {
            const std::vector<uint8_t> Other = VersFork (c.pWant[0] ? c.pWant : "1.0", 0, c.pType, c.nId);
            std::vector<THfsPlusEntry> E (Entries);
            E[6].pResource     = Other.data ();
            E[6].nResourceSize = (uint32_t) Other.size ();
            THfsPlusSpec Sp = { 4096, 4096, true, kSystemFolder, 1, false, E.data (), (unsigned) E.size () };
            char Version[16] = "x";
            Expect (WriteImage (pPath, MakeHfsPlus (Sp, 0))
                    && HfsRomFileName (pPath, Name, sizeof Name, Version, sizeof Version) == sizeof Rom
                    && strcmp (Version, c.pWant) == 0, c.pWhat);
        }
        Expect (WriteImage (pPath, Plain), "(the volume put back)");
    }
    Expect (HfsReadRomFile (pPath, Got, sizeof Rom - 1, Name, sizeof Name) == 0,
            "a file larger than the buffer is refused, not cut short");

    Expect (WriteImage (pPath, InPartitionMap (Plain)) && ReadsRom ("Mac OS ROM"),
            "the same volume in an Apple partition map");

    Expect (MakeWrapped (pPath, Plain), "an HFS wrapper, blessed, with a stub System and no ROM file");
    THfsVolumeInfo Info;
    Expect (HfsDescribe (pPath, &Info) && Info.Blessed != 0, "which libhfs mounts, as the wrapper it is");
    Expect (ReadsRom ("Mac OS ROM") && NamesRom ("Mac OS ROM"),
            "and the ROM file is found in the HFS+ volume behind it");

    // What the startup check and the menu say of it: the HFS+ volume's state,
    // size and free space, never the wrapper's. A real wrapper is never
    // unmounted — Mac OS mounts the volume inside — so its drAtrb is 0x8200.
    {
        auto Patch = [&] (bool bPlus, unsigned nAt, unsigned long nValue, bool b32)
        {
            const int nFD = open (pPath, O_RDWR);
            uint8_t Mdb[512];
            bool bOK = nFD >= 0 && pread (nFD, Mdb, sizeof Mdb, 1024) == (ssize_t) sizeof Mdb;
            off_t nWhere = 1024;
            if (bPlus)
            {
                nWhere = (off_t) GetBE16 (Mdb + 0x1C) * 512
                       + (off_t) GetBE16 (Mdb + 0x7E) * GetBE32 (Mdb + 0x14) + 1024;
            }
            uint8_t Field[4];
            if (b32) PutBE32 (Field, nValue); else PutBE16 (Field, (unsigned) nValue);
            bOK = bOK && pwrite (nFD, Field, b32 ? 4 : 2, nWhere + nAt) == (b32 ? 4 : 2);
            if (nFD >= 0)
            {
                close (nFD);
            }
            return bOK;
        };
        Expect (Patch (false, 0x0A, 0x8200, false) && Patch (true, 0x30, 7, true),
                "(the wrapper left as Mac OS leaves it; seven blocks free in the HFS+ volume)");
        Expect (HfsInspect (pPath), "clean: the HFS+ volume was unmounted, whatever the wrapper says");
        Expect (HfsDescribe (pPath, &Info) && Info.bClean && Info.FreeKB == 7 * 4096 / 1024
                && Info.TotalKB == Plain.size () / 1024,
                "its size and free space are the HFS+ volume's");
        Expect (Patch (true, 0x04, 0x0900, true) && !HfsInspect (pPath),
                "in use: unmounted but inconsistent, as Mac OS 8.5+ leaves its boot volume");
        Expect (Patch (true, 0x04, 0x0000, true) && !HfsInspect (pPath),
                "in use: not unmounted");

        FILE *pBefore = fopen (pPath, "rb");
        std::vector<uint8_t> Was (8UL * 1024 * 1024 + 1);
        const size_t nWas = pBefore != 0 ? fread (Was.data (), 1, Was.size (), pBefore) : 0;
        if (pBefore != 0)
        {
            fclose (pBefore);
        }
        Expect (!HfsRepair (pPath), "the repair refuses an HFS+ volume: it would scavenge the wrapper");
        FILE *pAfter = fopen (pPath, "rb");
        std::vector<uint8_t> Now (Was.size ());
        const size_t nNow = pAfter != 0 ? fread (Now.data (), 1, Now.size (), pAfter) : 0;
        if (pAfter != 0)
        {
            fclose (pAfter);
        }
        Expect (nWas > 0 && nWas == nNow && memcmp (Was.data (), Now.data (), nWas) == 0,
                "and writes nothing, the wrapper's MDB included");
        Expect (Patch (true, 0x04, 0x0100, true), "(put back clean)");
    }
    {
        const bool bMade = MakeWrapped ("/tmp/okapia-check-hfsplus-w.image", Plain);
        FILE *pFile = fopen ("/tmp/okapia-check-hfsplus-w.image", "rb");
        std::vector<uint8_t> Wrapper (8UL * 1024 * 1024);
        const bool bRead = pFile != 0 && fread (Wrapper.data (), 1, Wrapper.size (), pFile) == Wrapper.size ();
        if (pFile != 0)
        {
            fclose (pFile);
        }
        unlink ("/tmp/okapia-check-hfsplus-w.image");
        Expect (bMade && bRead && WriteImage (pPath, InPartitionMap (Wrapper)) && ReadsRom ("Mac OS ROM"),
                "a wrapper in a partition map, as on a CD");
    }

    // A catalog deep enough for index levels, cut in twelve extents; the ROM
    // file in twenty, so both need the extents overflow file; the ROM file's
    // name decomposed, as HFS+ stores an accent, and last of sixty.
    std::vector<THfsPlusEntry> Deep = Entries;
    Deep[6].pName   = "Zz ROM Mac OS e\xcc\x81";    // "é" as 'e' + U+0301
    Deep[6].nPieces = 20;
    // Its resource fork long enough to be cut in twenty too: the overflow
    // records of the two forks differ only by their fork type.
    const std::vector<uint8_t> LongVers = VersFork ("9.9", 12000);
    Deep[6].pResource       = LongVers.data ();
    Deep[6].nResourceSize   = (uint32_t) LongVers.size ();
    Deep[6].nResourcePieces = 20;
    static char Names[60][8];
    for (unsigned i = 0; i < 60; i++)
    {
        snprintf (Names[i], sizeof Names[i], "File %02u", i);
        Deep.push_back ({ 100 + i, kSystemFolder, Names[i], false, "TEXT", Stub, sizeof Stub, 1 });
    }
    Spec = { 512, 512, true, kSystemFolder, 12, false, Deep.data (), (unsigned) Deep.size () };
    const std::vector<uint8_t> Deep512 = MakeHfsPlus (Spec, &Layout);
    Expect (Layout.nCatalogDepth >= 3 && Layout.nOverflowRecords >= 3,
            "(a catalog three levels deep, and overflow records for both forks)");
    Expect (WriteImage (pPath, Deep512) && ReadsRom ("Zz ROM Mac OS e"),
            "is read through index nodes, leaf links and overflow extents; the accent dropped");
    {
        char Version[16] = "x";
        Expect (HfsRomFileName (pPath, Name, sizeof Name, Version, sizeof Version) == sizeof Rom
                && strcmp (Version, "9.9") == 0,
                "and its version through the resource fork's own overflow records");
    }

    // A B-tree whose index keys are all maxKeyLength long: the pointer is
    // where the header says, not after the key.
    Spec = { 512, 4096, false, kSystemFolder, 12, false, Deep.data (), (unsigned) Deep.size () };
    Expect (WriteImage (pPath, MakeHfsPlus (Spec, &Layout)) && Layout.nCatalogDepth >= 2
            && ReadsRom ("Zz ROM Mac OS e"), "and through fixed-length index keys");

    // What must give nothing, and nothing half-read.
    Spec = { 512, 512, true, kSystemFolder, 1, true, Deep.data (), (unsigned) Deep.size () };
    Expect (WriteImage (pPath, MakeHfsPlus (Spec, &Layout))
            && HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0,
            "a file whose overflow extents are missing is refused, not read in part");

    std::vector<THfsPlusEntry> Without (Entries);
    Without.erase (Without.begin () + 6);
    Spec = { 4096, 4096, true, kSystemFolder, 1, false, Without.data (), (unsigned) Without.size () };
    Expect (WriteImage (pPath, MakeHfsPlus (Spec, 0))
            && HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0
            && HfsRomFileName (pPath, Name, sizeof Name) == 0 && Name[0] == '\0',
            "a blessed folder with no 'tbxi': none, though other folders have one");

    Spec = { 4096, 4096, true, 0, 1, false, Entries.data (), (unsigned) Entries.size () };
    Expect (WriteImage (pPath, MakeHfsPlus (Spec, 0))
            && HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0,
            "a volume with no blessed folder has no ROM file");

    Spec = { 512, 512, true, kSystemFolder, 12, false, Deep.data (), (unsigned) Deep.size () };
    MakeHfsPlus (Spec, &Layout);
    std::vector<uint8_t> Damaged = Deep512;
    PutBE16 (&Damaged[Layout.nCatalogRoot + 512 - 2], 3);
    Expect (WriteImage (pPath, Damaged) && HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0,
            "a root node whose record offsets do not hold together gives nothing");

    std::vector<uint8_t> Short (Deep512.begin (), Deep512.begin () + Deep512.size () / 2);
    Expect (WriteImage (pPath, Short) && HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0,
            "nor does a volume cut short");

    // Bytes changed at random, a thousand times. A damaged volume may still
    // hold a readable file — the bytes may have hit the ROM's own data, or
    // made the decoy the blessed folder's — so what is asked is that every
    // call returns, within the buffer. Run once under -fsanitize=address when
    // the reader changes.
    unsigned long nSeed = 1;
    unsigned nWhole = 0, nNone = 0, nOther = 0, nOver = 0;
    for (unsigned n = 0; n < 1000; n++)
    {
        Damaged = Deep512;
        for (unsigned k = 0; k < 8; k++)
        {
            nSeed = nSeed * 1103515245 + 12345;
            Damaged[(nSeed >> 8) % Damaged.size ()] = (uint8_t) (nSeed >> 3);
        }
        memset (Got, 0, sizeof Got);
        const unsigned long nGot = WriteImage (pPath, Damaged)
                                 ? HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) : 1;
        if (nGot == 0)
        {
            nNone++;
        }
        else if (nGot == sizeof Rom)            // its data may be what was hit
        {
            nWhole++;
        }
        else
        {
            nOther++;
            nOver += nGot > sizeof Got;
        }
    }
    printf ("  (%u the ROM file, %u none, %u another file)\n", nWhole, nNone, nOther);
    Expect (nOver == 0 && nWhole + nNone + nOther == 1000,
            "a thousand damaged volumes: every call returns, within the buffer");

    unlink (pPath);
}

int main (void)
{
    CheckSizes ();
    CheckRomChime ();
    CheckUnknownLines ();
    CheckFlavour ();
    CheckSystemFile ();
    CheckLayout ();
    CheckHfsPlusRom ();
    unlink (TMP);

    /*
     *  Announced tiles
     *
     *  video_set_dirty_area() is the one thing the PowerPC engine has and the
     *  68k does not: the Macintosh says what it changed. The tile arithmetic is
     *  the part that can go wrong silently — a forgotten tile leaves a piece of
     *  stale screen, which looks like tearing and not like a wrong sum.
     */
    /*
     *  Direct modes
     *
     *  The Mac is big-endian and its 16-bit pixel is 0RRRRRGG GGGBBBBB, which
     *  video_blit.cpp's direct blitters do not assume. Handing them a direct
     *  mode gave a screen entirely one colour at 16 bits and vertical bands at
     *  32 — a fault seen at once on screen and never at link time. Here it would
     *  be seen first.
     */
    printf ("\n  The Macintosh's direct modes\n");

    unsigned char Src[8];
    unsigned Out[4];

    // 16 bits, big-endian: pure red, pure green, pure blue.
    Src[0] = 0x7C; Src[1] = 0x00;   // 0x7C00
    Src[2] = 0x03; Src[3] = 0xE0;   // 0x03E0
    Src[4] = 0x00; Src[5] = 0x1F;   // 0x001F
    CompositorConvert16To32 ((u8 *) Out, Src, 6);
    Expect (Out[0] == 0xFF0000FFu, "16 bits: the Mac's red comes out in the low byte");
    Expect (Out[1] == 0xFF00FF00u, "16 bits: green in the middle");
    Expect (Out[2] == 0xFFFF0000u, "16 bits: blue at the top");

    // 32 bits: the Mac writes xRGB, the leading byte is ignored.
    Src[0] = 0x00; Src[1] = 0x12; Src[2] = 0x34; Src[3] = 0x56;
    CompositorConvert32To32 ((u8 *) Out, Src, 4);
    Expect (Out[0] == 0xFF563412u, "32 bits: xRGB becomes BGRA, the leading byte dropped");

    printf ("\n  Regions announced by the Macintosh\n");

    TCompositor C;
    memset (&C, 0, sizeof C);
    C.nWidth  = 640;
    C.nHeight = 480;

    CompositorAnnounce (&C, 0, 0, 1, 1);
    Expect (C.Announced[0] == 1, "one pixel top left marks the first tile");
    unsigned nSet = 0;
    for (unsigned i = 0; i < 16; i++) nSet += (unsigned) __builtin_popcount (C.Announced[i]);
    Expect (nSet == 1, "and only it");

    memset (C.Announced, 0, sizeof C.Announced);
    CompositorAnnounce (&C, 0, 0, 640, 480);
    nSet = 0;
    for (unsigned i = 0; i < 16; i++) nSet += (unsigned) __builtin_popcount (C.Announced[i]);
    Expect (nSet == 256, "the whole screen marks all 256 tiles");

    // 640/16 = 40 pixels per tile, 480/16 = 30. A rectangle straddling the
    // boundary must mark both, not one.
    memset (C.Announced, 0, sizeof C.Announced);
    CompositorAnnounce (&C, 39, 0, 2, 1);
    Expect (C.Announced[0] == 0x3, "a straddling rectangle marks both tiles");

    memset (C.Announced, 0, sizeof C.Announced);
    CompositorAnnounce (&C, 600, 450, 200, 200);
    Expect (C.Announced[15] == 0x8000, "what overflows is clipped, not wrapped");

    memset (C.Announced, 0, sizeof C.Announced);
    CompositorAnnounce (&C, 700, 0, 10, 10);
    nSet = 0;
    for (unsigned i = 0; i < 16; i++) nSet += (unsigned) __builtin_popcount (C.Announced[i]);
    Expect (nSet == 0, "entirely off screen marks nothing");

    CompositorAnnounce (&C, 0, 0, -5, 10);
    CompositorAnnounce (&C, 0, 0, 10, 0);
    nSet = 0;
    for (unsigned i = 0; i < 16; i++) nSet += (unsigned) __builtin_popcount (C.Announced[i]);
    Expect (nSet == 0, "nor does a zero or negative width or height");

    /*
     *  What the compositor writes to the screen
     *
     *  The Pi's frame buffer is Device memory: an unaligned access there is a
     *  fault, and a Macintosh at 912x492 killed the board because its 57-pixel
     *  tiles put the vectorised copy out of alignment. The fault does not show
     *  here — the host accepts anything — but the path rewritten to avoid it
     *  must draw exactly the same thing at odd widths, odd origins and with a
     *  pitch that is not a multiple of 16. That is what is checked, pixel by
     *  pixel.
     */
    printf ("\n  What the compositor writes to the screen\n");
    {
        struct { unsigned w, h, ow, oh, scale; const char *pWhat; } Cases[] = {
            {  912, 492, 1824,  984, 2, "912x492 doubled into 1824x984, the mode that killed the board" },
            {  853, 480, 2560, 1440, 3, "853x480 tripled into 2560x1440" },
            { 1280, 720, 1824,  984, 1, "1280x720 at scale 1, centred" },
            {  640, 480, 1366,  768, 1, "640x480 in 1366x768: odd origin, pitch not a multiple of 16" },
        };
        for (unsigned c = 0; c < sizeof Cases / sizeof Cases[0]; c++)
        {
            const unsigned w = Cases[c].w, h = Cases[c].h;
            const unsigned ow = Cases[c].ow, oh = Cases[c].oh;
            u8 *pMac    = (u8 *) calloc ((size_t) w * h, 4);
            u8 *pShadow = (u8 *) calloc ((size_t) w * h, 4);
            u8 *pOut    = (u8 *) aligned_alloc (16, (size_t) ow * oh * 4);
            memset (pOut, 0xEE, (size_t) ow * oh * 4);
            for (unsigned y = 0; y < h; y++)
            {
                for (unsigned x = 0; x < w; x++)
                {
                    u8 *p = pMac + (y * w + x) * 4;
                    p[0] = 0; p[1] = (u8) x; p[2] = (u8) y; p[3] = (u8) ((x >> 8) + (y >> 8) * 16);
                }
            }

            TCompositor K;
            memset (&K, 0, sizeof K);
            K.pSource = pMac; K.nWidth = w; K.nHeight = h;
            K.nBytesPerRow = w * 4; K.nSourceBits = 32;
            K.pOutput = pOut; K.nOutputWidth = ow; K.nOutputHeight = oh;
            K.nOutputPitch = ow * 4; K.nOutputBits = 32;
            K.pConvertRow = CompositorConvert32To32Bgr;
            K.pShadow = pShadow; K.nShadowBytes = w * h * 4;

            bool bOK = CompositorPlan (&K) && K.nScale == Cases[c].scale;
            if (bOK)
            {
                CompositorRun (&K);
            }
            for (unsigned y = 0; bOK && y < oh; y++)
            {
                for (unsigned x = 0; bOK && x < ow; x++)
                {
                    unsigned v;
                    memcpy (&v, pOut + (y * ow + x) * 4, 4);
                    const bool bInside = x >= K.nOriginX && x < K.nOriginX + w * K.nScale
                                      && y >= K.nOriginY && y < K.nOriginY + h * K.nScale;
                    unsigned nWant = 0;
                    if (bInside)
                    {
                        const u8 *p = pMac + (((y - K.nOriginY) / K.nScale) * w
                                              + (x - K.nOriginX) / K.nScale) * 4;
                        nWant = 0xFF000000u | (unsigned) p[1] << 16 | (unsigned) p[2] << 8 | p[3];
                    }
                    bOK = v == nWant;
                }
            }
            Expect (bOK, Cases[c].pWhat);
            free (pMac); free (pShadow); free (pOut);
        }
    }

    /*
     *  The PowerPC engine's memmove (okapia_memmove.h)
     *
     *  Against the C library's, byte for byte: every length up to 300 (each
     *  size class and the 32-byte loop's ends), every source and destination
     *  offset within a 48-byte window of the same buffer, so the moves overlap
     *  in both directions by every distance, and apart. The bytes around the
     *  destination must not move.
     */
    printf ("\n  The PowerPC engine's memmove\n");
    {
        static uint8_t Want[512], Got[512];
        unsigned nWrong = 0, nCases = 0;
        for (unsigned n = 0; n <= 300; n++)
        {
            for (unsigned nFrom = 64; nFrom < 64 + 48; nFrom++)
            {
                for (unsigned nTo = 64; nTo < 64 + 48; nTo++)
                {
                    for (unsigned i = 0; i < sizeof Want; i++)
                    {
                        Want[i] = Got[i] = (uint8_t) (i * 7 + 3);
                    }
                    memmove (Want + nTo, Want + nFrom, n);
                    OkapiaMemMove (Got + nTo, Got + nFrom, n);
                    nCases++;
                    if (memcmp (Want, Got, sizeof Want) != 0 && nWrong++ < 3)
                    {
                        printf ("    %u bytes from +%u to +%u differ\n", n, nFrom, nTo);
                    }
                }
            }
        }
        Expect (nWrong == 0, "every length, offset and overlap moves what the C library moves");
        (void) nCases;
    }

    /*
     *  The compositor on another processor (docs/topics/display.md)
     *
     *  With the board's worker the Mac writes its frame buffer while a frame
     *  reads it. A pixel that goes from A to B between the frame's copy to the
     *  shadow and its conversion, and back to A afterwards — a cursor drawn and
     *  erased in XOR does exactly that — must not stay B on screen. Converted
     *  from the guest's bytes it did: the output got B, the shadow kept A, the
     *  guest went back to A, and no comparison ever found the tile different
     *  again. Converted from the shadow, the output is always what the next
     *  comparison compares against. The write is made from inside the
     *  conversion, so the race is hit every time.
     */
    printf ("\n  A pixel written while its frame is drawn\n");
    {
        const unsigned w = 640, h = 480;
        static u32 *s_pRaceGuest;
        static bool s_bRaceArmed;
        u32 *pMac    = (u32 *) calloc ((size_t) w * h, 4);
        u8  *pShadow = (u8 *) calloc ((size_t) w * h, 4);
        u8  *pOut    = (u8 *) aligned_alloc (16, (size_t) w * h * 4);
        memset (pOut, 0xEE, (size_t) w * h * 4);
        const u32 A = 0x44332211, B = 0x88776655;
        for (unsigned i = 0; i < w * h; i++)
        {
            pMac[i] = A;
        }
        s_pRaceGuest = pMac;
        s_bRaceArmed = false;

        TCompositor K;
        memset (&K, 0, sizeof K);
        K.pSource = (u8 *) pMac; K.nWidth = w; K.nHeight = h;
        K.nBytesPerRow = w * 4; K.nSourceBits = 32;
        K.pOutput = pOut; K.nOutputWidth = w; K.nOutputHeight = h;
        K.nOutputPitch = w * 4; K.nOutputBits = 32;
        // The first row converted is row 0 of a full redraw: the Mac writes
        // its first pixel just before
        K.pConvertRow = [] (u8 *pDest, const u8 *pSource, u32 nBytes)
        {
            if (s_bRaceArmed)
            {
                s_bRaceArmed = false;
                s_pRaceGuest[0] = B;
            }
            CompositorConvert32To32Bgr (pDest, pSource, nBytes);
        };
        K.pShadow = pShadow; K.nShadowBytes = w * h * 4;

        bool bOK = CompositorPlan (&K);
        s_bRaceArmed = true;
        CompositorRun (&K);             // the full redraw, raced
        pMac[0] = A;                    // and the Mac puts the pixel back
        for (unsigned nFrame = 0; bOK && nFrame < 16; nFrame++)
        {
            CompositorRun (&K);         // the rotation visits every tile twice
        }
        u32 nShown;
        memcpy (&nShown, pOut, 4);
        const u8 *p = (const u8 *) &A;
        const u32 nWant = 0xFF000000u | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
        if (nShown != nWant)
        {
            printf ("    pixel 0 shows %08x, the Mac's is %08x\n", nShown, nWant);
        }
        Expect (bOK && nShown == nWant, "a pixel written and put back during its frame is shown as the Mac left it");
        free (pMac); free (pShadow); free (pOut);
    }

    // A volume made from end to end, here, with no card: hfs_format() writes
    // over a file that already has its size, so the test makes it the way FatFs
    // will and then checks what the Macintosh would read. A format that writes
    // something the next mount does not read back is a volume found broken
    // later, with files on it.
    printf ("\nmaking a volume\n");
    {
        const char *pPath = "/tmp/okapia-check-newvolume.image";
        const unsigned long nBytes = 20UL * 1024 * 1024;

        unlink (pPath);
        int nFD = open (pPath, O_RDWR | O_CREAT | O_TRUNC, 0600);
        Expect (nFD >= 0 && ftruncate (nFD, (off_t) nBytes) == 0,
                "a 20 MB file, as FatFs will make it on the card");
        if (nFD >= 0)
        {
            close (nFD);
        }

        Expect (HfsFormat (pPath, "Macintosh HD"), "hfs_format() accepts it");

        THfsVolumeInfo Info;
        Expect (HfsDescribe (pPath, &Info), "and it reads back as a volume");
        Expect (strcmp (Info.Name, "Macintosh HD") == 0, "under the name asked for");
        Expect (Info.Blessed == 0, "empty, so with no System Folder: it does not start");
        Expect (Info.bClean, "and clean, since nobody has mounted it yet");
        // What the Mac will really see: standard HFS reserves its tables, so the
        // free space is a little under the size asked for, never above it.
        Expect (Info.TotalKB <= nBytes / 1024 && Info.TotalKB > nBytes / 1024 - 512,
                "the size of the file, give or take the tables");
        Expect (Info.FreeKB <= Info.TotalKB, "and it invents no space");

        // The names libhfs refuses. The Create button refuses them first, but
        // this is where the rule is written, and a rule in two places is a rule
        // that will drift.
        Expect (!HfsFormat (pPath, ""), "an empty name is refused");
        Expect (!HfsFormat (pPath, "Disk:2"), "so is a name with a colon");
        Expect (!HfsFormat (pPath, "a name longer than twenty-seven characters"),
                "and a name too long");
        // Refused, and the volume from before is still there.
        Expect (HfsDescribe (pPath, &Info) && strcmp (Info.Name, "Macintosh HD") == 0,
                "and a refusal does not destroy the volume that was there");

        // The startup volume's "Mac OS ROM", read the way the PowerPC engine
        // reads it when the card names no ROM: by type, in the blessed folder.
        // Stand-in bytes, not a ROM: what is under test is finding and reading
        // the file, not decoding it.
        printf ("\nthe startup volume's ROM file\n");
        static uint8 Rom[70000], Got[80000];
        memcpy (Rom, "<CHRP-BOOT>", 11);
        for (unsigned i = 11; i < sizeof Rom; i++)
        {
            Rom[i] = (uint8) (i * 7);
        }
        char Name[32];
        Expect (HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0,
                "a volume with no System Folder has no ROM file");

        hfsvol *pVolume = hfs_mount (pPath, 0, HFS_MODE_RDWR);
        bool bMade = pVolume != 0 && hfs_mkdir (pVolume, ":System Folder") == 0
                  && hfs_mkdir (pVolume, ":Elsewhere") == 0;
        // A 'tbxi' outside the blessed folder must not be taken.
        hfsfile *pFile = bMade ? hfs_create (pVolume, ":Elsewhere:Mac OS ROM", "tbxi", "chrp") : 0;
        bMade = pFile != 0 && hfs_write (pFile, "not this one", 12) == 12;
        if (pFile != 0)
        {
            hfs_close (pFile);
        }
        hfsdirent Folder;
        hfsvolent Volume;
        bMade = bMade && hfs_stat (pVolume, ":System Folder", &Folder) == 0
             && hfs_vstat (pVolume, &Volume) == 0;
        Volume.blessed = Folder.cnid;
        bMade = bMade && hfs_vsetattr (pVolume, &Volume) == 0;
        if (pVolume != 0)
        {
            hfs_umount (pVolume);
        }
        Expect (bMade, "a System Folder, blessed, and a 'tbxi' file in another folder");
        Expect (HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name) == 0,
                "a 'tbxi' outside the blessed folder is not the ROM file");

        pVolume = hfs_mount (pPath, 0, HFS_MODE_RDWR);
        pFile = pVolume != 0 ? hfs_create (pVolume, ":System Folder:ROM Mac OS", "tbxi", "chrp") : 0;
        bMade = pFile != 0 && hfs_write (pFile, Rom, sizeof Rom) == sizeof Rom;
        const std::vector<uint8_t> Vers = VersFork ("1.1.2");
        bMade = bMade && hfs_setfork (pFile, 1) == 0
             && hfs_write (pFile, Vers.data (), Vers.size ()) == Vers.size ();
        if (pFile != 0)
        {
            hfs_close (pFile);
        }
        if (pVolume != 0)
        {
            hfs_umount (pVolume);
        }
        Expect (bMade, "a 'tbxi' file in the blessed folder, under a localised name");

        memset (Got, 0, sizeof Got);
        const unsigned long nGot = HfsReadRomFile (pPath, Got, sizeof Got, Name, sizeof Name);
        Expect (nGot == sizeof Rom && memcmp (Got, Rom, sizeof Rom) == 0,
                "is found by type and read whole, byte for byte");
        Expect (strcmp (Name, "ROM Mac OS") == 0, "and named as the volume names it");
        char Version[16] = "x";
        Expect (HfsRomFileName (pPath, Name, sizeof Name, Version, sizeof Version) == sizeof Rom
                && strcmp (Version, "1.1.2") == 0,
                "its size is the data fork's, its version the resource fork's 'vers'");
        Expect (HfsReadRomFile (pPath, Got, sizeof Rom - 1, Name, sizeof Name) == 0,
                "a file larger than the buffer is refused, not cut short");
        unlink (pPath);
    }

    // What a pulled plug under Mac OS 7.6 and later leaves, measured on 7.6.1
    // (docs/topics/storage.md): drAtrb 0900, bit 8 still set and bit 11 saying
    // in use, and an MDB older than the catalog, its next catalog ID among them.
    // Read as clean, it went to the Mac unscavenged; the next folder made would
    // have taken an ID already in the catalog.
    printf ("\na volume Mac OS 7.6 left in use\n");
    {
        const char *pPath = "/tmp/okapia-check-bit11.image";
        const unsigned long nBytes = 20UL * 1024 * 1024;
        enum { kAtrb = 1024 + 0x0A, kNxtCNID = 1024 + 0x1E };

        unlink (pPath);
        int nFD = open (pPath, O_RDWR | O_CREAT | O_TRUNC, 0600);
        Expect (nFD >= 0 && ftruncate (nFD, (off_t) nBytes) == 0, "a 20 MB file");
        if (nFD >= 0)
        {
            close (nFD);
        }
        Expect (HfsFormat (pPath, "Macintosh HD"), "formatted");

        // The MDB as it was before three folders were made: what the disk
        // holds when the plug is pulled before Mac OS writes it again
        uint8_t Before[4];
        nFD = open (pPath, O_RDWR);
        Expect (nFD >= 0 && pread (nFD, Before, 4, kNxtCNID) == 4, "the next catalog ID read");
        if (nFD >= 0)
        {
            close (nFD);
        }
        hfsvol *pVolume = hfs_mount (pPath, 0, HFS_MODE_RDWR);
        Expect (pVolume != 0 && hfs_mkdir (pVolume, ":A") == 0 && hfs_mkdir (pVolume, ":B") == 0
                && hfs_mkdir (pVolume, ":C") == 0 && hfs_umount (pVolume) == 0,
                "three folders made, the volume unmounted cleanly");

        const uint8_t Atrb[2] = {0x09, 0x00};
        nFD = open (pPath, O_RDWR);
        Expect (nFD >= 0 && pwrite (nFD, Atrb, 2, kAtrb) == 2 && pwrite (nFD, Before, 4, kNxtCNID) == 4,
                "drAtrb set to 0900 and the next catalog ID put back");
        if (nFD >= 0)
        {
            close (nFD);
        }

        Expect (!HfsInspect (pPath), "0900 reads as in use, not clean");
        THfsVolumeInfo Info;
        Expect (HfsDescribe (pPath, &Info) && !Info.bClean, "and the inventory says so");
        Expect (HfsRepair (pPath), "the repair mounts and unmounts it");

        uint8_t After[6];
        nFD = open (pPath, O_RDONLY);
        Expect (nFD >= 0 && pread (nFD, After, 2, kAtrb) == 2 && pread (nFD, After + 2, 4, kNxtCNID) == 4,
                "the MDB read back");
        if (nFD >= 0)
        {
            close (nFD);
        }
        const unsigned nAtrb = (After[0] << 8) | After[1];
        const unsigned long nOld = ((unsigned long) Before[0] << 24) | (Before[1] << 16) | (Before[2] << 8) | Before[3];
        const unsigned long nNew = ((unsigned long) After[2] << 24) | (After[3] << 16) | (After[4] << 8) | After[5];
        Expect (nNew == nOld + 3, "scavenged: the next catalog ID is past the three folders");
        Expect ((nAtrb & 0x0100) != 0 && (nAtrb & 0x0800) != 0,
                "bit 8 set, bit 11 left for Mac OS's own check at mount");

        // The scavenge marks nothing clean: a later start scavenges again
        // until Mac OS shuts the volume down and clears bit 11 itself
        Expect (!HfsInspect (pPath), "still read as in use after the repair");

        // A clean one is left alone
        const uint8_t Clean[2] = {0x01, 0x00};
        nFD = open (pPath, O_RDWR);
        Expect (nFD >= 0 && pwrite (nFD, Clean, 2, kAtrb) == 2, "drAtrb set to 0100");
        if (nFD >= 0)
        {
            close (nFD);
        }
        Expect (HfsInspect (pPath), "0100 reads as clean");
        unlink (pPath);
    }

    printf ("\na volume's date, as the clock's floor\n");
    {
        // 2026-09-15 00:00, the build time in the local frame.
        const long nBuild = 1789430400L;
        // drLsMod at $FFFFFFFF, as libhfs hands it back (offset by 2082844800).
        const long nSaturated = (long) (0xFFFFFFFFul - 2082844800ul);
        Expect (nSaturated == HFS_SATURATED_DATE, "the saturated value is indeed 2040-02-06 06:28:15");
        Expect (!HfsDateIsPlausible (nSaturated, nBuild),
                "a saturated drLsMod is refused (the clock stayed stuck in 2040)");
        Expect (!HfsDateIsPlausible (nSaturated - 1, nBuild),
                "so is one second before: ten years after the build is not use");
        Expect (HfsDateIsPlausible (nBuild - 86400, nBuild), "yesterday is plausible");
        Expect (HfsDateIsPlausible (nBuild + 5L * 365 * 86400, nBuild),
                "so is five years after the build: a kernel ages");
        Expect (!HfsDateIsPlausible (nBuild + HFS_PLAUSIBLE_AHEAD + 1, nBuild),
                "past the bound, refused");
    }

    printf ("\n%u failure(s)\n", s_nFailures);
    return s_nFailures == 0 ? 0 : 1;
}
