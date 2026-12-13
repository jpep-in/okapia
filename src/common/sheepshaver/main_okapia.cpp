/*
 * main_okapia.cpp — SheepShaver's Macintosh, placed in a Raspberry Pi's memory.
 *
 * The counterpart of src/common/main_okapia.cpp for the other engine, and of
 * SheepShaver/src/Unix/main_unix.cpp upstream. What it does not contain is as
 * deliberate as what it does: the interrupt and CPU plumbing lives with the CPU,
 * and arrives when there is one to plumb. Everything here is memory, the ROM,
 * and the handful of platform answers the core asks for on the way.
 *
 * The layout itself is in mac_layout.cpp, checked on a development machine.
 * This file allocates what that plan describes and says where it landed.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "okapia_rom.h"
#include "sysdeps.h"

#include <stdio.h>
#include <string.h>

// okapia_circle.h first, always: it is what defines ASSERT_STATIC, and every
// Circle header fails to parse without it (see that file).
#include "okapia_circle.h"
#include "okapia_card.h"
#include "hfs_volume_okapia.h"
#include "mac_ram_okapia.h"
#include "okapia_output.h"
#include "hal_circle.h"

// kpx_cpu/sheepshaver_glue.cpp
extern void exit_emul_ppc (void);
extern void XPRAMExit (void);
extern void DiskExit (void);
#include <circle/startup.h>

#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "rom_patches.h"
#include "thunks.h"
#include "xlowmem.h"
#include "mac_layout.h"
#if OKAPIA_PROFILE
#include "profile_circle.h"
#endif

#define FROM "okapia-ppc"

// Our constants and upstream's must be the same constants. They are repeated in
// mac_layout.h so that the arithmetic can be checked without a macemu tree; this
// is where the two are made to agree, at compile time and once.
static_assert (OKAPIA_ROM_SIZE == ROM_SIZE, "ROM size");
static_assert (OKAPIA_ROM_AREA_SIZE == ROM_AREA_SIZE, "ROM area size");
static_assert (OKAPIA_KERNEL_DATA_BASE == KERNEL_DATA_BASE, "kernel data base");

/*
 *  What the core reads
 */

uint32 RAMBase;
uint32 RAMSize;
uint8 *RAMBaseHost;
uint32 ROMBase;
uint8 *ROMBaseHost;
uint32 KernelDataAddr;
uint32 BootGlobsAddr;
uint32 DRCacheAddr;

// A 7400 with AltiVec, which is what main_unix.cpp assumes when it cannot ask
// the host, and what the ROM is happiest being told.
// The clock it is said to run at is a label (Gestalt, Apple System Profiler):
// the Mac's clocks follow TimebaseSpeed. 1 GHz, as the NanoKernel 2 route's
// cpu node says (open_firmware.cpp).
uint32 PVR = 0x000c0000;
int64  CPUClockSpeed = 1000000000;
int64  BusClockSpeed = 100000000;
int64  TimebaseSpeed =  25000000;

volatile uint32 InterruptFlags = 0;

// The offset that turns a guest address into a host one. A variable and not a
// constant, which is what patches/macemu/0001 is for.
uintptr VMBaseDiff;

