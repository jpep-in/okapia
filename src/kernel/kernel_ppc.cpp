//
// kernel_ppc.cpp — Okapia: bring up the board, then hand it to a PowerMacintosh.
//
// The SheepShaver kernel, and deliberately smaller than the other one. What the
// card is owed before any Macintosh opens it — the inventory, the clock floor,
// the repair and the name of the startup volume — it does exactly as kernel.cpp
// does, through card_okapia.cpp: a card is not less at risk for starting the
// other engine. No shared folder preparation and no restart loop yet.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//
#include "kernel_ppc.h"
#include "okapia_input.h"
#include "okapia_circle.h"
#include "okapia_firmware.h"
#include "card_okapia.h"
#include "okapia_card.h"

#include <stdio.h>
#include <stdlib.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "thunks.h"

#define FROM "okapia-ppc"

// src/common/sheepshaver/main_okapia.cpp
extern bool MacMemoryAllocate (uint32 nRAMSize);
extern bool MacROMLoad (const char *pFileName);
extern bool MacROMLoadFromVolume (const char *pVolume);

// Whether the card holds this file, without saying anything when it does not.
static bool CardFileExists (const char *pName)
{
    FILE *pFile = fopen (CardPath (pName), "rb");
    if (pFile == 0)
    {
        return false;
    }
    fclose (pFile);
    return true;
}

// kpx_cpu/sheepshaver_glue.cpp — the PowerPC emulator itself. There is no
// Start680x0() on this engine: the Macintosh is entered by jumping into the
// ROM's nanokernel at a fixed offset, which is what main_unix.cpp:1387 does.
extern void init_emul_ppc (void);
extern void emul_ppc (uint32 nStart);
extern void exit_emul_ppc (void);

// src/common/tick_okapia.cpp
extern void TickInit (void);
extern void TickStart (void);
extern void TickStop (void);

// src/common/input_okapia.cpp
extern void InputInit (void);


/*
 *  The NanoKernel 2 route (Mac OS 9.1 to 9.2.2), on both hosts: at each start
 *  the startup volume's own "Mac OS ROM" file is taken, and Apple's Trampoline
 *  in it runs behind the fake Open Firmware (open_firmware.cpp), as a New World
 *  Mac's firmware would run it. One path on both hosts: the Trampoline stage
 *  runs in this process, before InitAll, on a CPU of its own
 *  (trampoline_stage_here, sheepshaver_glue.cpp): at its jump into the
 *  NanoKernel it writes its products and returns, and what it touched is put
 *  back as a start finds it (OKAPIA_STATE_DUMP on the desktop, nk2statehash on
 *  either host, check that against a start from the cache). Its products are
 *  cached in /trampoline-cache on the card, by the ROM file's hash, the boot
 *  device, the Mac RAM size and the tree's version (OKAPIA_TRAMPOLINE_NOCACHE=1
 *  makes them again on the desktop). A ROM with a NanoKernel 1 takes
 *  SheepShaver's own route, with no Trampoline.
 *
 *  This file tells the engine through the environment, which newlib keeps on
 *  the Pi too: OKAPIA_TRAMPOLINE_ROM names the ROM copy to load,
 *  OKAPIA_TRAMPOLINE_PRODUCTS the products nk2_setup grafts.
 */
#include "hfs_volume_okapia.h"
#include <limits.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <string.h>

// The data fork of the blessed folder's file of type 'tbxi' (creator 'chrp'), the "Mac OS ROM", whatever its name:
// HFS, or HFS+ bare or behind its wrapper, every offset read from the volume checked (hfs_volume_okapia.cpp).
static unsigned char *VolumeRomRead (const char *pHostPath, unsigned long *pSize, char *pName, size_t nName)
{
    const unsigned long MAX_ROM_FILE = 8 << 20;     // the largest Apple shipped is under 3 MB
    unsigned char *pData = (unsigned char *) malloc (MAX_ROM_FILE);
    if (pData == 0) return 0;
    const unsigned long n = HfsReadRomFile (pHostPath, pData, MAX_ROM_FILE, pName, nName);
    if (n == 0)
    {
        free (pData);
        return 0;
    }
    *pSize = n;
    return pData;
}

