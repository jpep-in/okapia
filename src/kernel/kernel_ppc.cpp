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


#ifdef OKAPIA_HOSTED
/*
 *  PROBE (NanoKernel 2 route, compat-assets/probes-os9/nk2-loader-design.md, "Dynamic adaptation"): the startup
 *  volume's own "Mac OS ROM" file and Apple's Trampoline run behind the fake Open Firmware at each start, instead of a
 *  frozen ram-boot-*.bin. On with PROBE_LIVE=1. The Trampoline stage runs in a child process (it ends by dumping the
 *  products and exiting), on a throwaway copy of the card; its products are cached in /probe-cache by the ROM file's
 *  hash and the boot device (PROBE_LIVE_NOCACHE=1 makes them again).
 */
extern "C" {
#include "hfs.h"
}
#include "okapia_card.h"
#include <limits.h>
#include <spawn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <mach-o/dyld.h>
#include <string.h>
#include <stdlib.h>
extern char **environ;

// The data fork of the blessed folder's file of type 'tbxi' (creator 'chrp'), the "Mac OS ROM", whatever its name.
static unsigned char *ProbeVolumeROM (const char *pHostPath, unsigned long *pSize, char *pName, size_t nName)
{
    hfsvol *pVol = hfs_mount (pHostPath, 0, HFS_MODE_RDONLY);
    if (pVol == 0) pVol = hfs_mount (pHostPath, 1, HFS_MODE_RDONLY);    // the first HFS partition of a partitioned medium
    if (pVol == 0) { fprintf (stderr, "PROBE LIVE: %s: cannot mount (%s)\n", pHostPath, hfs_error ? hfs_error : "?"); return 0; }
    unsigned char *pData = 0;
    hfsvolent Ent;
    if (hfs_vstat (pVol, &Ent) == 0 && Ent.blessed != 0 && hfs_setcwd (pVol, Ent.blessed) == 0)
    {
        hfsdir *pDir = hfs_opendir (pVol, ":");
        hfsdirent D;
        while (pDir != 0 && hfs_readdir (pDir, &D) == 0)
        {
            if (getenv ("PROBE_LIVE_LS")) fprintf (stderr, "PROBE LIVE ls: %s %s/%s\n", D.name, D.u.file.type, D.u.file.creator);
            if ((D.flags & HFS_ISDIR) || strcmp (D.u.file.type, "tbxi") != 0) continue;
            hfsfile *pFile = hfs_open (pVol, D.name);
            if (pFile == 0) continue;
            const unsigned long n = D.u.file.dsize;
            pData = (unsigned char *) malloc (n);
            if (pData != 0 && hfs_setfork (pFile, 0) == 0 && hfs_read (pFile, pData, n) == (long) n)
            {
                *pSize = n; snprintf (pName, nName, "%s", D.name);
            }
            else { free (pData); pData = 0; }
            hfs_close (pFile);
            break;
        }
        if (pDir != 0) hfs_closedir (pDir);
    }
    hfs_umount (pVol);
    return pData;
}