// The two regions kept out of the block, because the ROM fixes their addresses
// 1.6 GB apart and covering that with one offset would mean reserving 1.6 GB to
// use 20 KB of it. vm.hpp routes accesses here instead; see the same patch.
uint8 gZeroPage[0x3000];
// NanoKernel 2: one bank for [0x68fb0000, 0x69400000), the v1 Kernel Data included (0x68ffe000).
// The kernel's reserved area ends at HTABORG 0x69000000 + the HTAB, which NanoKernel 2 sizes from PhysicalMemorySize:
// 2 MB up to 256 MB, 4 MB above (Mac RAM 256 MB + the area): [0x68fb2000, 0x69400000) for 256 MB under 2.27.
// Page-aligned for the guest space, which aliases it whole (guest-space.md): 64 KB, Circle's page.
alignas (65536) uint8 gKernelBank[0x450000];
// The guest space: VMBaseDiff is its base when there is one, and vm.hpp then
// answers VMBaseDiff + a on SheepShaver's route (vm_guest_space, set once the
// ROM says which route this is; docs/notes/research/guest-space.md)
static bool s_bGuestSpace;
bool vm_guest_space;
// The NanoKernel 2 route in the guest space (step 4): RAM, banks and ROM at
// their guest addresses, vm.hpp's holes with no access and the translator's
// fault path for them (vm_guest_faults)
bool vm_guest_faults;
uint32 nk2_version, nk2_ram_size, nk2_ram_base, nk2_rom_base;
// vm.hpp's direct window: the addresses whose byte is at vm_direct.diff + a on
// the route this start took, tested inline in every access before the routing
// (VmDirectWindow). Empty until the route is known: everything is routed.
vm_direct_window vm_direct;
// The machine Mac OS is told it runs on. Upstream tells every ROM it is a Power Macintosh 9500. A New World "Mac OS
// ROM" file on SheepShaver's route (NanoKernel 1: 8.5 to 9.0.4) is told what it was made for, an iMac (Gestalt 406,
// device tree iMac,1): an installer then lays the ROM file down, and the Sound Manager opens the iMac's singer. The
// Power Macintosh ROM file keeps the 9500; the NanoKernel 2 route has its own.
bool newworld_is_imac (void)
{
    return ROMType == ROMTYPE_NEWWORLD && nk2_version == 0;
}
// NanoKernel 2: the physical page behind the InfoRecord page 0x5fffe000. NK 2.2x from some version on keeps it in the IRP
// (KDP - 10 pages) and says so in EWA.PA_IRP (KDP - 0x20: 0x68ff4000 under 2.27); 2.21 leaves that word 0 and keeps the
// InfoRecord in the KDP page. Read at each use: the kernel writes it during its init.
uint32 nk2_inforecord_page (void)
{
    const uint8 *q = &gKernelBank[0x68ffdfe0 - 0x68fb0000];
    const uint32 irp = (uint32) q[0] << 24 | q[1] << 16 | q[2] << 8 | q[3];
    return irp - 0x68fb0000 < sizeof gKernelBank && (irp & 0xfff) == 0 ? irp : 0x68ffe000;
}

// And everything outside the block: the Macintosh's device space, which nothing
// here emulates, and the strays that a host with signals absorbs through
// "ignoresegv" — true by default in both emulators, so this is upstream's
// behaviour rather than a shortcut. Reads come back as whatever was last
// written there, which is what a register nobody drives would do.
//
// Counted, and reported, because absorbing quietly is the part that would be a
// shortcut. The bounds are the block's, set once it is allocated; before that
// gGuestSize is zero and every address is a stray, which is correct — there is
// nowhere for one to be. The first address reached is kept as well: a count
// says how often the Macintosh went astray, and only the first one says where.
uint32 gGuestLow, gGuestSize, gStrayCount, gStrayFirst;

// The first stray, at the access itself (vm.hpp, VM_FIRST_STRAY_HOOK): the flight
// recorder's ring, if one is recording, is frozen here, on the instructions up to
// this one, and written by the seam (cpu_ticks_okapia.cpp), which may write a
// file; a memory access may not.
extern bool ppc_flight_freeze (void);
bool g_bFlightFrozenAtStray;

void vm_first_stray (uint32 nAddress)
{
    (void) nAddress;            // gStrayFirst has it
    g_bFlightFrozenAtStray = ppc_flight_freeze ();
}
uint8  gStrayPage[0x1000];

// SheepShaver's 32-bit addressable scratch, whose statics upstream defines in
// its own main_*.cpp.
uint32  SheepMem::page_size;
uintptr SheepMem::zero_page = 0;
uintptr SheepMem::base = 0;
uintptr SheepMem::proc;
uintptr SheepMem::data;