// The Apple partition map entry (1-based) of the first Apple_HFS partition, 0 for a volume without a map.
static int HfsVolumeEntry (const char *pHostPath)
{
    FILE *f = fopen (pHostPath, "rb");
    if (f == 0) return 0;
    unsigned char b[512]; int nEntry = 0;
    for (int i = 1; i < 64 && fseek (f, 512L * i, SEEK_SET) == 0 && fread (b, 1, 512, f) == 512; i++)
    {
        if (b[0] != 'P' || b[1] != 'M') break;
        if (strncmp ((const char *) b + 48, "Apple_HFS", 32) == 0) { nEntry = i; break; }
    }
    fclose (f);
    return nEntry;
}

static double NowSeconds (void) { struct timeval t; gettimeofday (&t, 0); return t.tv_sec + t.tv_usec / 1e6; }

static char   s_LiveDev[32], s_LiveRom[1280], s_LiveProducts[1280];
static double s_LiveT0;

// The startup volume's own ROM file, copied into the cache; what the Trampoline stage needs, remembered for
// TrampolineStage (OKAPIA_TRAMPOLINE_ROM names the copy for the ROM load that follows)
static void VolumeRomLoad (void)
{
    // A restart re-executes this process with its environment: the ROM and the products the last startup volume
    // grafted are still named there, and a volume with no ROM file of its own (8.5 installed here) started on them
    // instead of on romppc.
    if (getenv ("OKAPIA_TRAMPOLINE_GRAFTED") != 0)
    {
        unsetenv ("OKAPIA_TRAMPOLINE_ROM");
        unsetenv ("OKAPIA_TRAMPOLINE_PRODUCTS");
        unsetenv ("OKAPIA_TRAMPOLINE_GRAFTED");
    }
    s_LiveDev[0] = s_LiveRom[0] = s_LiveProducts[0] = '\0';     // nothing from an earlier start in this process
    const double t0 = NowSeconds ();

    // The startup volume: OKAPIA_BOOT=cd|disk, else the CD when bootdriver is the CD driver's, else the first disk
    const char *pWant = getenv ("OKAPIA_BOOT");
    bool bCd = pWant != 0 ? strcmp (pWant, "disk") != 0 : PrefsFindInt32 ("bootdriver") == -62;
    const char *pVolume = PrefsFindString (bCd ? "cdrom" : "disk");
    if (pVolume == 0 && bCd)
    {
        bCd = false;
        pVolume = PrefsFindString ("disk");
    }
    if (pVolume == 0)
    {
        fprintf (stderr, "NK2 volume ROM: no startup volume in the preferences\n");
        return;
    }
    char Volume[1024];
    snprintf (Volume, sizeof Volume, "%s", CardPath (pVolume));

    unsigned long nROM = 0;
    char Name[64] = "";
    unsigned char *pROM = VolumeRomRead (Volume, &nROM, Name, sizeof Name);
    if (pROM == 0)
    {
        fprintf (stderr, "NK2 volume ROM: %s has no \"Mac OS ROM\" (tbxi) in its System Folder\n", pVolume);
        return;
    }
    unsigned long long h = 1469598103934665603ULL;     // FNV-1a 64 of the ROM file
    for (unsigned long i = 0; i < nROM; i++)
    {
        h ^= pROM[i];
        h *= 1099511628211ULL;
    }

    const int nEntry = HfsVolumeEntry (Volume);
    char Dev[32];
    if (bCd)
    {
        snprintf (Dev, sizeof Dev, "cd:%d", nEntry);
    }
    else if (nEntry)
    {
        snprintf (Dev, sizeof Dev, "disk:%d", nEntry);
    }
    else
    {
        snprintf (Dev, sizeof Dev, "disk");
    }

    char Dir[1024], RomCard[256], RomHost[1280], Products[1280];
    snprintf (Dir, sizeof Dir, "%s", CardPath ("/trampoline-cache"));
    mkdir (Dir, 0755);
    snprintf (RomCard, sizeof RomCard, "/trampoline-cache/rom-%016llx.rom", h);
    snprintf (RomHost, sizeof RomHost, "%s/rom-%016llx.rom", Dir, h);
    char DevFile[32];
    snprintf (DevFile, sizeof DevFile, "%s", Dev);
    for (char *c = DevFile; *c; c++)
    {
        if (*c == ':')
        {
            *c = '-';
        }
    }
    // The products carry the device tree the fake Open Firmware gave the Trampoline: a change to that tree
    // (open_firmware.cpp) bumps TRAMPOLINE_TREE_VERSION, or the cards keep starting with the old one. The tree's memory
    // node, the HTAB and where the Trampoline puts things follow the Mac RAM size: it is in the name too.
    static const unsigned TRAMPOLINE_TREE_VERSION = 3;     // 2: the cpu node at 1 GHz (2026-12-03); 3: /okapia-console
    const unsigned nRamMB = (unsigned) (RAMSize >> 20);   // as allocated
    // "-c1": the compact file (open_firmware.cpp, trampoline_dump), 0x182000 bytes; the sparse "-t3.bin" before it
    // is not read
    snprintf (Products, sizeof Products, "%s/products-%016llx-%s-%um-t%u-c1.bin", Dir, h, DevFile, nRamMB,
              TRAMPOLINE_TREE_VERSION);
    struct stat St;
    if (stat (RomHost, &St) != 0 || (unsigned long) St.st_size != nROM)
    {
        // A copy that is not whole (a full card, a start stopped here) has the wrong size and is written again
        FILE *f = fopen (RomHost, "wb");
        bool bOK = f != 0 && fwrite (pROM, 1, nROM, f) == nROM;
        if (f != 0 && fclose (f) != 0)
        {
            bOK = false;
        }
        if (!bOK)
        {
            remove (RomHost);
            free (pROM);
            fprintf (stderr, "NK2 volume ROM: cannot copy it to %s\n", RomHost);
            return;
        }
    }
    free (pROM);
    fprintf (stderr, "NK2 volume ROM: startup volume %s, its \"%s\" (%lu bytes, hash %016llx), boot device %s\n",
             pVolume, Name, nROM, h, Dev);

    setenv ("OKAPIA_TRAMPOLINE_ROM", RomCard, 1);
    setenv ("OKAPIA_TRAMPOLINE_GRAFTED", "1", 1);
    snprintf (s_LiveDev, sizeof s_LiveDev, "%s", Dev);
    snprintf (s_LiveRom, sizeof s_LiveRom, "%s", RomHost);
    snprintf (s_LiveProducts, sizeof s_LiveProducts, "%s", Products);
    s_LiveT0 = t0;
}

