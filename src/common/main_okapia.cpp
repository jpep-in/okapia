/*
 * main_okapia.cpp — Okapia platform layer: memory, ROM, interrupts, mutexes.
 *
 * Not a main(): the Circle kernel owns that. This provides the services the
 * Basilisk II core expects from its platform, and owns the Mac address space.
 *
 * Derived from BasiliskII/src/Unix/main_unix.cpp (Christian Bauer et al.),
 * reduced to what a bare-metal target needs. Changes from that file:
 *   - the Mac RAM block is claimed before any driver exists, not by mmap
 *   - mutexes map to Circle spinlocks; there are no pthreads here
 *   - alerts go to the serial log; there is no user to show a dialog to
 *   - no signal handling, no VOSF, no JIT
 *   - a 24-bit start ("addressing24", System 6): 8 MB of RAM, the ROM at $800000,
 *     the block laid out again at every start (MacMemoryLayout)
 *
 * Copyright (C) 1997-2008 Christian Bauer et al.
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"

#include "okapia_circle.h"
#include "okapia_card.h"
#include "mac_ram_okapia.h"
#include <stdio.h>
#include <string.h>

#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "rom_patches.h"
#include "xpram.h"
#include "timer.h"
#include "video.h"
#include "emul_op.h"

#define FROM "okapia"

/*
 *  Mac address space
 *
 *  Basilisk wants one contiguous block holding RAM, then the ROM, then a small
 *  scratch area (main_unix.cpp:731). Under DIRECT_ADDRESSING a Mac address is a
 *  host address minus MEMBaseDiff, so the block's base defines the whole map.
 */

const uint32 ROM_MAX_SIZE     = 1024 * 1024;
const uint32 SCRATCH_MEM_SIZE = 64 * 1024;

/*
 * A 24-bit Mac (addressing24, built with DIRECT_ADDRESSING_24BIT) sees 16 MB:
 * RAM from 0, 8 MB at most; the ROM's window at $800000; slot windows from
 * $900000 to $EFFFFF, where the frame buffer takes slot E's (video_okapia.cpp);
 * I/O from $F00000. The core ignores the high byte, so every guest address
 * lands in those 16 MB of the block, which are zeroed: an empty slot reads 0.
 */
const uint32 MAC24_RAM_MAX  = 0x00800000;
const uint32 MAC24_ROM_BASE = 0x00800000;
const uint32 MAC24_SPACE    = 0x01000000;

/*
 * The compacts' map (the SE ROM): RAM from 0, 4 MB at most, the ROM at
 * $400000; the screen is in the RAM (video_okapia.cpp). In 32-bit mode the Mac
 * II ROM's Slot Manager reads card ROMs at $FsFFFFFF, under a mask that keeps
 * the slot nibble ($0FFFFFFF, patches/macemu/0039): the block spans 256 MB.
 */
const uint32 COMPACT_RAM_MAX  = 0x00400000;
const uint32 COMPACT_ROM_BASE = 0x00400000;
const uint32 MACII_SPACE      = 0x10000000;

/*
 * RAMBaseHost, RAMSize, ROMBaseHost, ROMSize, RAMBaseMac, ROMBaseMac and
 * MEMBaseDiff all belong to uae_cpu_2021/basilisk_glue.cpp — defining them here
 * too is a duplicate-symbol error at link time. We only fill them in.
 */
uint8 *ScratchMem;               // Scratch memory for Mac ROM writes

// Emulator state the core reads directly
int  CPUType;
bool CPUIs68060;
int  FPUType;
bool TwentyFourBitAddressing;
uint32 InterruptFlags;

static uint8 *s_pMacMemory;      // the one allocation, freed never
static size_t s_nMacMemorySize;
static uint32 s_nRAMSizeWanted;  // "ramsize", which a 24-bit start caps
static CSpinLock s_IntFlagsLock;