static uint8 *s_pMacMemory;       // the one allocation, freed never
static size_t s_nMacMemorySize;
static TMacLayout s_Layout;

/*
 *  Claim the Mac address space
 *
 *  Before any driver initialises, for the same reason as the other engine:
 *  Circle serves blocks larger than its largest bucket by walking forward
 *  through free space, so a quarter-gigabyte request made after the USB or
 *  network stacks have allocated fails on a 1 GB board even though the memory
 *  is there.
 */

bool MacMemoryAllocate (uint32 nRAMSize)
{
    if (!MacLayoutPlan (nRAMSize, &s_Layout))
    {
        CLogger::Get ()->Write (FROM, LogError,
                                "%u MB of Mac RAM cannot be placed",
                                (unsigned) (nRAMSize / (1024 * 1024)));
        return false;
    }

    // The layout says what this engine needs; the claim asks for what *either*
    // engine needs, so the block is taken once for the image (mac_ram_okapia.h).
    // The surplus sits past nEnd, where nothing is mapped and nothing looks.
    s_nMacMemorySize = nRAMSize + OKAPIA_MAC_BLOCK_OVERHEAD;
    if (s_nMacMemorySize < s_Layout.nHostBytes)
    {
        CLogger::Get ()->Write (FROM, LogError,
                                "The shared overhead is %u KB and this layout wants %u KB",
                                (unsigned) (OKAPIA_MAC_BLOCK_OVERHEAD / 1024),
                                (unsigned) ((s_Layout.nHostBytes - nRAMSize) / 1024));
        return false;
    }

    s_pMacMemory = (uint8 *) MacRamClaim (s_nMacMemorySize);
    if (s_pMacMemory == 0)
    {
        return false;
    }

    // One offset, and everything else follows from it — including the bounds,
    // which must be set in the same breath. Mac2HostAddr() consults them, so
    // between VMBaseDiff and these every guest address is outside the block and
    // translates to the stray page. Setting them a few lines later put
    // ROMBaseHost inside a 4 KB array and DecodeROM wrote 4 MB into it.
    VMBaseDiff = MacLayoutBaseDiff (&s_Layout, s_pMacMemory);
    gGuestLow  = s_Layout.nRAMBase;
    gGuestSize = s_Layout.nEnd - s_Layout.nRAMBase;

    // The guest space, where the board has one: the block, the kernel bank and the
    // bank's page that the InfoRecord pages 0x5fffe000 and 0x5ffff000 name on this
    // route, each at its guest address; the zero page is G's own first page. The
    // block's alias runs to the end of its last page, inside the claim's arena.
    vm_direct.size = 0;
    vm_guest_space = false;
    s_bGuestSpace = false;
    if (unsigned char *pSpace = MacGuestSpaceReserve ())
    {
        const size_t nBlock = (s_nMacMemorySize + 0xffff) & ~(size_t) 0xffff;
        if (MacGuestSpaceAlias (pSpace, gGuestLow, s_pMacMemory, nBlock)
            && MacGuestSpaceAlias (pSpace, 0x68fb0000, gKernelBank, sizeof gKernelBank)
            && MacGuestSpaceAlias (pSpace, 0x5fff0000, &gKernelBank[0x68ff0000 - 0x68fb0000], 0x10000))
        {
            VMBaseDiff = (uintptr) pSpace;
            s_bGuestSpace = true;
            CLogger::Get ()->Write (FROM, LogNotice, "Guest space at %p: the block, the kernel bank and its InfoRecord alias",
                                    pSpace);
        }
        else
        {
            CLogger::Get ()->Write (FROM, LogWarning, "Guest space refused: the windows instead");
        }
    }

    RAMBase     = s_Layout.nRAMBase;
    RAMSize     = s_Layout.nRAMSize;
    RAMBaseHost = Mac2HostAddr (RAMBase);
    ROMBase     = s_Layout.nROMBase;
    ROMBaseHost = Mac2HostAddr (ROMBase);

    // Fixed by the ROM, reached through gKernelData, and still announced to the
    // core by its guest address: the ROM boot structure is patched with it
    // (rom_patches.cpp:751).
    KernelDataAddr = KERNEL_DATA_BASE;

    // Low Memory is banked too, and starts cleared. The Mac writes its own
    // globals there; what it never wrote it must not read as leftovers.
    memset (gZeroPage, 0, sizeof gZeroPage);
    memset (gKernelBank, 0, sizeof gKernelBank);
    memset (gStrayPage, 0, sizeof gStrayPage);

    CLogger::Get ()->Write (FROM, LogNotice,
                            "Mac memory: %u MB at %p, guest 0x%08X, ROM guest 0x%08X, "
                            "offset 0x%lX",
                            (unsigned) (RAMSize / (1024 * 1024)), s_pMacMemory,
                            (unsigned) RAMBase, (unsigned) ROMBase,
                            (unsigned long) VMBaseDiff);
    return true;
}

