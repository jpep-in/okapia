//
// board_desktop.cpp — the board the shared platform files expect, played by a
// desktop: Circle's timer, heap and devices (shims/circle/), the Board* and
// Clock* functions, the firmware's output and input bridges, the Mac RAM block.
//
// Everything here exists so that src/common's platform files and
// src/kernel/kernel.cpp build unchanged (docs/notes/research/desktop-host.md:
// "about a third of src/circle/ builds unchanged behind a desktop shim"). What
// the Pi does with hardware, the host does with threads and its own clock.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//

#include "okapia_circle.h"
#include "hal_circle.h"
#include "clock_okapia.h"
#include "guest_clock.h"
#include "mac_ram_okapia.h"
#include "okapia_input.h"
#include "okapia_output.h"
#include "okapia_desktop.h"
#include "okapia_host.h"

#include <circle/bcmframebuffer.h>
#include <circle/usb/usbkeyboard.h>

#include <SDL3/SDL.h>

#include <pthread.h>
#include <signal.h>
#include <sys/ucontext.h>
#include <stdlib.h>
#include <string.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define FROM "okapia-board"

/*
 *  CTimer
 */
static CTimer s_Timer;

CTimer *CTimer::Get (void)
{
    return &s_Timer;
}

u64 CTimer::GetClockTicks64 (void)
{
    return SDL_GetTicksNS () / 1000;
}

unsigned CTimer::GetClockTicks (void)
{
    return (unsigned) GetClockTicks64 ();
}

void CTimer::SimpleusDelay (unsigned nMicros)
{
    SDL_DelayPrecise ((Uint64) nMicros * 1000);
}

void CTimer::SimpleMsDelay (unsigned nMs)
{
    SDL_Delay (nMs);
}

unsigned CTimer::GetTicks (void)
{
    return (unsigned) (SDL_GetTicks () / (1000 / HZ));
}

unsigned CTimer::GetTime (void)
{
    return (unsigned) DesktopScriptTime (time (0));
}

unsigned CTimer::GetLocalTime (void)
{
    return HostLocalTime ();
}

int CTimer::GetTimeZone (void)
{
    return HostTimeZoneMinutes ();
}

bool CTimer::SetTime (unsigned, bool)
{
    return false;                       // the host keeps its own clock
}

CDesktopTimeString *CTimer::GetTimeString (void)
{
    static CDesktopTimeString s_String;
    const time_t nNow = (time_t) GetTime ();
    struct tm Local;
    localtime_r (&nNow, &Local);
    strftime (s_String.m_Text, sizeof s_String.m_Text, "%b %d %H:%M:%S", &Local);
    return &s_String;
}

void CTimer::MsDelay (unsigned nMs)
{
    SDL_Delay (nMs);
}

void CTimer::usDelay (unsigned nMicros)
{
    SimpleusDelay (nMicros);
}

void CTimer::RegisterPeriodicHandler (TPeriodicTimerHandler *)
{
    // BoardFineTick() always succeeds here, so the fallback is never asked for.
    HostLog (FROM, HostLogWarning, "RegisterPeriodicHandler: not on a desktop");
}

/*
 *  CMemorySystem
 */
static CMemorySystem s_Memory;

CMemorySystem *CMemorySystem::Get (void)
{
    return &s_Memory;
}

// The Mac's addresses are host addresses minus MEMBaseDiff, the base of its RAM
// (DIRECT_ADDRESSING, main_okapia.cpp), so every block the Macintosh is shown —
// its frame buffer first — must lie above that base and within 4 GB of it. On
// the board Circle's heap does that by itself, the RAM block being claimed
// first. Here the block is reserved with room after it, and the heap is served
// from there; nothing it serves is ever given back (each is taken once for the
// life of the board, as on the Pi).
static const size_t ARENA_BYTES = (size_t) 512 << 20;
static unsigned char *s_pArena;
static size_t         s_nArenaUsed;

void *CMemorySystem::HeapAllocate (size_t nSize, int)
{
    if (s_pArena != 0)
    {
        const size_t nStart = (s_nArenaUsed + 4095) & ~(size_t) 4095;
        if (nStart + nSize <= ARENA_BYTES)
        {
            s_nArenaUsed = nStart + nSize;
            return s_pArena + nStart;
        }
        HostLog (FROM, HostLogError, "Heap: %zu KB more than the arena holds", nSize >> 10);
        return 0;
    }
    void *p = 0;
    return posix_memalign (&p, 64, nSize) == 0 ? p : 0;
}