/*
 *  Claim the Mac address space.
 *
 *  Must run before any driver initialises. Circle serves blocks larger than its
 *  largest bucket by walking forward through free space, so a 257 MB request
 *  made after the USB or network stacks have allocated will fail on a 1 GB board
 *  even though the memory exists.
 *
 *  The claim is made once; the layout inside it, once per start
 *  (MacMemoryLayout), because the System on the startup volume decides the
 *  addressing mode and a System 6 start and a System 7 restart share the block.
 */

#if DIRECT_ADDRESSING_GUARD
/*
 *  Guest addresses outside the block (patches/macemu/0007, OKAPIA_TRACE only)
 *
 *  Called from the interpreter's translation step, so it may not block, may not
 *  allocate and may not log: a runaway would fill the serial port faster than
 *  the port can empty it, and the first address is the one that matters anyway.
 *  It counts, remembers the first, and lets the access proceed — the fault that
 *  follows is then attributable.
 */

uae_u32 direct_addressing_limit;

static uae_u32 s_nFirstStray;
static unsigned s_nStrayCount;

// The Mac's own frame buffer lives on the heap past the block, so the first
// stray is nearly always a pixel. Anything far beyond it — the I/O space of the
// machine being emulated, most of all — is counted apart, because that is the
// access that lands on the Pi's memory or on its peripherals.
static const uae_u32 FAR_BEYOND = 0x40000000;
static uae_u32 s_nFirstFar;
static uae_u32 s_nLastFar;
static unsigned s_nFarCount;

void direct_addressing_fault (uaecptr addr)
{
    if (s_nStrayCount++ == 0)
    {
        s_nFirstStray = addr;
    }
    if (addr >= FAR_BEYOND)
    {
        if (s_nFarCount++ == 0)
        {
            s_nFirstFar = addr;
        }
        s_nLastFar = addr;
    }
}

void GuestBoundsReport (void)
{
    static unsigned s_nReported;
    if (s_nStrayCount != s_nReported)
    {
        s_nReported = s_nStrayCount;
        CLogger::Get ()->Write (FROM, LogWarning,
                                "guest address out of the block: %u so far, "
                                "first at %08lx (limit %08lx)",
                                s_nStrayCount,
                                (unsigned long) s_nFirstStray,
                                (unsigned long) direct_addressing_limit);
    }
    static unsigned s_nFarReported;
    if (s_nFarCount != s_nFarReported)
    {
        s_nFarReported = s_nFarCount;
        CLogger::Get ()->Write (FROM, LogWarning,
                                "guest address far beyond the block: %u so far, "
                                "first at %08lx, last at %08lx",
                                s_nFarCount, (unsigned long) s_nFirstFar,
                                (unsigned long) s_nLastFar);
    }
}
#endif

void MacMemoryLayout (bool b24Bit, bool bCompact);

bool MacMemoryAllocate (uint32 nRAMSize)
{
    s_nRAMSizeWanted = nRAMSize;
    // Claimed at the size the *other* engine would need as well, so whichever
    // Macintosh runs first the block is taken once: the image carries both and
    // a second quarter-gigabyte is not there to be had (mac_ram_okapia.h).
    s_nMacMemorySize = nRAMSize + OKAPIA_MAC_BLOCK_OVERHEAD;
#if DIRECT_ADDRESSING_24BIT
    // A 24-bit start addresses 16 MB of the block whatever "ramsize" says, and
    // the Mac II ROM 256 MB (above).
    if (s_nMacMemorySize < MACII_SPACE)
    {
        s_nMacMemorySize = MACII_SPACE;
    }
#endif

    s_pMacMemory = (uint8 *) MacRamClaim (s_nMacMemorySize);
    if (s_pMacMemory == 0)
    {
        return false;
    }

    RAMBaseHost = s_pMacMemory;
#if DIRECT_ADDRESSING_GUARD
    // Everything the Macintosh may legitimately touch is inside this block, so
    // its size is the whole of the rule. Set here rather than in a trace file
    // of its own because this is where the number is known, and because an
    // address is only unguarded until this line runs — which is before the
    // processor exists.
    direct_addressing_limit = s_nMacMemorySize;
#endif

#if DIRECT_ADDRESSING
    // Mac address = host address - MEMBaseDiff, and Mac RAM starts at zero.
    MEMBaseDiff = (uintptr) RAMBaseHost;
    RAMBaseMac = 0;
#else
    #error "Okapia builds with DIRECT_ADDRESSING"
#endif

    CLogger::Get ()->Write (FROM, LogNotice, "Mac memory: %u MB at %p, Mac base diff 0x%lX",
                            (unsigned) (s_nMacMemorySize / (1024 * 1024)),
                            RAMBaseHost, (unsigned long) MEMBaseDiff);

    // Nothing reads the layout before the first start sets it, but a block
    // with no ROM base is a trap for the first thing that does.
    MacMemoryLayout (false, false);
    return true;
}