// HFS+ (an HFS+ volume, plain, in a partition, or embedded in an HFS wrapper, as Mac OS 9 formats a disk): the data
// fork of the file of type 'tbxi' in the blessed folder (volume header finderInfo[0]). Only what reading one file of
// at most 8 extents needs: the volume header, the catalog B-tree's leaves, big-endian throughout.
static unsigned long PBe32 (const unsigned char *p) { return (unsigned long) p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static unsigned PBe16 (const unsigned char *p) { return p[0] << 8 | p[1]; }
static bool PRead (FILE *f, unsigned long long off, void *p, size_t n) { return fseeko (f, (off_t) off, SEEK_SET) == 0 && fread (p, 1, n, f) == n; }

static unsigned char *ProbeHfsPlusROM (const char *pHostPath, unsigned long *pSize, char *pName, size_t nName)
{
    FILE *f = fopen (pHostPath, "rb"); if (f == 0) return 0;
    unsigned char b[512]; unsigned long long base = 0;
    for (int i = 1; i < 64 && PRead (f, 512ULL * i, b, 512) && b[0] == 'P' && b[1] == 'M'; i++)
        if (strncmp ((const char *) b + 48, "Apple_HFS", 32) == 0) { base = 512ULL * PBe32 (b + 8); break; }
    unsigned char *pData = 0;
    if (!PRead (f, base + 1024, b, 512)) { fclose (f); return 0; }
    if (b[0] == 'B' && b[1] == 'D' && PBe16 (b + 0x7c) == 0x482b)	// an HFS wrapper: the embedded volume
        base += 512ULL * PBe16 (b + 0x1c) + (unsigned long long) PBe16 (b + 0x7e) * PBe32 (b + 0x14);
    if (!PRead (f, base + 1024, b, 512) || PBe16 (b) != 0x482b) { fclose (f); return 0; }
    const unsigned long nBlock = PBe32 (b + 0x28), nBlessed = PBe32 (b + 0x50);
    const unsigned char *cat = b + 0x110;	// catalogFile HFSPlusForkData
    const unsigned long long nCat = (unsigned long long) PBe32 (cat) << 32 | PBe32 (cat + 4);
    unsigned char *pCat = (unsigned char *) malloc ((size_t) nCat);
    unsigned long long nGot = 0;
    for (int e = 0; e < 8 && pCat != 0 && nGot < nCat; e++)
    {
        const unsigned long s = PBe32 (cat + 16 + 8 * e), n = PBe32 (cat + 20 + 8 * e);
        unsigned long long len = (unsigned long long) n * nBlock; if (len > nCat - nGot) len = nCat - nGot;
        if (n == 0 || !PRead (f, base + (unsigned long long) s * nBlock, pCat + nGot, (size_t) len)) break;
        nGot += len;
    }
    if (pCat != 0 && nGot == nCat && nBlessed != 0)
    {
        const unsigned nNode = PBe16 (pCat + 14 + 18);
        unsigned long node = PBe32 (pCat + 14 + 10);	// firstLeafNode
        for (int guard = 0; node != 0 && (unsigned long long) (node + 1) * nNode <= nCat && guard < 100000 && pData == 0; guard++)
        {
            const unsigned char *nd = pCat + (size_t) node * nNode;
            const unsigned nRec = PBe16 (nd + 10);
            for (unsigned r = 0; r < nRec && pData == 0; r++)
            {
                const unsigned off = PBe16 (nd + nNode - 2 * (r + 1));
                const unsigned char *k = nd + off; const unsigned kl = PBe16 (k);
                if (PBe32 (k + 2) != nBlessed) continue;
                const unsigned char *d = k + 2 + kl; if ((d - nd) & 1) d++;
                if (PBe16 (d) != 2 || memcmp (d + 48, "tbxi", 4) != 0) continue;	// a file record of type 'tbxi'
                const unsigned long long sz = (unsigned long long) PBe32 (d + 88) << 32 | PBe32 (d + 92);
                pData = (unsigned char *) malloc ((size_t) sz); unsigned long long got = 0;
                for (int e = 0; e < 8 && pData != 0 && got < sz; e++)
                {
                    const unsigned long s = PBe32 (d + 104 + 8 * e), n = PBe32 (d + 108 + 8 * e);
                    unsigned long long len = (unsigned long long) n * nBlock; if (len > sz - got) len = sz - got;
                    if (n == 0 || !PRead (f, base + (unsigned long long) s * nBlock, pData + got, (size_t) len)) break;
                    got += len;
                }
                if (got != sz) { free (pData); pData = 0; continue; }
                *pSize = (unsigned long) sz;
                const unsigned nl = PBe16 (k + 6); unsigned i = 0;	// the name, ASCII part of its UTF-16
                for (; i < nl && i + 1 < nName; i++) pName[i] = k[9 + 2 * i] < 0x80 && k[8 + 2 * i] == 0 ? k[9 + 2 * i] : '?';
                pName[i] = 0;
            }
            node = PBe32 (nd);	// fLink
        }
    }
    free (pCat); fclose (f);
    return pData;
}

// The Apple partition map entry (1-based) of the first Apple_HFS partition, 0 for a volume without a map.
static int ProbeHfsEntry (const char *pHostPath)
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

static double ProbeNow (void) { struct timeval t; gettimeofday (&t, 0); return t.tv_sec + t.tv_usec / 1e6; }

static char s_LiveDev[32], s_LiveRom[1280], s_LiveProducts[1280], s_LiveLog[1280], s_LiveRomCard[256];
static double s_LiveT0;

static void ProbeLiveGraft (void)
{
    if (getenv ("PROBE_LIVE") == 0 || getenv ("PROBE_TRAMP") != 0) return;
    // A restart re-executes this process with its environment: the ROM the last startup volume grafted is still named
    // there, and a volume with no ROM file of its own (8.5 installed here) started on it instead of on romppc.
    if (getenv ("PROBE_LIVE_GRAFTED") != 0) { unsetenv ("PROBE_ROMPPC"); unsetenv ("PROBE_LIVE_GRAFTED"); }
    const double t0 = ProbeNow ();

    // The startup volume: OKAPIA_BOOT=cd|disk, else the CD when bootdriver is the CD driver's, else the first disk
    const char *pWant = getenv ("OKAPIA_BOOT");
    bool bCd = pWant != 0 ? strcmp (pWant, "disk") != 0 : PrefsFindInt32 ("bootdriver") == -62;
    const char *pVolume = PrefsFindString (bCd ? "cdrom" : "disk");
    if (pVolume == 0 && bCd) { bCd = false; pVolume = PrefsFindString ("disk"); }
    if (pVolume == 0) { fprintf (stderr, "PROBE LIVE: no startup volume in the preferences\n"); return; }
    char Volume[1024]; snprintf (Volume, sizeof Volume, "%s", CardPath (pVolume));

    unsigned long nROM = 0; char Name[64] = "";
    unsigned char *pROM = 0;
    if (const char *pForce = getenv ("PROBE_LIVE_ROM"))	// a test: another ROM file than the volume's own
    {
        FILE *f = fopen (pForce, "rb");
        if (f != 0) { fseek (f, 0, SEEK_END); nROM = ftell (f); fseek (f, 0, SEEK_SET); pROM = (unsigned char *) malloc (nROM);
                      if (fread (pROM, 1, nROM, f) != nROM) { free (pROM); pROM = 0; } fclose (f); }
        const char *pBase = strrchr (pForce, '/'); snprintf (Name, sizeof Name, "%s (PROBE_LIVE_ROM)", pBase ? pBase + 1 : pForce);
    }
    else pROM = ProbeVolumeROM (Volume, &nROM, Name, sizeof Name);
    if (pROM == 0 && getenv ("PROBE_LIVE_ROM") == 0) pROM = ProbeHfsPlusROM (Volume, &nROM, Name, sizeof Name);	// HFS+, wrapped or not
    if (pROM == 0) { fprintf (stderr, "PROBE LIVE: %s has no \"Mac OS ROM\" (tbxi) in its System Folder\n", pVolume); return; }
    unsigned long long h = 1469598103934665603ULL;	// FNV-1a 64 of the ROM file
    for (unsigned long i = 0; i < nROM; i++) { h ^= pROM[i]; h *= 1099511628211ULL; }

    const int nEntry = ProbeHfsEntry (Volume);
    char Dev[32];
    if (bCd) snprintf (Dev, sizeof Dev, "cd:%d", nEntry);
    else if (nEntry) snprintf (Dev, sizeof Dev, "disk:%d", nEntry);
    else snprintf (Dev, sizeof Dev, "disk");

    char Dir[1024], RomCard[256], RomHost[1280], Products[1280], Log[1280];
    snprintf (Dir, sizeof Dir, "%s", CardPath ("/probe-cache"));
    mkdir (Dir, 0755);
    snprintf (RomCard, sizeof RomCard, "/probe-cache/rom-%016llx.rom", h);
    snprintf (RomHost, sizeof RomHost, "%s/rom-%016llx.rom", Dir, h);
    char DevFile[32]; snprintf (DevFile, sizeof DevFile, "%s", Dev); for (char *c = DevFile; *c; c++) if (*c == ':') *c = '-';
    // The products carry the device tree the fake Open Firmware gave the Trampoline: a change to that tree
    // (probe_of.cpp) bumps PROBE_TREE, or the cards keep starting with the old one. The tree's memory node, the HTAB
    // and where the Trampoline puts things follow the Mac RAM size: it is in the name too.
    static const unsigned PROBE_TREE = 2;	// 2: the cpu node at 1 GHz (2026-12-03)
    const unsigned nRamMB = (unsigned) (RAMSize >> 20);   // as allocated
    snprintf (Products, sizeof Products, "%s/products-%016llx-%s-%um-t%u.bin", Dir, h, DevFile, nRamMB, PROBE_TREE);
    snprintf (Log, sizeof Log, "%s/products-%016llx-%s-%um-t%u.log", Dir, h, DevFile, nRamMB, PROBE_TREE);
    struct stat St;
    if (stat (RomHost, &St) != 0 || (unsigned long) St.st_size != nROM)
    {
        FILE *f = fopen (RomHost, "wb"); if (f) { fwrite (pROM, 1, nROM, f); fclose (f); }
    }
    free (pROM);
    fprintf (stderr, "PROBE LIVE: startup volume %s, its \"%s\" (%lu bytes, hash %016llx), boot device %s\n", pVolume, Name, nROM, h, Dev);

    setenv ("PROBE_ROMPPC", RomCard, 1);
    setenv ("PROBE_LIVE_GRAFTED", "1", 1);
    snprintf (s_LiveDev, sizeof s_LiveDev, "%s", Dev); snprintf (s_LiveRom, sizeof s_LiveRom, "%s", RomHost);
    snprintf (s_LiveProducts, sizeof s_LiveProducts, "%s", Products); snprintf (s_LiveLog, sizeof s_LiveLog, "%s", Log);
    snprintf (s_LiveRomCard, sizeof s_LiveRomCard, "%s", RomCard); s_LiveT0 = t0;
}

// The Trampoline stage, once the ROM is loaded and known to carry a NanoKernel 2 (a NanoKernel 1 ROM takes SheepShaver's
// own route, which needs no Trampoline).
static void ProbeLiveStage (void)
{
    extern uint32 probe_nk2;
    if (s_LiveProducts[0] == '\0') return;
    if (!probe_nk2) { fprintf (stderr, "PROBE LIVE: no NanoKernel 2 in this ROM: SheepShaver's route, no Trampoline\n"); return; }
    const char *Dev = s_LiveDev, *RomHost = s_LiveRom, *Products = s_LiveProducts, *Log = s_LiveLog, *RomCard = s_LiveRomCard;
    const double t0 = s_LiveT0; struct stat St;
    const bool bCached = stat (Products, &St) == 0 && St.st_size >= 0x5780000 && getenv ("PROBE_LIVE_NOCACHE") == 0;
    if (!bCached)
    {
        char Exe[PATH_MAX]; uint32_t nExe = sizeof Exe;
        if (_NSGetExecutablePath (Exe, &nExe) != 0) { fprintf (stderr, "PROBE LIVE: no executable path\n"); return; }
        char Work[512]; snprintf (Work, sizeof Work, "%s/okapia-stage-%d", getenv ("TMPDIR") ? getenv ("TMPDIR") : "/tmp", (int) getpid ());
        char Root[1024]; snprintf (Root, sizeof Root, "%s", CardPath ("/"));
        char *Argv[] = { Exe, (char *) "--headless", (char *) "--seconds", (char *) "60", (char *) "--work-dir", Work, Root, 0 };
        static char E[16][1400];
        snprintf (E[0], sizeof E[0], "PROBE_TRAMP=%s", RomHost);
        snprintf (E[1], sizeof E[1], "PROBE_TRAMP_DUMP=%s.part", Products);
        snprintf (E[2], sizeof E[2], "PROBE_OF_BOOTDEV=%s", Dev);
        snprintf (E[3], sizeof E[3], "PROBE_ROMPPC=%s", RomCard);
        snprintf (E[4], sizeof E[4], "PROBE_TRAMP_RAMSIZE=%u", (unsigned) RAMSize);
        const char *Fixed[] = { "PROBE_TRAMP_NKSTOP=1", "PROBE_TRAMP_SPARSE=1", "PROBE_OF_CUDA=1", "PROBE_OF_NVRAM=1", "PROBE_OF_RTC=1",
                                "PROBE_OF_PM11=1", "PROBE_OF_ADB=1", "PROBE_OF_SOUND=bw", "OKAPIA_MENU_ANSWERED=1", "PROBE_WATCHDOG=90" };
        char *Env[512]; unsigned n = 0;
        for (int i = 0; i < 5; i++) Env[n++] = E[i];
        for (unsigned i = 0; i < sizeof Fixed / sizeof Fixed[0]; i++) Env[n++] = (char *) Fixed[i];
        for (char **e = environ; *e != 0 && n < 510; e++)
        {
            static const char *Drop[] = { "PROBE_LIVE", "PROBE_GRAFT", "PROBE_TRAMP", "PROBE_OF_", "PROBE_ROMPPC", "OKAPIA_MENU", "PROBE_WATCHDOG", "PROBE_SHOT" };
            bool bDrop = false;
            for (unsigned k = 0; k < sizeof Drop / sizeof Drop[0]; k++) if (strncmp (*e, Drop[k], strlen (Drop[k])) == 0) bDrop = true;
            if (!bDrop) Env[n++] = *e;
        }
        Env[n] = 0;
        posix_spawn_file_actions_t Fa; posix_spawn_file_actions_init (&Fa);
        posix_spawn_file_actions_addopen (&Fa, 1, Log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        posix_spawn_file_actions_adddup2 (&Fa, 1, 2);
        pid_t Pid;
        fprintf (stderr, "PROBE LIVE: the Trampoline stage, in a child process (log %s)\n", Log);
        if (posix_spawn (&Pid, Exe, &Fa, 0, Argv, Env) != 0) { fprintf (stderr, "PROBE LIVE: spawn failed\n"); return; }
        int Status = 0; waitpid (Pid, &Status, 0);
        posix_spawn_file_actions_destroy (&Fa);
        char Part[1300]; snprintf (Part, sizeof Part, "%s.part", Products);
        if (!(WIFEXITED (Status) && WEXITSTATUS (Status) == 5) || rename (Part, Products) != 0)
        {
            fprintf (stderr, "PROBE LIVE: the Trampoline stage failed (status %d); see %s\n", Status, Log);
            return;
        }
    }
    setenv ("PROBE_GRAFT", Products, 1);
    fprintf (stderr, "PROBE LIVE: products %s (%s), %.2f s\n", Products, bCached ? "cached" : "made now", ProbeNow () - t0);
}
#endif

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

    // PROBE: the Trampoline stage runs with the RAM its parent has, whatever the card's file says (the boot menu
    // may have changed it in memory only): its products depend on it
    if (const char *pTrampRam = getenv ("PROBE_TRAMP_RAMSIZE"))
    {
        PrefsReplaceInt32 ("ramsize", (int32) strtoul (pTrampRam, 0, 0));
    }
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
#ifdef OKAPIA_HOSTED
    ProbeLiveGraft ();      // PROBE: the startup volume's own ROM file and the Trampoline's products, at each start
#endif
    const char *pROM = PrefsFindString ("romppc");
#ifdef OKAPIA_HOSTED
    if (const char *pLive = getenv ("PROBE_ROMPPC"))
    {
        pROM = pLive;       // PROBE: a copy on the card, NanoKernel 2 included
    }
#endif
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
#ifdef OKAPIA_HOSTED
    ProbeLiveStage ();      // PROBE: the Trampoline's products for a NanoKernel 2 ROM, made or cached
#endif

    // The processor the Macintosh is told it has, before InitAll: PatchROM,
    // the nanokernel's data, Gestalt and the Name Registry all read PVR. The
    // decoder does not, so a 750 still executes vector forms if code asks.
    const int nCpuPpc = (int) PrefsFindInt32 ("cpuppc");
    if (nCpuPpc == 750)
    {
        PVR = 0x00080000;           // upstream's 750 (BeOS/main_beos.cpp)
    }
    else
    {
        if (nCpuPpc != 7400)
        {
            CLogger::Get ()->Write (FROM, LogWarning, "cpuppc %d is neither 750 nor 7400: a 7400", nCpuPpc);
        }
        PVR = 0x000c0000;
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Processor: PowerPC %s (PVR %08X)",
                            nCpuPpc == 750 ? "750" : "7400", (unsigned) PVR);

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