/*
 *  SheepShaver's own scratch, inside the block rather than beside it
 *
 *  Upstream asks the host for another fixed address here. The plan already put
 *  the room aside, so this is arithmetic: the area, and a read-only page of
 *  zeros in the middle of it that also catches the two halves growing into each
 *  other (thunks.h).
 */

bool SheepMem::Init (void)
{
    page_size = 0x1000;

    base = s_Layout.nSheepBase;
    proc = base;
    data = base + size;

    zero_page = proc + (size / 2);
    Mac_memset (zero_page, 0, page_size);
    return true;
}

void SheepMem::Exit (void)
{
    // Nothing to give back: the block is claimed for the life of the board.
}

// Where the Macintosh's screen lives, for video_okapia.cpp. A Mac address,
// because screen_base is one; zero before the block is allocated.
uint32 MacFrameBufferGuest (void)
{
    return s_pMacMemory != 0 ? s_Layout.nFrameBase : 0;
}

uintptr SignalStackBase (void)
{
    return s_Layout.nSigStack + OKAPIA_SIG_STACK_SIZE;
}

/*
 *  Load the ROM
 *
 *  DecodeROM() takes both shapes SheepShaver accepts — a plain 4 MB image and a
 *  <CHRP-BOOT> file, which it decompresses — so a "Mac OS ROM" taken from a
 *  System Folder is used as it stands (rom_patches.cpp:148-199).
 *  scripts/check-rom.py judges the same file by the same rules before a card is
 *  ever booted, and says which of the six nanokernels it carries.
 */

#if defined (PPC_ENABLE_JIT_ARM64) && defined (__aarch64__)
extern uintptr jit_guest_fault (uintptr nPC);
static uintptr_t GuestSpaceFault (uintptr_t nPC)
{
    return jit_guest_fault (nPC);
}
#endif

// vm.hpp's direct window for the route this start took: the largest run of
// addresses that vm_do_get_real_address_routed maps by one offset, so that the
// inline test gives the same byte the routing would. Each case is that
// function's first rule that applies, read in its order:
//  - the guest space: every address at VMBaseDiff + a;
//  - NanoKernel 2 in the guest space: VMBaseDiff + a below its holes, the
//    lowest of which is the InfoRecord pages at 0x5fff0000;
//  - NanoKernel 2 with its windows: Mac RAM, logical 0 to nk2_ram_size;
//  - SheepShaver's route with its windows: the block, from the first address
//    no bank precedes (above the zero page and nk2_ram_size, both below it on
//    this route) to the InfoRecord pages, which the graft at 0x64000000 and
//    the kernel bank at 0x68fb0000 follow.
// The routing out of line on every load and store, as it was, held the
// interpreter at 0.6 of upstream's speed on 8.6 (docs/topics/engine-powerpc.md).
static void VmDirectWindow (void)
{
    vm_direct.size = 0;
    vm_direct.diff = VMBaseDiff;
    if (vm_guest_space)
    {
        vm_direct.low  = 0;
        vm_direct.size = 0xffffffff;
    }
    else if (vm_guest_faults)
    {
        vm_direct.low  = 0;
        vm_direct.size = 0x5fff0000;
    }
    else if (nk2_version != 0)
    {
        vm_direct.low  = 0;
        vm_direct.size = nk2_ram_size;
        vm_direct.diff = VMBaseDiff + nk2_ram_base;
    }
    else
    {
        uint32 nLow = gGuestLow, nEnd = gGuestLow + gGuestSize;
        if (nLow < 0x3000) nLow = 0x3000;
        if (nLow < nk2_ram_size) nLow = nk2_ram_size;
        if (nEnd > 0x5fff0000 || nEnd < gGuestLow) nEnd = 0x5fff0000;
        if (nEnd > nLow)
        {
            vm_direct.low  = nLow;
            vm_direct.size = nEnd - nLow;
        }
    }
}