/*
 *  Lay the block out for one start, before the ROM is loaded into it.
 *
 *  32-bit: RAM at "ramsize", then the ROM, then the scratch area. 24-bit: the
 *  16 MB a 24-bit Mac addresses (see MAC24_SPACE above), zeroed outside the RAM
 *  and the ROM: a 32-bit start before it may have left anything there, and a
 *  24-bit Mac reads an empty slot window as nothing. Compact: the same 16 MB
 *  with the compacts' RAM and ROM (COMPACT_ROM_BASE). The 32-bit layout needs no
 *  clearing: a Mac does not expect its RAM empty, and the ROM is reloaded.
 */
void MacMemoryLayout (bool b24Bit, bool bCompact)
{
#if !DIRECT_ADDRESSING_24BIT
    if (b24Bit || bCompact)
    {
        CLogger::Get ()->Write (FROM, LogWarning,
                                "24-bit addressing asked for, but this build leaves it out "
                                "(OKAPIA_ADDR24=0): starting in 32-bit mode");
        b24Bit = bCompact = false;
    }
#endif

    RAMSize = s_nRAMSizeWanted;
    const uint32 nRAMMax = bCompact ? COMPACT_RAM_MAX : b24Bit ? MAC24_RAM_MAX : RAMSize;
    if (RAMSize > nRAMMax)
    {
        RAMSize = nRAMMax;
    }
    ROMBaseHost = RAMBaseHost + (bCompact ? COMPACT_ROM_BASE : b24Bit ? MAC24_ROM_BASE : RAMSize);
    if (b24Bit || bCompact)
    {
        memset (RAMBaseHost + RAMSize, 0, (size_t) (ROMBaseHost - RAMBaseHost) - RAMSize);
        memset (ROMBaseHost, 0, MAC24_SPACE - (size_t) (ROMBaseHost - RAMBaseHost));
    }
    ScratchMem = ROMBaseHost + ROM_MAX_SIZE + SCRATCH_MEM_SIZE / 2;
    ROMBaseMac = Host2MacAddr (ROMBaseHost);
}

/*
 *  The layout a ROM file wants, from its version word (offset 8), read before
 *  the ROM is loaded since the layout says where: the SE's ($0276) the compacts',
 *  the Mac II's ($0178) the 24-bit one, the others what "addressing24" says.
 */
void MacMemoryLayoutFor (const char *pFileName, bool b24Bit)
{
    unsigned nVersion = 0;
    FILE *pFile = fopen (CardPath (pFileName), "rb");
    if (pFile != 0)
    {
        uint8 Word[2];
        if (fseek (pFile, 8, SEEK_SET) == 0 && fread (Word, 1, 2, pFile) == 2)
        {
            nVersion = (unsigned) Word[0] << 8 | Word[1];
        }
        fclose (pFile);
    }
    MacMemoryLayout (b24Bit || nVersion == 0x0178, nVersion == 0x0276);
}

/*
 *  Load and validate the ROM.
 *
 *  CheckROM() takes a 32-bit clean image, or with the 24-bit mask the SE's and
 *  the Mac II's (patches/macemu/0039, 0041); refusing early with a clear reason
 *  beats failing somewhere inside the 68k boot.
 */