// The Trampoline stage, once the ROM is loaded and known to carry a NanoKernel 2 (a NanoKernel 1 ROM takes SheepShaver's
// own route, which needs no Trampoline). In this process, before InitAll, on both hosts (sheepshaver_glue.cpp). False
// when a NanoKernel 2 ROM gets no products: the route cannot start without them.
static bool TrampolineStage (void)
{
    extern uint32 nk2_version;
    if (!nk2_version)
    {
        if (s_LiveProducts[0] != '\0')
        {
            fprintf (stderr, "NK2 Trampoline: no NanoKernel 2 in this ROM: SheepShaver's route, no Trampoline\n");
        }
        return true;
    }
    if (s_LiveProducts[0] == '\0')
    {
        // romppc, or the rom fallback, named a NanoKernel 2 file: the Trampoline's products are keyed by the startup
        // volume's own ROM file, and that volume has none
        fprintf (stderr, "NK2 Trampoline: a NanoKernel 2 ROM that is not the startup volume's own: no products\n");
        return false;
    }
    const char *Products = s_LiveProducts;
    extern const uint32 trampoline_products_size;     // open_firmware.cpp: the products file's size
    struct stat St;
    const bool bCached = stat (Products, &St) == 0 && (uint32) St.st_size == trampoline_products_size
                         && getenv ("OKAPIA_TRAMPOLINE_NOCACHE") == 0;
    if (!bCached)
    {
        // Written beside, then renamed: a start stopped in the middle leaves a .part the next one writes again, never
        // a products file that is not whole
        extern bool trampoline_stage_here (const char *pRom, const char *pProducts, const char *pBootDev);
        char Part[1300];
        snprintf (Part, sizeof Part, "%s.part", Products);
        fprintf (stderr, "NK2 Trampoline: the stage, ROM %s, boot device %s\n", s_LiveRom, s_LiveDev);
        const double t1 = NowSeconds ();
        if (!trampoline_stage_here (s_LiveRom, Part, s_LiveDev))
        {
            remove (Part);
            fprintf (stderr, "NK2 Trampoline: the stage failed: no products, this volume cannot start\n");
            return false;
        }
        remove (Products);      // a file of the wrong size (an older format): rename does not replace on FAT
        if (rename (Part, Products) != 0)
        {
            fprintf (stderr, "NK2 Trampoline: cannot name the products %s\n", Products);
            return false;
        }
        fprintf (stderr, "NK2 Trampoline: stage %.2f s, state reset\n", NowSeconds () - t1);
    }
    setenv ("OKAPIA_TRAMPOLINE_PRODUCTS", Products, 1);
    fprintf (stderr, "NK2 Trampoline: products %s (%s), %.2f s\n", Products, bCached ? "cached" : "made now",
             NowSeconds () - s_LiveT0);
    return true;
}