// The NanoKernel 2 route in the guest space, once the ROM chose it: the RAM at
// logical 0 and the ROM at its two BAT addresses, aliased from the block, and the
// holes vm.hpp lists, where a load or store faults to the translator's stub. The
// block and the kernel bank stay as aliased; the InfoRecord page's alias becomes a
// hole. False, the windows and vm.hpp's routing as before, if any of it fails:
// none of it changes what those read.
static bool GuestSpaceForNanoKernel2 (void)
{
#if defined (PPC_ENABLE_JIT_ARM64) && defined (__aarch64__)
    unsigned char *pSpace = (unsigned char *) VMBaseDiff;
    const uintptr nBlockDiff = MacLayoutBaseDiff (&s_Layout, s_pMacMemory);   // the block's own host address of a guest one
    uint8 *pRAM = (uint8 *) (nBlockDiff + nk2_ram_base);
    uint8 *pROM = (uint8 *) (nBlockDiff + nk2_rom_base);
    bool bOK = MacGuestSpaceOnFault (GuestSpaceFault)
               && MacGuestSpaceAlias (pSpace, 0, pRAM, nk2_ram_size)
               && MacGuestSpaceAlias (pSpace, 0xffc00000, pROM, 0x400000)
               && MacGuestSpaceAlias (pSpace, 0x68000000, pROM + 0x300000, 0x100000);
    for (unsigned k = 0; bOK && k < sizeof vm_guest_holes / sizeof vm_guest_holes[0]; k++)
    {
        bOK = MacGuestSpaceHole (pSpace, vm_guest_holes[k][0], vm_guest_holes[k][1]);
    }
    if (bOK)
    {
        CLogger::Get ()->Write (FROM, LogNotice, "Guest space: NanoKernel 2's RAM and ROM aliased, its devices, graft and InfoRecord by fault");
        return true;
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Guest space: NanoKernel 2 keeps its windows");
#endif
    return false;
}

bool MacROMLoad (const char *pFileName)
{
    FILE *pFile = fopen (CardPath (pFileName), "rb");
    if (pFile == 0)
    {
        CLogger::Get ()->Write (FROM, LogError, "ROM not found: %s", pFileName);
        return false;
    }
    setvbuf (pFile, 0, _IONBF, 0);      // one read, not one per KB (okapia_rom.cpp, RomIdentify)

    // Upstream reads at most ROM_SIZE, which covers a compressed file whole and
    // a plain image exactly.
    uint8 *pTemp = new uint8[ROM_SIZE];
    if (pTemp == 0)
    {
        fclose (pFile);
        return false;
    }
    const size_t nRead = fread (pTemp, 1, ROM_SIZE, pFile);
    fclose (pFile);

    const bool bOK = DecodeROM (pTemp, (uint32) nRead);
    delete[] pTemp;

    if (!bOK)
    {
        CLogger::Get ()->Write (FROM, LogError,
                                "%s: %u bytes, and neither a 4 MB image nor a "
                                "<CHRP-BOOT> file", pFileName, (unsigned) nRead);
        return false;
    }

    CLogger::Get ()->Write (FROM, LogNotice, "ROM: %s, %u bytes read, decoded to 4 MB",
                            pFileName, (unsigned) nRead);

    // A NanoKernel 2 (a branch at KernelCodeOffset, version 2.xx after it) gets the Trampoline-like entry,
    // which needs Mac OS RAM at logical = physical 0 before anything writes low memory (InitAll does).
    {
        unsigned long nKernel = 0;
        const unsigned nVersion = RomNanoKernel2 (ROMBaseHost, ROM_SIZE, &nKernel);
        if (nVersion != 0)
        {
            fprintf (stderr, "NK2 NanoKernel %x.%02x at ROM+0x%x: Trampoline-like entry, RAM %u MB at logical 0\n",
                     nVersion >> 8, nVersion & 0xff, (unsigned) nKernel, (unsigned) (RAMSize >> 20));
            // Mac RAM is Bank0 at logical = physical 0 and must stay below the port's block (guest 0x10000000), and
            // the kernel's area (HTAB 4 MB at most) must fit gKernelBank: up to 256 MB, what the boot menu offers.
            if (RAMSize > 0x10000000)
            {
                fprintf (stderr, "NK2 route: 256 MB of Mac RAM at most (ramsize %u MB)\n",
                         (unsigned) (RAMSize >> 20));
                return false;
            }
            nk2_version = nVersion;
            nk2_ram_base = RAMBase;
            nk2_rom_base = ROMBase;
            nk2_ram_size = RAMSize;
            RAMBase = 0;    // the Mac sees its RAM at logical 0 (RAMBaseHost unchanged)
            memset (RAMBaseHost, 0, 0x3000);
        }
    }
    // SheepShaver's route, and the NanoKernel 2 route with its holes (guest-space.md,
    // steps 2 and 4). Before InitAll, the first to write Low Memory, so that it is
    // written where it is read.
    vm_guest_faults = s_bGuestSpace && nk2_version != 0 && GuestSpaceForNanoKernel2 ();
    vm_guest_space = s_bGuestSpace && nk2_version == 0;
    VmDirectWindow ();
    if (vm_guest_space)
    {
        memset ((void *) VMBaseDiff, 0, 0x10000);
    }
    return true;
}

/*
 *  The startup volume's own ROM
 *
 *  A New World Macintosh has no Mac OS in its boot ROM: Open Firmware loads the
 *  "Mac OS ROM" file from the blessed System Folder, so a System and its ROM
 *  always match. Taking that file when the card names no PowerPC ROM gives the
 *  same: a volume installed on a New World Mac starts with nothing supplied.
 *
 *  The fallback: VolumeRomLoad (kernel_ppc.cpp) takes the file first, through
 *  a copy in /trampoline-cache, and this runs only when that copy could not be
 *  made. Here, only files with NanoKernel 1 (1.1 to 1.6, Mac OS 8.1 on the iMac
 *  to 9.0.4), which SheepShaver has started since its first public sources
 *  (rom_patches.cpp, ROMTYPE_NEWWORLD): from 1.7.1 the kernel is version 2,
 *  which needs the Trampoline's products, keyed by that copy. Such a file is
 *  named and left alone, and the caller falls back.
 *
 *  Read and decoded in memory: nothing is written to the card.
 */
bool MacROMLoadFromVolume (const char *pVolume)
{
    uint8 *pTemp = new uint8[ROM_SIZE];
    if (pTemp == 0)
    {
        return false;
    }

    char Name[32];
    const unsigned long nRead = HfsReadRomFile (pVolume, pTemp, ROM_SIZE, Name, sizeof Name);
    if (nRead == 0)
    {
        delete[] pTemp;
        CLogger::Get ()->Write (FROM, LogNotice, "%s has no \"Mac OS ROM\" in its System Folder", pVolume);
        return false;
    }

    const bool bOK = DecodeROM (pTemp, (uint32) nRead);
    delete[] pTemp;
    if (!bOK)
    {
        CLogger::Get ()->Write (FROM, LogError, "%s: \"%s\", %lu bytes, is not a <CHRP-BOOT> file",
                                pVolume, Name, nRead);
        return false;
    }

    const unsigned nKernel2 = RomNanoKernel2 (ROMBaseHost, ROM_SIZE, 0);
    if (nKernel2 != 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning,
                                "%s: \"%s\" carries NanoKernel 2.%02x, which needs the Trampoline's products, and "
                                "they need a copy of it in /trampoline-cache", pVolume, Name, nKernel2 & 0xff);
        return false;
    }

    CLogger::Get ()->Write (FROM, LogNotice, "ROM: \"%s\" from %s, %lu bytes, decoded to 4 MB",
                            Name, pVolume, nRead);
    return true;
}