bool MacROMLoad (const char *pFileName)
{
    FILE *pFile = fopen (CardPath (pFileName), "rb");
    if (pFile == 0)
    {
        CLogger::Get ()->Write (FROM, LogError, "ROM not found: %s", pFileName);
        return false;
    }
    setvbuf (pFile, 0, _IONBF, 0);      // one read, not one per KB (okapia_rom.cpp, RomIdentify)

    fseek (pFile, 0, SEEK_END);
    long nSize = ftell (pFile);
    fseek (pFile, 0, SEEK_SET);

    // 256 KB: the SE's and the Mac II's
    if (nSize != 256 * 1024 && nSize != 512 * 1024 && nSize != 1024 * 1024)
    {
        CLogger::Get ()->Write (FROM, LogError,
                                "ROM is %ld bytes; expected 256 KB, 512 KB or 1 MB", nSize);
        fclose (pFile);
        return false;
    }

    ROMSize = (uint32) nSize;
    if (fread (ROMBaseHost, 1, ROMSize, pFile) != ROMSize)
    {
        CLogger::Get ()->Write (FROM, LogError, "Cannot read %s", pFileName);
        fclose (pFile);
        return false;
    }
    fclose (pFile);

    if (!CheckROM ())
    {
        CLogger::Get ()->Write (FROM, LogError,
                                "ROM version word 0x%04X: this build starts a 32-bit clean ROM, "
                                "or with 24-bit addressing the SE's and the Mac II's",
                                (unsigned) ((ROMBaseHost[8] << 8) | ROMBaseHost[9]));
        return false;
    }

    CLogger::Get ()->Write (FROM, LogNotice, "ROM: %s, %u KB, %s",
                            pFileName, (unsigned) (ROMSize / 1024),
                            ROMVersion == ROM_VERSION_CLASSIC ? "the SE's ($0276)"
                            : ROMVersion == ROM_VERSION_II    ? "the Mac II's ($0178)"
                                                              : "32-bit clean");
    return true;
}

/*
 *  Interrupt flags
 *
 *  Read by the 68k loop on one core and written from timer and device handlers
 *  on core 0, so the update needs a lock rather than EnterCritical.
 */

void SetInterruptFlag (uint32 flag)
{
    s_IntFlagsLock.Acquire ();
    InterruptFlags |= flag;
    s_IntFlagsLock.Release ();
}

void ClearInterruptFlag (uint32 flag)
{
    s_IntFlagsLock.Acquire ();
    InterruptFlags &= ~flag;
    s_IntFlagsLock.Release ();
}

#ifdef OKAPIA_JIT
// uae_cpu_2026 reads and clears the pending interrupts in one step when its
// deferred model is on (jit_circle.cpp turns it off, as its own platform does).
uint32 ConsumeInterruptFlags (void)
{
    s_IntFlagsLock.Acquire ();
    const uint32 flags = InterruptFlags;
    InterruptFlags = 0;
    s_IntFlagsLock.Release ();
    return flags;
}
#endif

/*
 *  Mutexes. Circle's scheduler is cooperative, so a spinlock is both correct
 *  and the cheapest thing that works across cores.
 */

struct B2_mutex
{
    CSpinLock Lock;
};

B2_mutex *B2_create_mutex (void)
{
    return new B2_mutex;
}

void B2_lock_mutex (B2_mutex *mutex)
{
    if (mutex != 0)
    {
        mutex->Lock.Acquire ();
    }
}

void B2_unlock_mutex (B2_mutex *mutex)
{
    if (mutex != 0)
    {
        mutex->Lock.Release ();
    }
}

void B2_delete_mutex (B2_mutex *mutex)
{
    delete mutex;
}

/*
 *  Alerts. There is no dialog to raise: the serial log is the only place a
 *  message can go, and on real hardware the screen belongs to the Mac.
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
    // Nobody to ask. Report and take the negative answer, which is the safe one.
    CLogger::Get ()->Write (FROM, LogWarning, "%s -- answering '%s'", text, neg);
    return false;
}

/*
 * The core calls this on unrecoverable errors and on "Shut Down". There is
 * nowhere to return to, so record the reason and let the kernel decide between
 * halting and rebooting — the clean-shutdown path of the plan hangs off here.
 */

static bool s_bQuitRequested = false;