// The state the Macintosh's first instruction meets, for a test of the Trampoline stage: a start after a stage in this
// process and a start from the cache must meet the same one. nk2statehash logs a hash of it on either host (FNV-1a 64
// over 64-bit words), and each part's own (low 32 bits: which part differs); OKAPIA_STATE_DUMP=<file> on the desktop
// writes the parts whole and stops. The parts: Mac RAM (to the ROM area), the ROM area, SheepShaver's own area, the
// screen, low memory, the kernel bank, the graft, Heathrow's registers, the route's segment registers, SPRs and MSR, the
// GPRs, LR and CTR. Left out of the hash: Time ($20C, in Mac RAM on this route), which the 1 Hz tick, started before
// this, sets from the host's clock.
static void Nk2StateCheck (void)
{
    extern uint32 nk2_version;
#ifdef OKAPIA_HOSTED
    const char *pDump = getenv ("OKAPIA_STATE_DUMP");
#else
    const char *pDump = 0;
#endif
    if (!nk2_version || (pDump == 0 && !PrefsFindBool ("nk2statehash")))
    {
        return;
    }
    extern uint32 gGuestLow, gGuestSize, nk2_msr, nk2_sr[16], nk2_spr[1024];
    extern uint8 gZeroPage[0x3000], gKernelBank[0x450000], gGraft64[0x180000], gHeathrowRegs[0x40];
    extern bool ppc_sample_regs (uint32 *, uint32 *, uint32 *, uint32 *);
    extern uint32 MacFrameBufferGuest (void);
    uint32 Regs[35] = { 0 }, Pc = 0;
    ppc_sample_regs (Regs, &Pc, &Regs[32], &Regs[33]);
    Regs[34] = nk2_msr;
    const uint32 nSheep = ROMBase + 0x500000;       // past the ROM area: the interrupt stack, SheepMem
    const uint32 nFrame = MacFrameBufferGuest ();   // the screen, last in the block
    const struct { const void *p; size_t n; } Part[] = {
        { Mac2HostAddr (gGuestLow), ROMBase - gGuestLow }, { Mac2HostAddr (ROMBase), 0x500000 },
        { Mac2HostAddr (nSheep), nFrame - nSheep }, { Mac2HostAddr (nFrame), gGuestLow + gGuestSize - nFrame },
        { gZeroPage, sizeof gZeroPage }, { gKernelBank, sizeof gKernelBank },
        { gGraft64, sizeof gGraft64 }, { gHeathrowRegs, sizeof gHeathrowRegs }, { nk2_sr, sizeof nk2_sr },
        { nk2_spr, 1024 * sizeof (uint32) }, { Regs, sizeof Regs },
    };
    const unsigned nParts = sizeof Part / sizeof Part[0];
    unsigned long long h = 1469598103934665603ULL;
    char Each[nParts * 9 + 1];
    Each[0] = '\0';
    for (unsigned k = 0; k < nParts; k++)
    {
        const uint8 *b = (const uint8 *) Part[k].p;
        unsigned long long p = 1469598103934665603ULL;
        for (size_t i = 0; i + 8 <= Part[k].n; i += 8)
        {
            unsigned long long w;
            memcpy (&w, b + i, 8);
            if (k == 0 && i == 0x208)
            {
                memset ((uint8 *) &w + 4, 0, 4);    // Time, $20C: the host's clock
            }
            h = (h ^ w) * 1099511628211ULL;
            p = (((p ^ w) * 1099511628211ULL) ^ (w >> 32)) * 1099511628211ULL;
        }
        snprintf (Each + 9 * k, sizeof Each - 9 * k, "%08x%s", (unsigned) p, k + 1 < nParts ? " " : "");
    }
    fprintf (stderr, "NK2 state hash at the first instruction: %016llx (parts %s)\n", h, Each);
    CLogger::Get ()->Write (FROM, LogNotice, "NK2 state hash at the first instruction: %016llx", h);
#ifdef OKAPIA_HOSTED
    if (pDump != 0)
    {
        if (FILE *f = fopen (pDump, "wb"))
        {
            for (unsigned k = 0; k < sizeof Part / sizeof Part[0]; k++)
            {
                fwrite (Part[k].p, 1, Part[k].n, f);
            }
            fclose (f);
        }
        fprintf (stderr, "State dump: %s (guest block %08x + %08x)\n", pDump, (unsigned) gGuestLow,
                 (unsigned) gGuestSize);
        _exit (0);
    }
#endif
}