/*
 *  Interrupts
 *
 *  TriggerInterrupt() is not here: the CPU glue owns it, because raising an
 *  interrupt means poking the emulated processor. These four are the flags it
 *  reads, and the nesting count the ROM keeps in its own low memory.
 *
 *  A spin lock rather than the atomics upstream uses: the flags are set from
 *  the tick handler, which runs at IRQ level, and read from the 68k thread.
 */

static CSpinLock s_IntFlagsLock;

void SetInterruptFlag (uint32 nFlag)
{
    s_IntFlagsLock.Acquire ();
    InterruptFlags |= nFlag;
    s_IntFlagsLock.Release ();
}

void ClearInterruptFlag (uint32 nFlag)
{
    s_IntFlagsLock.Acquire ();
    InterruptFlags &= ~nFlag;
    s_IntFlagsLock.Release ();
}

// The nesting count lives in the Mac's own low memory, where the nanokernel
// reads it (xlowmem.h). Signed on purpose: the ROM takes it below zero.
void DisableInterrupt (void)
{
    WriteMacInt32 (XLM_IRQ_NEST, int32 (ReadMacInt32 (XLM_IRQ_NEST)) + 1);
}

void EnableInterrupt (void)
{
    WriteMacInt32 (XLM_IRQ_NEST, int32 (ReadMacInt32 (XLM_IRQ_NEST)) - 1);
}