void CMemorySystem::HeapFree (void *pBlock)
{
    if (s_pArena == 0 || (unsigned char *) pBlock < s_pArena
        || (unsigned char *) pBlock >= s_pArena + ARENA_BYTES)
    {
        free (pBlock);
    }
}

size_t CMemorySystem::GetHeapFreeSpace (int)
{
    return s_pArena != 0 ? ARENA_BYTES - s_nArenaUsed : (size_t) 1 << 30;
}

/*
 *  The Mac RAM block: once for the life of the process, as on the board, with
 *  the heap's arena after it (above).
 */
void *MacRamClaim (size_t nBytes)
{
    static void  *s_pBlock;
    static size_t s_nBlock;
    if (s_pBlock != 0)
    {
        if (nBytes > s_nBlock)
        {
            return 0;
        }
        // Fresh zero pages again for the other Macintosh, as a first claim finds them (the arena after it untouched)
        const size_t nOld = (s_nBlock + 4095) & ~(size_t) 4095;
        if (mmap (s_pBlock, nOld, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == MAP_FAILED)
        {
            memset (s_pBlock, 0, s_nBlock);
        }
        return s_pBlock;
    }
    // Reserved whole and touched lazily: the host gives pages as they are used.
    const size_t nRam = (nBytes + 4095) & ~(size_t) 4095;
    void *p = mmap (0, nRam + ARENA_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED)
    {
        HostLog (FROM, HostLogError, "Mac RAM: %zu MB not available", nBytes >> 20);
        return 0;
    }
    s_pBlock = p;
    s_nBlock = nBytes;
    s_pArena = (unsigned char *) p + nRam;
    return p;
}

// The PowerPC engine's guest space (mac_ram_okapia.h), with OKAPIA_GUEST_SPACE=1
// while it is being built (docs/notes/research/guest-space.md, steps 1 and 2).
// 4 GB of address space and a page, mapped fresh at each call: what nothing aliases is
// plain memory, the stray accesses' (a page given when touched). The aliases
// are the Mach kernel's: mach_vm_remap without copy shares the pages, both
// ways, as long as nothing maps over the source (a claim does: hence a call
// at every start).
static unsigned char *s_pSpace;
static const size_t   SPACE_BYTES = ((size_t) 1 << 32) + 0x10000;

unsigned char *MacGuestSpaceReserve (void)
{
    const char *pSwitch = getenv ("OKAPIA_GUEST_SPACE");
    if (pSwitch == 0 || strcmp (pSwitch, "1") != 0)
    {
        return 0;
    }
    // And 64 KB past the end: an access that starts below 2^32 and ends above it reads
    // there, where the PowerPC would wrap to 0 (a word at 0xfffffffe, an lmw)
    const size_t nBytes = SPACE_BYTES;
    void *p = mmap (s_pSpace, nBytes, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANON | (s_pSpace != 0 ? MAP_FIXED : 0), -1, 0);
    if (p == MAP_FAILED)
    {
        HostLog (FROM, HostLogError, "Guest space: 4 GB of address space refused");
        return 0;
    }
    s_pSpace = (unsigned char *) p;
    return s_pSpace;
}

bool MacGuestSpaceAlias (unsigned char *pSpace, unsigned nGuest, void *pHost, size_t nBytes)
{
    const uintptr_t nPage = vm_page_size;
    if ((((uintptr_t) pHost | nGuest | nBytes) & (nPage - 1)) != 0 || (uint64_t) nGuest + nBytes > ((uint64_t) 1 << 32))
    {
        HostLog (FROM, HostLogError, "Guest space: %#x, %zu bytes from %p is not in whole pages", nGuest, nBytes, pHost);
        return false;
    }
    mach_vm_address_t nAt = (mach_vm_address_t) (uintptr_t) (pSpace + nGuest);
    vm_prot_t nCurrent, nMax;
    const kern_return_t nResult = mach_vm_remap (mach_task_self (), &nAt, nBytes, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE,
                                                mach_task_self (), (mach_vm_address_t) (uintptr_t) pHost, FALSE,
                                                &nCurrent, &nMax, VM_INHERIT_DEFAULT);
    if (nResult != KERN_SUCCESS || nAt != (mach_vm_address_t) (uintptr_t) (pSpace + nGuest)
        || (nCurrent & (VM_PROT_READ | VM_PROT_WRITE)) != (VM_PROT_READ | VM_PROT_WRITE))
    {
        HostLog (FROM, HostLogError, "Guest space: the alias at %#x failed (%d)", nGuest, (int) nResult);
        return false;
    }
    return true;
}

bool MacGuestSpaceHole (unsigned char *pSpace, unsigned nGuest, size_t nBytes)
{
    if (((nGuest | nBytes) & (vm_page_size - 1)) != 0 || (uint64_t) nGuest + nBytes > ((uint64_t) 1 << 32)
        || mmap (pSpace + nGuest, nBytes, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != pSpace + nGuest)
    {
        HostLog (FROM, HostLogError, "Guest space: no hole at %#x, %zu bytes", nGuest, nBytes);
        return false;
    }
    return true;
}

// A hole's fault comes as SIGBUS (a page with no access) or SIGSEGV, on the engine's
// thread, at a load or store of translated code: the engine's handler gives the PC to
// resume at. Any other fault is not ours: the default action again, so that the
// instruction faults once more and the process stops where it stopped before.
static TMacGuestFault *s_pFault;

static void GuestSpaceSignal (int nSignal, siginfo_t *pInfo, void *pContext)
{
    ucontext_t *pUC = (ucontext_t *) pContext;
    const uintptr_t nAddress = (uintptr_t) pInfo->si_addr;
    if (s_pSpace != 0 && s_pFault != 0 && nAddress - (uintptr_t) s_pSpace < SPACE_BYTES)
    {
        const uintptr_t nResume = (*s_pFault) ((uintptr_t) pUC->uc_mcontext->__ss.__pc);
        if (nResume != 0)
        {
            pUC->uc_mcontext->__ss.__pc = nResume;
            return;
        }
    }
    signal (nSignal, SIG_DFL);
}

bool MacGuestSpaceOnFault (TMacGuestFault *pHandler)
{
    static bool s_bInstalled;
    s_pFault = pHandler;
    if (!s_bInstalled)
    {
        struct sigaction Action;
        memset (&Action, 0, sizeof Action);
        Action.sa_sigaction = GuestSpaceSignal;
        Action.sa_flags = SA_SIGINFO;
        sigemptyset (&Action.sa_mask);
        if (sigaction (SIGBUS, &Action, 0) != 0 || sigaction (SIGSEGV, &Action, 0) != 0)
        {
            HostLog (FROM, HostLogError, "Guest space: no fault handler");
            return false;
        }
        s_bInstalled = true;
    }
    return true;
}

/*
 *  The board
 */
static COkapiaBoard s_Board;

COkapiaBoard &OkapiaBoard (void)
{
    return s_Board;
}

bool COkapiaBoard::Start (const char *)  { return true; }  // the log is open already
void COkapiaBoard::StartConsole (void)   {}
bool COkapiaBoard::StartCard (void)      { return true; }  // the folder is open already
bool COkapiaBoard::StartUSB (void)       { return true; }  // the window is the keyboard

// The Mac's 60 Hz from a thread on an absolute schedule, as the Pi's comparator
// is re-armed: a late tick is dropped, never repaid (architecture.md, Timing).
static TBoardTickHandler *s_pTick;
static unsigned           s_nTickPeriod;
static volatile unsigned  s_nTickSpeed = 1;    // fast start (guest_clock.cpp): the period is divided by it

void BoardTickSpeed (unsigned nSpeed)
{
    s_nTickSpeed = nSpeed != 0 ? nSpeed : 1;
}

static void *TickThread (void *)
{
    Uint64 nNext = SDL_GetTicksNS ();
    for (;;)
    {
#if OKAPIA_DIAGNOSTICS
        static unsigned s_nClockNum, s_nClockDen;      // OKAPIA_DIAG_CLOCK (guest_clock.cpp)
        if (s_nClockDen == 0)
        {
            GuestClockScale (&s_nClockNum, &s_nClockDen);
        }
        nNext += (Uint64) s_nTickPeriod * 1000 * s_nClockDen / s_nClockNum / s_nTickSpeed;
#else
        nNext += (Uint64) s_nTickPeriod * 1000 / s_nTickSpeed;
#endif
        const Uint64 nNow = SDL_GetTicksNS ();
        if (nNext > nNow)
        {
            SDL_DelayPrecise (nNext - nNow);
        }
        else
        {
            nNext = nNow;
        }
        TBoardTickHandler *pHandler = s_pTick;
        if (pHandler != 0)
        {
            pHandler ();
        }
    }
    return 0;
}

bool BoardFineTick (unsigned nPeriodUsec, TBoardTickHandler *pHandler)
{
    s_nTickPeriod = nPeriodUsec;
    s_pTick = pHandler;
    static bool s_bStarted;
    if (!s_bStarted)
    {
        pthread_t Thread;
        if (pthread_create (&Thread, 0, TickThread, 0) != 0)
        {
            return false;
        }
        pthread_detach (Thread);
        s_bStarted = true;
    }
    return true;
}

/*
 *  The board's second processor: a thread
 *
 *  The same contract as the Pi's core 1 (hal_circle.cpp): one job at a time,
 *  posted without waiting, refused while the last one runs. A mutex and a
 *  condition variable rather than the Pi's counters and WFE: the thread sleeps
 *  in the kernel between frames.
 */
static pthread_mutex_t    s_WorkerLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t     s_WorkerWake = PTHREAD_COND_INITIALIZER;
static pthread_cond_t     s_WorkerIdle = PTHREAD_COND_INITIALIZER;
static TBoardWorkerJob   *s_pWorkerJob;
static void              *s_pWorkerParam;
static bool               s_bWorkerBusy;
static bool               s_bWorkerUp;

static void *WorkerThread (void *)
{
    pthread_mutex_lock (&s_WorkerLock);
    for (;;)
    {
        while (!s_bWorkerBusy)
        {
            pthread_cond_wait (&s_WorkerWake, &s_WorkerLock);
        }
        TBoardWorkerJob *pJob = s_pWorkerJob;
        void *pParam = s_pWorkerParam;
        pthread_mutex_unlock (&s_WorkerLock);
        (*pJob) (pParam);
        pthread_mutex_lock (&s_WorkerLock);
        s_bWorkerBusy = false;
        pthread_cond_broadcast (&s_WorkerIdle);
    }
    return 0;
}

bool BoardWorkerStart (void)
{
    static bool s_bTried;
    if (!s_bTried)
    {
        s_bTried = true;
        // OKAPIA_COMPOSITOR_INLINE=1: the engine's thread composites, as on a
        // board without a second processor; for measuring what the thread buys
        const char *pInline = getenv ("OKAPIA_COMPOSITOR_INLINE");
        if (pInline != 0 && *pInline == '1')
        {
            CLogger::Get ()->Write ("okapia-board", LogNotice, "Compositor on the engine's thread (OKAPIA_COMPOSITOR_INLINE)");
            return false;
        }
        pthread_t Thread;
        s_bWorkerUp = pthread_create (&Thread, 0, WorkerThread, 0) == 0;
        if (s_bWorkerUp)
        {
            pthread_detach (Thread);
        }
        CLogger::Get ()->Write ("okapia-board", s_bWorkerUp ? LogNotice : LogWarning,
                                s_bWorkerUp ? "Compositor thread started"
                                            : "No compositor thread: the engine's thread composites");
    }
    return s_bWorkerUp;
}

bool BoardWorkerPost (TBoardWorkerJob *pJob, void *pParam)
{
    if (!s_bWorkerUp)
    {
        return false;
    }
    pthread_mutex_lock (&s_WorkerLock);
    const bool bTaken = !s_bWorkerBusy;
    if (bTaken)
    {
        s_pWorkerJob = pJob;
        s_pWorkerParam = pParam;
        s_bWorkerBusy = true;
        pthread_cond_signal (&s_WorkerWake);
    }
    pthread_mutex_unlock (&s_WorkerLock);
    return bTaken;
}

void BoardWorkerWait (void)
{
    if (!s_bWorkerUp)
    {
        return;
    }
    pthread_mutex_lock (&s_WorkerLock);
    while (s_bWorkerBusy)
    {
        pthread_cond_wait (&s_WorkerIdle, &s_WorkerLock);
    }
    pthread_mutex_unlock (&s_WorkerLock);
}

void BoardWatchClock (bool)      {}
void BoardLogFlush (void)        {}   // every line is in the file already
void BoardOutputShows (unsigned nX, unsigned nY, unsigned nWidth, unsigned nHeight,
                       unsigned nScale)
{
    DesktopMacArea (nX, nY, nWidth, nHeight, nScale);
}
void BoardSerialLog (bool)       {}
void BoardSerialReplay (void)    {}
void BoardPowerOff (void)        {}

/*
 *  The clock: the host's
 */
static const u32 MAC_UNIX_EPOCH_DIFF = 2082844800U;

void ClockInitialize (void)
{
    HostLog (FROM, HostLogNotice, "Clock: the host's, zone UTC%+d min", HostTimeZoneMinutes ());
}

void ClockSetZone (const char *, int)       {}
void ClockSetServer (const char *)          {}
void ClockPoll (void)                       {}
void ClockMacStart (void)                   {}

// The Mac's Time global, once a second: the host's local time. A Date & Time
// set inside Mac OS lasts until the next second, which is the host keeping the
// clock — said in the menu ("From this computer").
bool ClockMacSecond (u32 nRead, u32 *pWrite)
{
    const u32 nNow = (u32) HostLocalTime () + MAC_UNIX_EPOCH_DIFF;
    *pWrite = nNow;
    return nRead != nNow;
}

bool ClockSynced (void)                     { return true; }
bool ClockDecided (void)                    { return true; }
bool ClockRecordRead (TClockRecord *)       { return false; }
void ClockRecordForget (const char *)       {}
void ClockNoteSource (TClockSource, const char *) {}
TClockSource ClockSource (const char **ppDetail) { *ppDetail = ""; return ClockFromNetwork; }
void ClockSessionEnd (void)                 {}

/*
 *  The firmware's output bridge: the window's surface
 */
CBcmFrameBuffer *FwOutputClaim (void)
{
    static CBcmFrameBuffer *s_pOutput;
    if (s_pOutput == 0)
    {
        const TSurface *pSurface = DesktopSurface ();
        if (pSurface->pPixels == 0)
        {
            return 0;
        }
        s_pOutput = new CBcmFrameBuffer (pSurface->pPixels, pSurface->nWidth,
                                         pSurface->nHeight, pSurface->nPitch);
    }
    return s_pOutput;
}

bool FwOutputRedLow (void)
{
    return false;                       // 0x00RRGGBB in memory: blue first, as the Pi
}

const TFwMonitor &FwOutputMonitor (void)
{
    static TFwMonitor s_Monitor;
    return s_Monitor;
}

/*
 *  The firmware's input bridge, and the devices InputInit() looks for
 */
static CUSBKeyboardDevice    s_Keyboard;
static CMouseDevice          s_Mouse;
static TKeyStatusHandlerRaw *volatile s_pMacKeys;
static TMouseStatusHandler  *volatile s_pMacMouse;

CDeviceNameService *CDeviceNameService::Get (void)
{
    static CDeviceNameService s_Service;
    return &s_Service;
}

void *CDeviceNameService::GetDevice (const char *pName, bool)
{
    if (strcmp (pName, "ukbd1") == 0)  return &s_Keyboard;
    if (strcmp (pName, "mouse1") == 0) return &s_Mouse;
    return 0;
}

void CUSBKeyboardDevice::RegisterKeyStatusHandlerRaw (TKeyStatusHandlerRaw *pHandler)
{
    s_pMacKeys = pHandler;
    DesktopMacInput (true);
}

bool FwInputPassMouseTo (TMouseStatusHandler *pHandler)
{
    s_pMacMouse = pHandler;
    DesktopMacInput (true);
    return true;
}

bool FwInputWatch (void)
{
    return true;
}

void FwInputReclaim (void)
{
    s_pMacKeys  = 0;
    s_pMacMouse = 0;
    DesktopMacInput (false);
}

void DesktopMacKeys (unsigned char ucModifiers, const unsigned char Keys[6])
{
    TKeyStatusHandlerRaw *pHandler = s_pMacKeys;
    if (pHandler != 0)
    {
        pHandler (ucModifiers, Keys);
    }
}

void DesktopMacMouse (unsigned nButtons, int nDX, int nDY)
{
    TMouseStatusHandler *pHandler = s_pMacMouse;
    if (pHandler != 0)
    {
        pHandler (nButtons, nDX, nDY, 0);
    }
}

/*
 *  The sound and the network, until they come (audio_dummy.cpp and
 *  ether_dummy.cpp keep the Macintosh's side quiet; these are the seams' calls)
 */

// kernel.cpp hands the board's log flush to the menu; every line is in the
// file already here.
void FirmwareSetLogFlush (void (*) (void))  {}

#ifdef JIT_ARM64
/*
 *  The translator's poll (patches/macemu/0012, JIT_ARM64_OWN_POLL): the
 *  interpreter's 1 kHz seam, as jit_arm64_circle.cpp gives it on the board.
 *  The code memory is the patch's own hosted default, MAP_JIT.
 */
extern void cpu_do_check_ticks (void);

void jit_arm64_host_poll (void)
{
    static unsigned s_nLastVisit;
    static bool s_bSaid;
    if (!s_bSaid)
    {
        s_bSaid = true;
        HostLog (FROM, HostLogNotice, "Translator running (jit true)");
    }
    const unsigned nNow = CTimer::GetClockTicks ();
    if (nNow - s_nLastVisit >= 1000)
    {
        s_nLastVisit = nNow;
        cpu_do_check_ticks ();
    }
}
#endif