// A PowerMacintosh wants more than a Quadra before it will start at all.
static const uint32 MIN_MAC_RAM = 16 * 1024 * 1024;

CKernelPPC::CKernelPPC (void)
{
}

CKernelPPC::~CKernelPPC (void)
{
}

// kpx's flight recorder (patches/macemu/0022): the last 32,768 instructions,
// every register at level 2. Hosted only, when OKAPIA_PPC_FLIGHT is set: the
// ring goes to ppc-flight.log in the folder this run uses, at the first
// illegal instruction (kpx dumps it then itself), at Shut Down and when the
// engine stops. The level is the build's, PPC_FLIGHT_RECORDER through PPCEXTRA
// on the desktop; the kernel's default build records nothing.
#ifdef OKAPIA_HOSTED
extern const char *DesktopRoot (void);     // src/hosts/desktop
#endif
extern bool ppc_jit_running (void);       // patches/macemu/0027
extern bool ppc_flight_start (const char *pDumpPath);
extern bool ppc_flight_dump (void);

static void FlightStart (void)
{
#ifdef OKAPIA_HOSTED
    if (getenv ("OKAPIA_PPC_FLIGHT") == 0)
    {
        return;
    }
    static char s_Path[1024];
    snprintf (s_Path, sizeof s_Path, "%s/ppc-flight.log", DesktopRoot ());
    if (ppc_flight_start (s_Path))
    {
        CLogger::Get ()->Write (FROM, LogNotice, "Flight recorder on, dumps to %s", s_Path);
    }
    else
    {
        CLogger::Get ()->Write (FROM, LogWarning, "OKAPIA_PPC_FLIGHT: this build has no flight recorder");
    }
#endif
}