/*
 *  What the core says, and where it goes
 */

void ErrorAlert (const char *text)
{
    CLogger::Get ()->Write (FROM, LogError, "%s", text);
}

void WarningAlert (const char *text)
{
    CLogger::Get ()->Write (FROM, LogWarning, "%s", text);
}

bool ChoiceAlert (const char *text, const char *pos, const char *neg)
{
    // Nobody to ask, and the core only uses this to offer a way round a failure.
    // Taking the negative answer means a refusal stays a refusal.
    CLogger::Get ()->Write (FROM, LogWarning, "%s — answering \"%s\"", text, neg);
    return false;
}

/*
 *  Stopping
 *
 *  Upstream unwinds an emulator thread here. There is no thread and no shell to
 *  return to: the board has one job. So the Macintosh stopping stops the
 *  machine, and the log says why — which is the whole of what a person watching
 *  a serial port needs. Phase 22 will make this go round again instead.
 */

// Set by ether_reset() when the Macintosh resets itself a second time — see
// platform_bits_okapia.cpp. It turns the stop below into a board reset, which
// is the only way back to the firmware's window on this engine. Not static, on
// purpose: it is read from the other file, and a name beginning with s_ would
// have said the opposite.
bool g_bMacRestartWanted;
// Whether the firmware's window has already answered that restart (ether_reset
// runs it before setting the flag above). A restart that never went through it
// (the NanoKernel 2 route's Cuda restart) asks the next start to show it.
bool g_bMacRestartAnswered;