// newcpu.h:281. Leaving the interpreter takes two steps, and doing only one is
// a silent hang: quit_program alone is tested by the OUTER loop (newcpu.cpp
// :1562), while m68k_do_execute() spins in an inner for(;;) that only SPCFLAG_BRK
// interrupts. m68k_emulop_return() sets both, which is why we call it rather than
// poking the flag ourselves. Upstream then does exit(0); we have nowhere to exit
// to, so we unwind through Start680x0() and let the kernel tear down in order.
extern void m68k_emulop_return (void);

void QuitEmulator (void)
{
    CLogger::Get ()->Write (FROM, LogNotice, "Emulator quit requested");
    s_bQuitRequested = true;

    // Without this the Mac powers off, the 68k loop keeps running past the
    // PowerOff() trap, and the disk image is never closed — which is exactly
    // how the HFS volume ends up dirty (docs/topics/startup-and-shutdown.md).
    m68k_emulop_return ();
}

bool QuitRequested (void)
{
    return s_bQuitRequested;
}

/*
 *  Instruction cache. Without a JIT nothing generates code at run time, but the
 *  68k can still ask for a flush; honouring it costs nothing and keeps the
 *  behaviour right if a JIT ever lands.
 */

void FlushCodeCache (void *start, uint32 size)
{
#ifdef OKAPIA_JIT
    // The guest changed 68k code: every translation of that range is stale, and
    // a stale block runs old code. This is the invalidation, not a cache flush —
    // the JIT publishes what it emits itself.
    extern bool UseJIT;
    extern void flush_icache_range (uint8 *start, uint32 size);
    extern volatile unsigned g_nJitFlushRequests;
    if (UseJIT)
    {
        g_nJitFlushRequests++;
        flush_icache_range ((uint8 *) start, size);
        return;
    }
#endif
#ifdef JIT_ARM64
    // The host changed 68k code (a ROM or resource patch, a hook's thunk): the
    // translator puts aside what it made from that range. Nothing happens when
    // it is built but not in use.
    extern void jit_arm64_invalidate_range (uae_u32 addr, uae_u32 len);
    jit_arm64_invalidate_range (Host2MacAddr ((uint8 *) start), size);
#endif
    InvalidateInstructionCache ();
}

/*
 *  Idle handling. The Mac calls these when it has nothing to do. Yielding lets
 *  the other cores breathe; Circle has no preemption to rely on.
 *
 *  The first call is worth more than the yield. It is the Macintosh saying it
 *  has finished starting — a fact no proxy metric recovers, and one this
 *  project has twice tried to guess: a high opcode rate and a non-empty guest
 *  buffer are equally true of the question-mark floppy. screenshot.sh and
 *  run-test.sh read the line below instead of counting seconds.
 *
 *  It only arrives if patch_idle_time() found its pattern, which is what
 *  HasIdleTime() answers; a System with no SynchIdleTime never idles and the
 *  line never comes, so the scripts fall back on their timeout.
 */

static bool     s_bIdle = false;
static bool     s_bIdleSeen = false;
static unsigned s_nIdleCalls = 0;

void idle_wait (void)
{
    s_bIdle = true;

    if (!s_bIdleSeen)
    {
        s_bIdleSeen = true;
        CLogger::Get ()->Write (FROM, LogNotice,
                                "Macintosh idle: it has finished starting (%u ms)",
                                CTimer::Get ()->GetClockTicks () / 1000);
    }
    s_nIdleCalls++;

    // The one point at which the Macintosh is known to be between jobs rather
    // than inside one, which is what anything re-entering the Toolbox needs.
    // Does its work once and returns immediately ever after.
    extern void TellMacTheMouseResolution (void);
    TellMacTheMouseResolution ();
#if SOUND_SELFTEST
    extern void AudioSelfTest (void);
    AudioSelfTest ();
#endif

    CTimer::SimpleusDelay (100);
}

void idle_resume (void)
{
    s_bIdle = false;
}

/*
 *  Whether the Macintosh has ever been idle, for anything that wants to know
 *  the boot is over without watching the screen.
 */
bool MacHasBeenIdle (void)
{
    return s_bIdleSeen;
}