bool CKernelPPC::Initialize (void)
{
    if (!OkapiaBoard ().Start (FROM))
    {
        return false;
    }
    OkapiaBoard ().StartConsole ();

    if (!OkapiaBoard ().StartCard ())
    {
        CLogger::Get ()->Write (FROM, LogError, "No SD card, or it will not mount");
        return false;
    }

    // The preferences say how much Mac RAM to allocate, so they come first —
    // the one thing allowed before the block.
    int argc = 0;
    char **argv = 0;
    PrefsInit (0, argc, argv);
    // SheepShaver's own "jit" turns kpx's translator on; on this card it says
    // what the 68k engine does, and "jitppc" speaks for this one
    PrefsReplaceBool ("jit", PrefsFindBool ("jitppc"));

    uint32 nRAMSize = (uint32) PrefsFindInt32 ("ramsize");
    if (nRAMSize < MIN_MAC_RAM)
    {
        CLogger::Get ()->Write (FROM, LogError, "ramsize %u is below the %u MB floor",
                                (unsigned) nRAMSize,
                                (unsigned) (MIN_MAC_RAM / (1024 * 1024)));
        return false;
    }

    // Before any driver allocates: Circle serves large blocks by walking
    // forward through free space.
    if (!MacMemoryAllocate (nRAMSize))
    {
        return false;
    }

    if (!OkapiaBoard ().StartUSB ())
    {
        CLogger::Get ()->Write (FROM, LogWarning, "No USB: keyboard and mouse unavailable");
    }
    FwInputWatch ();

    return true;
}