void QuitEmulator (void)
{
    CLogger::Get ()->Write (FROM, LogNotice, "The Macintosh asked to stop");

    // Not halt() straight away: ExitAll() is the only thing that closes the disk
    // image, and closing it is what flushes the last of it to the card.
    // Skipping it left, on a Shut Down — the one path where the Macintosh did
    // everything right — exactly what pulling the plug leaves.
    //
    // The order is upstream's (Quit(), main_unix.cpp:1220) and the order is the
    // whole of it. Leaving exit_emul_ppc() out, to avoid freeing an interpreter
    // we are standing inside, hung the shutdown instead: the drivers close
    // through the Macintosh, and the Macintosh is that interpreter. Upstream
    // reaches here from the same place — PowerOff() is patched to EMUL_RETURN
    // (rom_patches.cpp:2251), which lands in QuitEmulator() — so its order is
    // the tested one and there is no reason to invent another.
    extern void TickStop (void);
    TickStop ();
    // The flight recorder's ring, if one is recording, before the CPU goes
    extern bool ppc_flight_dump (void);
    ppc_flight_dump ();
    exit_emul_ppc ();

    // Two calls, and not ExitAll(). ExitAll() hangs here, measured: it closes
    // thirteen drivers and several of them go through the Macintosh, which is
    // the interpreter exit_emul_ppc() has just taken down. Upstream survives
    // the same order because it exits the process next and nothing has to work
    // afterwards; here the board has to reach halt() or reboot().
    //
    // These two are the ones data safety is about — the PRAM as the Mac left
    // it, and the disk image closed, which is what flushes the last of it to
    // the card — and they are proven to complete from this context. The rest is
    // tidying for a program that is about to stop existing.
    XPRAMExit ();
    DiskExit ();

    // Leave a black screen rather than the Macintosh's last frame. The board is
    // about to reset, and between the reset and Circle claiming the display
    // again the GPU keeps scanning out this buffer — but the new frame buffer
    // is not the old one's size, so the same bytes are read back with another
    // pitch and another depth. What that shows is the last desktop, magnified
    // and in the wrong colours, for about a second. Nothing is wrong with it
    // and it looks exactly like something is.
    CBcmFrameBuffer *pOutput = FwOutputClaim ();
    if (pOutput != 0)
    {
        memset ((void *) (uintptr) pOutput->GetBuffer (), 0,
                (size_t) pOutput->GetPitch () * pOutput->GetHeight ());
    }

    if (g_bMacRestartWanted)
    {
        CLogger::Get ()->Write (FROM, LogNotice,
                                "Restarted from Mac OS: disk closed, resetting the board");
        BoardLogFlush ();
#if OKAPIA_PROFILE
        ProfileDump ("restart");        // this engine resets the board itself, not okapia_boot.cpp
#endif
#ifdef OKAPIA_HOSTED
        if (!g_bMacRestartAnswered)
        {
            setenv ("OKAPIA_REBOOT_TO_MENU", "1", 1);   // main_desktop.cpp's reboot(): the window first
        }
#endif
        reboot ();
    }

    CLogger::Get ()->Write (FROM, LogNotice, "Shut down cleanly, disk closed");
    BoardPowerOff ();
    halt ();
}

/*
 *  Mutexes
 *
 *  Circle's scheduler is cooperative and the emulator runs on one core, so a
 *  lock is a counter that must never be contended. Being told when it is beats
 *  a lock that quietly does nothing.
 */

struct B2_mutex
{
    int nHeld;
};

B2_mutex *B2_create_mutex (void)
{
    B2_mutex *pMutex = new B2_mutex;
    if (pMutex != 0)
    {
        pMutex->nHeld = 0;
    }
    return pMutex;
}

void B2_lock_mutex (B2_mutex *pMutex)
{
    if (pMutex != 0 && pMutex->nHeld++ != 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "Mutex taken twice");
    }
}

void B2_unlock_mutex (B2_mutex *pMutex)
{
    if (pMutex != 0)
    {
        pMutex->nHeld--;
    }
}

void B2_delete_mutex (B2_mutex *pMutex)
{
    delete pMutex;
}