TOkapiaExit CKernelPPC::Run (bool bSwitched)
{
    // The firmware has its say first, exactly as on the other engine: the card
    // is mounted, the preferences are read and USB is up. It is also what reads
    // the card's answer to "which emulator", and this image carries one — so a
    // startup volume asking for the other one is handed over to it.
    // Skipped on the pass that follows a hand-over: see CKernel::Run.
    FirmwareSetLogFlush (BoardLogFlush);
    const TFirmwareResult Result = bSwitched ? FirmwareBoot
                                             : FirmwareRun (FirmwareEnginePowerPC);
    // The Journal page may have changed it.
    BoardSerialLog (SerialLogWanted ());
    switch (Result)
    {
    case FirmwareHalt:
        CLogger::Get ()->Write (FROM, LogNotice, "Powered off from the firmware");
        return OkapiaHalt;

    case FirmwareReboot:
        return OkapiaReboot;

    case FirmwareBoot:
    default:
        break;
    }

    if (FirmwareWantedEngine () != FirmwareEnginePowerPC)
    {
        return OkapiaSwitchTo68k;
    }

    // Before the ROM and before InitAll, in that order, because ThunksInit()
    // inside InitAll allocates out of this area — and with base left at zero it
    // allocates out of Low Memory instead, silently. Upstream does it at
    // main_unix.cpp:1142, three lines before loading the ROM.
    if (!SheepMem::Init ())
    {
        CLogger::Get ()->Write (FROM, LogError, "SheepMem would not initialise");
        return OkapiaHalt;
    }

    // What kernel.cpp does before its own InitAll, in the same order and by the
    // same code: the inventory, the clock raised from it before anything can
    // stamp a date, then the repair — which also names the volume this session
    // is about, and run-test.sh judges the volume that line names. Before the
    // ROM, because the startup volume may be where the ROM comes from.
    CardInventory ();
    CardRefineClock ();
    if (!CardPrepareVolumes ())
    {
        return OkapiaHalt;
    }
    if (CardRepairOnly ())
    {
        return OkapiaHalt;
    }

    // This engine's own ROM when the card names one that is there; else the
    // startup volume's "Mac OS ROM", as a New World Mac's firmware would load
    // it (main_okapia.cpp); else the other engine's keyword. A card holds both
    // Macintoshes, and they do not take the same ROM — SheepShaver runs a real
    // PowerMac one where Basilisk replaces the Toolbox.
    VolumeRomLoad ();      // the startup volume's own ROM file first, at each start, on both hosts
    const char *pROM = PrefsFindString ("romppc");
    if (const char *pLive = getenv ("OKAPIA_TRAMPOLINE_ROM"))
    {
        pROM = pLive;       // its copy in the card's /trampoline-cache
    }
    bool bROM = false;
    if (pROM != 0 && pROM[0] != '\0' && CardFileExists (pROM))
    {
        bROM = MacROMLoad (pROM);
    }
    else
    {
        if (pROM != 0 && pROM[0] != '\0')
        {
            CLogger::Get ()->Write (FROM, LogWarning, "romppc %s: not on the card", pROM);
        }
        const char *pVolume = CardBootVolume ();
        bROM = pVolume[0] != '\0' && MacROMLoadFromVolume (pVolume);
        if (!bROM)
        {
            pROM = PrefsFindString ("rom");
            bROM = pROM != 0 && pROM[0] != '\0' && MacROMLoad (pROM);
        }
    }
    if (!bROM)
    {
        CLogger::Get ()->Write (FROM, LogError, "No ROM for the PowerPC Macintosh: name one with romppc, or start "
                                "a volume installed on a New World Mac (Mac OS 8.5 to 9.0.4)");
        return OkapiaHalt;
    }
    if (!TrampolineStage ())     // the Trampoline's products for a NanoKernel 2 ROM, made or cached
    {
        CLogger::Get ()->Write (FROM, LogError, "The Trampoline stage failed: Mac OS 9.1 and later cannot start "
                                "without its products");
        return OkapiaHalt;
    }

    // The processor the Macintosh is told it has, before InitAll: PatchROM,
    // the nanokernel's data, Gestalt and the Name Registry all read PVR, and
    // on the NanoKernel 2 route so does the decoder: without AltiVec (all but
    // the 7400), a vector instruction is illegal there, as on the processor,
    // and the kernel's boot-time test for AltiVec gives the true answer. On
    // the older route a 750 still executes vector forms if code asks. The
    // choice changes what Mac OS and its programs see, not the speed of the
    // emulation. Every processor SheepShaver's tables describe
    // (rom_patches.cpp's cache table, name_registry.cpp's "PowerPC,…" node);
    // the low half is a revision of the chip.
    static const struct { int nModel; uint32 nPVR; } s_Cpus[] =
    {
        { 601,  0x00010001 }, { 603,  0x00060101 },     // 603 means a 603e
        { 604,  0x00040103 }, { 6049, 0x00090202 },     // 6049: a 604e
        { 750,  0x00080202 },                           // the revision open_firmware.cpp's cpu-version names
        { 7400, 0x000c0000 },
    };
    int nCpuPpc = (int) PrefsFindInt32 ("cpuppc");
    if (PrefsFindBool ("cpuppcauto") || nCpuPpc == 0)
    {
        // Auto: the newest processor the startup System names, measured in
        // Apple System Profiler (docs/topics/engine-powerpc.md): 8.1 to 8.6
        // show a G4 as "Unknown type" and know the G3; before 7.6 there is
        // nothing to show it, and a 604e starts everything there.
        THfsSystemVersion Version;
        const char *pVolume = CardBootVolume ();
        const unsigned nCode = pVolume[0] != '\0' && HfsSystemVersion (pVolume, &Version)
                             ? Version.nMajor * 100 + Version.nMinor * 10 + Version.nBugfix : 0;
        nCpuPpc = nCode == 0 || nCode >= 900 ? 7400 : nCode >= 800 ? 750 : 6049;
        CLogger::Get ()->Write (FROM, LogNotice, "cpuppc auto: System %u, a PowerPC %d", nCode, nCpuPpc);
    }
    extern uint32 nk2_version;
    if (nk2_version && nCpuPpc == 601)
    {
        // A NanoKernel 2 ROM never ran on a 601: Mac OS 9 stays on a grey
        // screen, the kernel meeting instructions the 601 lacks. A G3, the
        // oldest processor of the machines that ROM was written for.
        CLogger::Get ()->Write (FROM, LogWarning, "cpuppc 601: a NanoKernel 2 ROM needs a 603 or later, a 750");
        nCpuPpc = 750;
    }
    PVR = 0;
    for (const auto &C : s_Cpus)
    {
        if (C.nModel == nCpuPpc)
        {
            PVR = C.nPVR;
        }
    }
    if (PVR == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "cpuppc %d is not a processor Okapia knows: a 7400", nCpuPpc);
        nCpuPpc = 7400;
        PVR = 0x000c0000;
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Processor: PowerPC %d (PVR %08X)", nCpuPpc, (unsigned) PVR);

    CLogger::Get ()->Write (FROM, LogNotice, "Initialising the emulator");
    if (!InitAll (0))
    {
        CLogger::Get ()->Write (FROM, LogError, "InitAll failed");
        return OkapiaHalt;
    }

    CLogger::Get ()->Write (FROM, LogNotice,
                            "Mac RAM at %p (guest 0x%08X), ROM at %p (guest 0x%08X)",
                            RAMBaseHost, (unsigned) RAMBase,
                            ROMBaseHost, (unsigned) ROMBase);
    // Whether the first idle will be logged (platform_bits_okapia.cpp): the
    // boot signal the test scripts wait for
    extern void IdlePatchReport (void);
    IdlePatchReport ();

    InputInit ();
    TickInit ();
    TickStart ();

    CLogger::Get ()->Write (FROM, LogNotice, "Entering PowerPC execution");
    BoardLogFlush ();       // everything up to here, before anything can crash
#ifdef JIT_PPC_ENV
    extern void JitPpcPrepare (void);       // jit_ppc_circle.cpp
    JitPpcPrepare ();       // the translator reads its switches at its start
#endif
    init_emul_ppc ();
    if (PrefsFindBool ("jitppc"))
    {
        if (ppc_jit_running ())
        {
            CLogger::Get ()->Write (FROM, LogNotice, "PowerPC translator running");
#ifdef JIT_PPC_SELFTEST
            extern void JitPpcSelfTest (void);      // jit_ppc_circle.cpp
            JitPpcSelfTest ();      // before the Macintosh's first instruction
#endif
        }
        else
        {
            CLogger::Get ()->Write (FROM, LogWarning, "jitppc: no PowerPC translator in this build, or no memory for it");
        }
    }
    FlightStart ();
    Nk2StateCheck ();       // a test: nk2statehash, OKAPIA_STATE_DUMP (desktop)
    emul_ppc (ROMBase + 0x310000);  // does not return until the Macintosh stops
    TickStop ();
    ppc_flight_dump ();     // before the CPU goes; false and nothing when not recording
    exit_emul_ppc ();

    CLogger::Get ()->Write (FROM, LogNotice, "PowerPC execution ended");
    ExitAll ();

    // Back to the firmware, by way of the board rather than by going round.
    // Reaching here is not a shut down — that goes through QuitEmulator(),
    // which closes the drivers and halts without ever returning — so it is a
    // restart or a stop nobody named, and both want the menu.
    //
    // The other engine loops instead: Basilisk's reset opcode unwinds the
    // interpreter and InitAll() can be paired with ExitAll(). This one cannot
    // yet — SheepShaver has no restart path upstream, it exits the process — so
    // a second InitAll() over a torn-down nanokernel is untested and would fail
    // in a way nobody could read. A reset costs a second and brings the window
    // back, which is what a person restarting wants; halting left them with no
    // way to change System at all.
    return OkapiaReboot;
}
