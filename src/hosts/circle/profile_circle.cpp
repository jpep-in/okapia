/*
 * profile_circle.cpp — the board's sampling profiler. See profile_circle.h.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "okapia_circle.h"

#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "profile_circle.h"

#if OKAPIA_PROFILE

#include <circle/interrupt.h>
#include <circle/exceptionstub.h>
#include <circle/bcm2711int.h>

#include "hal_circle.h"
#include <fatfs/ff.h>

#define FROM "okapia-profile"

// The name the translator is given for its perf map; __wrap_fopen() below
// answers it with the memory stream, every other name goes to the card.
#define PERFMAP_NAME "okapia:perfmap"

#if RASPPI != 4
void ProfileStart (void)
{
    CLogger::Get ()->Write (FROM, LogWarning, "OKAPIA_PROFILE: the profiler is written for a Pi 4's GIC; not started");
}

void ProfileDump (const char *)
{
}

void ProfileMark (const void *, size_t)
{
}

void ProfileGuestApp (void (*) (char *, size_t))
{
}

extern "C" FILE *__real_fopen (const char *pName, const char *pMode);
extern "C" FILE *__wrap_fopen (const char *pName, const char *pMode)
{
    return __real_fopen (pName, pMode);
}
#else

/*
 *  The table: one slot an address, open addressing
 *
 *  262144 slots of 16 bytes, 4 MB. A whole OkapiaBench run on 9.2.2 at
 *  997 Hz is some 800 000 samples, and filled 65536 slots with a quarter of
 *  them left over (2026-12-10): translated code is spread over megabytes. A
 *  sample that finds no free slot within PROBES is counted as dropped, and
 *  the report says how many.
 */
struct TSlot
{
    u64 nPC;
    u32 nCount;
    u32 nUnused;
};

static const unsigned SLOT_BITS = 18;
static const unsigned SLOTS     = 1U << SLOT_BITS;
static const unsigned PROBES    = 64;

// The perf map in memory, each distinct line once: a 9.2.2 boot and a bench
// make some tens of thousands of blocks, a line of about 60 bytes each. The
// translator writes a line at every translation, and one block translated
// again where it was 180 000 times filled 16 MB of the same line (2026-12-10),
// so a line already held is only counted. A map that outgrows this stops
// growing, and the report says so.
static const size_t PERFMAP_BYTES = 16U << 20;

struct TMapLine                         // one distinct line, found by its hash
{
    u64 nHash;
    u32 nOffset;                        // in s_pPerfmap
    u32 nCount;                         // how many times the translator wrote it
};

static const unsigned MAP_BITS   = 20;  // 16 MB of index for at most 16 MB of lines
static const unsigned MAP_SLOTS  = 1U << MAP_BITS;
static const unsigned MAP_PROBES = 64;
static const unsigned REPEATS    = 64;  // a line written this often is sent whether sampled or not

static TMapLine    *s_pMapIndex;
static size_t       s_nMapBytes;
static u32          s_nMapLines;        // lines written by the translator
static u32          s_nMapDistinct;
static char         s_MapPending[512];  // a line still being written
static size_t       s_nMapPending;

/*
 *  Callers of the string functions
 *
 *  memcmp and memcpy took a quarter of a 9.2.2 bench (2026-12-10), and an
 *  address inside them says nothing of who asked. They are leaves, so the
 *  interrupted x30 is their caller's return address: for a sample in one of
 *  them, the pair (address, x30) is counted as well. Their sizes are not
 *  known here; each window is generous, and the script keeps only the pairs
 *  whose address its ELF puts inside one of them.
 */
struct TPair
{
    u64 nPC;
    u64 nLR;
    u32 nCount;
    u32 nUnused;
};

static const unsigned PAIR_BITS = 14;
static const unsigned PAIRS     = 1U << PAIR_BITS;
static const unsigned WATCHED   = 4;
static const u64      WINDOW    = 0x400;

static u64          s_Watch[WATCHED];
static TPair       *s_pPairs;
static volatile u32 s_nPairsDropped;

static TSlot       *s_pSlots;
static u64         *s_pSorted;          // the dump's sorted addresses, claimed with the table
static char        *s_pPerfmap;
static FILE        *s_pPerfmapFile;
static u64          s_nPeriod;          // virtual timer counts between samples
static u64          s_nNext;            // the next sample's compare value
static u64          s_nSince;           // the counter when this round started
static volatile u32 s_nSamples;
static volatile u32 s_nMasked;          // samples taken with IRQs masked: in an IRQ handler, or a section that masks them
static volatile u32 s_nDropped;
static volatile u32 s_nLate;            // periods that went by with no sample (the FIQ was masked longer)
static volatile u32 s_nSpurious;
static bool         s_bRunning;

static inline u64 CounterRead (void)
{
    u64 n;
    asm volatile ("isb; mrs %0, cntvct_el0" : "=r" (n) :: "memory");
    return n;
}

static inline void CompareWrite (u64 nValue)
{
    asm volatile ("msr cntv_cval_el0, %0; isb" :: "r" (nValue) : "memory");
}

static inline void ControlWrite (u64 nValue)
{
    asm volatile ("msr cntv_ctl_el0, %0; isb" :: "r" (nValue) : "memory");
}

static inline u64 ControlRead (void)
{
    u64 n;
    asm volatile ("mrs %0, cntv_ctl_el0" : "=r" (n));
    return n;
}

/*
 *  Core 0's performance counters: what the samples cannot say
 *
 *  A sample says where the time went, not why: a translated block twice as
 *  slow as on the M4 may wait on memory, refetch its code or mispredict its
 *  branches, and only the core's own counters tell those apart. The Cortex-A72
 *  has six event counters, 32 bits wide (PMUv3 of ARMv8.0), and a 64-bit cycle
 *  counter. A 32-bit counter of retired instructions wraps in about three
 *  seconds, so the FIQ adds each counter's change since the last sample to a
 *  64-bit total (a millisecond apart, a counter cannot wrap twice). Circle
 *  leaves MDCR_EL2 as the core reset it, which does not trap EL1's accesses
 *  (TPM, TPMCR clear on the Cortex-A72). Counted at EL0 and EL1, the FIQ's own
 *  few hundred cycles included.
 */
static const unsigned PMU_EVENTS = 6;
static const u32 s_PmuEvent[PMU_EVENTS] =
{
    0x08,       // INST_RETIRED
    0x10,       // BR_MIS_PRED: mispredicted or not predicted branches
    0x12,       // BR_PRED: predictable branches, speculatively executed
    0x01,       // L1I_CACHE_REFILL
    0x03,       // L1D_CACHE_REFILL
    0x17,       // L2D_CACHE_REFILL
};
static const char *const s_PmuName[PMU_EVENTS] = { "inst", "brmiss", "br", "l1irefill", "l1drefill", "l2refill" };

static unsigned     s_nPmuEvents;       // counters this core has, at most PMU_EVENTS
static u32          s_PmuLast[PMU_EVENTS];
static u64          s_PmuTotal[PMU_EVENTS];
static u64          s_nPmuCyclesLast;
static u64          s_nPmuCycles;

/*
 *  The card: what a test waits for when it waits for the SD
 *
 *  FatFs reaches the card through disk_read and disk_write (Circle's
 *  addon/fatfs/diskio.cpp), wrapped on the final link with the profiler only.
 *  Calls, sectors and the time spent inside, per report: the share of a test
 *  that is the card's, and whether it reads or writes.
 */
struct TDiskCount
{
    u64 nCalls, nSectors, nTicks;
};
static TDiskCount s_DiskRead, s_DiskWrite;

extern "C" int __real_disk_read (unsigned char nDrive, unsigned char *pBuffer, unsigned long nSector, unsigned nCount);
extern "C" int __real_disk_write (unsigned char nDrive, const unsigned char *pBuffer, unsigned long nSector, unsigned nCount);

/*
 *  Which file, and how much of it is the seek
 *
 *  f_read, f_write and f_lseek, wrapped on the final link too: per file, told
 *  apart by its size (a disk image, the shared folder's files), calls, bytes
 *  and time; and what f_lseek itself read from the card, which is the FAT
 *  chain FatFs follows without fast seek (docs/notes/research/bottlenecks.md).
 */
struct TFileCount
{
    u64 nSize;                  // the file's size when last seen: its name here
    u64 nReads, nReadBytes, nReadTicks;
    u64 nWrites, nWriteBytes, nWriteTicks;
    u64 nSeeks, nSeekTicks, nSeekSectors;
};
static const unsigned FILE_SLOTS = 6;
static TFileCount s_Files[FILE_SLOTS + 1];         // the last one: every other file
static bool s_bInSeek;
static bool s_bInFile;                 // inside f_read, f_write or f_lseek
static u64 s_nOtherCalls, s_nOtherSectors;     // card reads outside them: directories, FAT lookups, mounts

static TFileCount *FileCount (FIL *pFile)
{
    const u64 nSize = pFile->obj.objsize;
    for (unsigned i = 0; i < FILE_SLOTS; i++)
    {
        if (s_Files[i].nSize == nSize || (s_Files[i].nSize == 0 && s_Files[i].nReads + s_Files[i].nWrites + s_Files[i].nSeeks == 0))
        {
            s_Files[i].nSize = nSize;
            return &s_Files[i];
        }
    }
    return &s_Files[FILE_SLOTS];
}

extern "C" FRESULT __real_f_read (FIL *pFile, void *pBuffer, UINT nBytes, UINT *pRead);
extern "C" FRESULT __real_f_write (FIL *pFile, const void *pBuffer, UINT nBytes, UINT *pWritten);
extern "C" FRESULT __real_f_lseek (FIL *pFile, FSIZE_t nOffset);

/*
 *  Each read and write of a disk image, where and for whom
 *
 *  With OKAPIA_PROFILE_IO=<entries> (src/kernel/Makefile): every f_read and
 *  f_write of a file of 64 MB or more is kept, its offset, length, time and
 *  the guest's current application (CurApName, named by the running engine),
 *  and the report sends them as I lines: what a test reads, which the host
 *  maps to the volume's files (docs/contributing/testing-and-debugging.md).
 *  A report with more than <entries> keeps the first ones and says how many
 *  it dropped.
 */
static void (*s_pGuestApp) (char *, size_t);

void ProfileGuestApp (void (*pName) (char *pOut, size_t nSize))
{
    s_pGuestApp = pName;
}

#if OKAPIA_PROFILE_IO
static const FSIZE_t IO_MIN_BYTES = 64U << 20;
struct TIoEntry
{
    u64  nFileSize;
    u64  nOffset;
    u32  nBytes;
    u32  nMicros;
    char cKind;                 // 'r' or 'w'
    char App[23];
};
static TIoEntry s_Io[OKAPIA_PROFILE_IO];
static unsigned s_nIo, s_nIoDropped;

static void IoNote (char cKind, const FIL *pFile, FSIZE_t nOffset, UINT nBytes, u64 nTicks)
{
    if (pFile->obj.objsize < IO_MIN_BYTES)
    {
        return;
    }
    if (s_nIo == OKAPIA_PROFILE_IO)
    {
        s_nIoDropped++;
        return;
    }
    u64 nFrequency;
    asm volatile ("mrs %0, cntfrq_el0" : "=r" (nFrequency));
    TIoEntry &e = s_Io[s_nIo++];
    e.nFileSize = pFile->obj.objsize;
    e.nOffset = nOffset;
    e.nBytes = nBytes;
    e.nMicros = (u32) (nTicks * 1000000 / nFrequency);
    e.cKind = cKind;
    e.App[0] = '\0';
    if (s_pGuestApp != 0)
    {
        s_pGuestApp (e.App, sizeof e.App);
    }
}
#endif

extern "C" FRESULT __wrap_f_read (FIL *pFile, void *pBuffer, UINT nBytes, UINT *pRead)
{
    const u64 nStart = CounterRead ();
#if OKAPIA_PROFILE_IO
    const FSIZE_t nOffset = pFile->fptr;
#endif
    s_bInFile = true;
    const FRESULT Result = __real_f_read (pFile, pBuffer, nBytes, pRead);
    s_bInFile = false;
    const u64 nTicks = CounterRead () - nStart;
    TFileCount *p = FileCount (pFile);
    p->nReadTicks += nTicks;
    p->nReads++;
    p->nReadBytes += nBytes;
#if OKAPIA_PROFILE_IO
    IoNote ('r', pFile, nOffset, nBytes, nTicks);
#endif
    return Result;
}

extern "C" FRESULT __wrap_f_write (FIL *pFile, const void *pBuffer, UINT nBytes, UINT *pWritten)
{
    const u64 nStart = CounterRead ();
#if OKAPIA_PROFILE_IO
    const FSIZE_t nOffset = pFile->fptr;
#endif
    s_bInFile = true;
    const FRESULT Result = __real_f_write (pFile, pBuffer, nBytes, pWritten);
    s_bInFile = false;
    const u64 nTicks = CounterRead () - nStart;
    TFileCount *p = FileCount (pFile);
    p->nWriteTicks += nTicks;
    p->nWrites++;
    p->nWriteBytes += nBytes;
#if OKAPIA_PROFILE_IO
    IoNote ('w', pFile, nOffset, nBytes, nTicks);
#endif
    return Result;
}

static u64 s_nSeekSectors;

extern "C" FRESULT __wrap_f_lseek (FIL *pFile, FSIZE_t nOffset)
{
    const u64 nStart = CounterRead ();
    s_nSeekSectors = 0;
    s_bInSeek = s_bInFile = true;
    const FRESULT Result = __real_f_lseek (pFile, nOffset);
    s_bInSeek = s_bInFile = false;
    TFileCount *p = FileCount (pFile);
    p->nSeekTicks += CounterRead () - nStart;
    p->nSeeks++;
    p->nSeekSectors += s_nSeekSectors;
    return Result;
}

extern "C" int __wrap_disk_read (unsigned char nDrive, unsigned char *pBuffer, unsigned long nSector, unsigned nCount)
{
    const u64 nStart = CounterRead ();
    const int nResult = __real_disk_read (nDrive, pBuffer, nSector, nCount);
    s_DiskRead.nTicks += CounterRead () - nStart;
    s_DiskRead.nCalls++;
    s_DiskRead.nSectors += nCount;
    if (s_bInSeek)
    {
        s_nSeekSectors += nCount;
    }
    if (!s_bInFile)
    {
        s_nOtherCalls++;
        s_nOtherSectors += nCount;
    }
    return nResult;
}

extern "C" int __wrap_disk_write (unsigned char nDrive, const unsigned char *pBuffer, unsigned long nSector, unsigned nCount)
{
    const u64 nStart = CounterRead ();
    const int nResult = __real_disk_write (nDrive, pBuffer, nSector, nCount);
    s_DiskWrite.nTicks += CounterRead () - nStart;
    s_DiskWrite.nCalls++;
    s_DiskWrite.nSectors += nCount;
    return nResult;
}

static inline u32 PmuRead (unsigned i)
{
    u64 n;
    switch (i)
    {
    case 0: asm volatile ("mrs %0, pmevcntr0_el0" : "=r" (n)); break;
    case 1: asm volatile ("mrs %0, pmevcntr1_el0" : "=r" (n)); break;
    case 2: asm volatile ("mrs %0, pmevcntr2_el0" : "=r" (n)); break;
    case 3: asm volatile ("mrs %0, pmevcntr3_el0" : "=r" (n)); break;
    case 4: asm volatile ("mrs %0, pmevcntr4_el0" : "=r" (n)); break;
    default: asm volatile ("mrs %0, pmevcntr5_el0" : "=r" (n)); break;
    }
    return (u32) n;
}

static inline u64 PmuCycles (void)
{
    u64 n;
    asm volatile ("mrs %0, pmccntr_el0" : "=r" (n));
    return n;
}

static void PmuAccumulate (void)
{
    for (unsigned i = 0; i < s_nPmuEvents; i++)
    {
        const u32 n = PmuRead (i);
        s_PmuTotal[i] += (u32) (n - s_PmuLast[i]);
        s_PmuLast[i] = n;
    }
    const u64 nCycles = PmuCycles ();
    s_nPmuCycles += nCycles - s_nPmuCyclesLast;
    s_nPmuCyclesLast = nCycles;
}

static void PmuStart (void)
{
    u64 nPMCR;
    asm volatile ("mrs %0, pmcr_el0" : "=r" (nPMCR));
    const unsigned nCounters = (unsigned) (nPMCR >> 11) & 0x1f;
    s_nPmuEvents = nCounters < PMU_EVENTS ? nCounters : PMU_EVENTS;
    for (unsigned i = 0; i < s_nPmuEvents; i++)
    {
        // Event, counted at EL1 and EL0, not at EL2 (filter bits clear)
        asm volatile ("msr pmselr_el0, %0; isb; msr pmxevtyper_el0, %1" :: "r" ((u64) i), "r" ((u64) s_PmuEvent[i]));
    }
    asm volatile ("msr pmccfiltr_el0, xzr");
    const u64 nEnable = (1ULL << 31) | ((1ULL << s_nPmuEvents) - 1);
    asm volatile ("msr pmcntenset_el0, %0" :: "r" (nEnable));
    asm volatile ("msr pmcr_el0, %0; isb" :: "r" ((u64) (1 | 2 | 4)));     // E, reset the events, reset the cycles
    for (unsigned i = 0; i < s_nPmuEvents; i++)
    {
        s_PmuLast[i] = PmuRead (i);
    }
    s_nPmuCyclesLast = PmuCycles ();
}

/*
 *  The FIQ: at most a few hundred cycles, nothing but this file's own memory
 *
 *  ELR_EL1 and SPSR_EL1 are still the interrupted code's: Circle's FIQ stub
 *  saves the general registers and the vector ones and calls here, taking no
 *  other exception on the way (exceptionstub64.S, FIQStub). The timer's line
 *  is level-sensitive and the stub reads no IAR: moving the compare value into
 *  the future is what lowers it. The GIC may still show it for a few cycles
 *  after that, so an FIQ whose timer condition is not met (ISTATUS clear) was
 *  that echo and counts nothing.
 */
extern "C" void ProfileFIQEntry (void *);

// The FIQ handler Circle calls is this stub: at its entry sp is still where
// FIQStub left it, with x0 at [sp], the pairs x1/x2 to x29/x30 above, so the
// interrupted x30 is at [sp, #248] (exceptionstub64.S; the vector registers,
// saved first, are above them). It passes that on and branches to the body.
asm (".text\n"
     ".global ProfileFIQEntry\n"
     ".type ProfileFIQEntry, %function\n"
     "ProfileFIQEntry:\n"
     "    hint #34\n"                  // bti c: reached by blr; a NOP on the Cortex-A72
     "    ldr x1, [sp, #248]\n"
     "    b ProfileFIQBody\n");

static void CountPair (u64 nPC, u64 nLR)
{
    unsigned i = (unsigned) ((((nPC >> 2) ^ (nLR << 7)) * 0x9E3779B97F4A7C15ULL) >> (64 - PAIR_BITS));
    for (unsigned n = 0; n < PROBES; n++, i = (i + 1) & (PAIRS - 1))
    {
        TPair *pPair = &s_pPairs[i];
        if (pPair->nPC == nPC && pPair->nLR == nLR)
        {
            pPair->nCount++;
            return;
        }
        if (pPair->nCount == 0)
        {
            pPair->nPC = nPC;
            pPair->nLR = nLR;
            pPair->nCount = 1;
            return;
        }
    }
    s_nPairsDropped++;
}

extern "C" void ProfileFIQBody (void *, u64 nLR)
{
    if ((ControlRead () & 5) != 5)     // ISTATUS and ENABLE: a timer stopped by a dump says nothing
    {
        s_nSpurious++;
        return;
    }

    u64 nPC, nSPSR;
    asm volatile ("mrs %0, elr_el1" : "=r" (nPC));
    asm volatile ("mrs %0, spsr_el1" : "=r" (nSPSR));

    s_nSamples++;
    PmuAccumulate ();
    if (nSPSR & (1 << 7))
    {
        s_nMasked++;
    }
    for (unsigned w = 0; w < WATCHED; w++)
    {
        if (nPC - s_Watch[w] < WINDOW)
        {
            CountPair (nPC, nLR);
            break;
        }
    }

    unsigned i = (unsigned) (((nPC >> 2) * 0x9E3779B97F4A7C15ULL) >> (64 - SLOT_BITS));
    unsigned n;
    for (n = 0; n < PROBES; n++, i = (i + 1) & (SLOTS - 1))
    {
        TSlot *pSlot = &s_pSlots[i];
        if (pSlot->nPC == nPC)
        {
            pSlot->nCount++;
            break;
        }
        if (pSlot->nCount == 0)
        {
            pSlot->nPC = nPC;
            pSlot->nCount = 1;
            break;
        }
    }
    if (n == PROBES)
    {
        s_nDropped++;
    }

    // The next compare value, a whole number of periods from the first, so
    // that the rate stays exact; periods already gone are counted, not caught up
    s_nNext += s_nPeriod;
    const u64 nNow = CounterRead ();
    if ((s64) (s_nNext - nNow) <= 0)
    {
        const u64 nBehind = (nNow - s_nNext) / s_nPeriod + 1;
        s_nLate += (u32) nBehind;
        s_nNext += nBehind * s_nPeriod;
    }
    CompareWrite (s_nNext);
}

static void Arm (void)
{
    s_nSince = CounterRead ();
    s_nNext = s_nSince + s_nPeriod;
    CompareWrite (s_nNext);
    ControlWrite (1);                   // ENABLE, IMASK clear
    s_bRunning = true;
}

static void Stop (void)
{
    ControlWrite (0);
    s_bRunning = false;
}

void ProfileStart (void)
{
    static bool s_bTried;
    if (s_bTried)
    {
        return;                         // once per power-on: the FIQ is the board's, not a start's
    }
    s_bTried = true;

    // Without Circle's ARM stub, CInterruptSystem::EnableFIQ panics; better to
    // say so and run without the profiler than to stop the board
    u32 * volatile pMagic = (u32 * volatile) ARMSTUB_FIQ_MAGIC_ADDR;     // Circle's own idiom (interruptgic.cpp)
    if (*pMagic != ARMSTUB_FIQ_MAGIC)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "OKAPIA_PROFILE: no ARM stub with FIQ (config.txt's armstub=); not started");
        return;
    }

    u64 nFrequency;
    asm volatile ("mrs %0, cntfrq_el0" : "=r" (nFrequency));
    s_nPeriod = nFrequency / OKAPIA_PROFILE;

    s_pSlots    = new TSlot[SLOTS];
    s_pSorted   = new u64[SLOTS];
    s_pPerfmap  = new char[PERFMAP_BYTES];
    s_pMapIndex = new TMapLine[MAP_SLOTS];
    s_pPairs    = new TPair[PAIRS];
    if (s_pSlots == 0 || s_pSorted == 0 || s_pPerfmap == 0 || s_pMapIndex == 0 || s_pPairs == 0
        || s_nPeriod == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "OKAPIA_PROFILE: no memory for the tables; not started");
        return;
    }
    memset (s_pSlots, 0, SLOTS * sizeof (TSlot));
    memset (s_pMapIndex, 0, MAP_SLOTS * sizeof (TMapLine));
    memset (s_pPairs, 0, PAIRS * sizeof (TPair));
    s_Watch[0] = (u64) (uintptr) &memcmp;
    s_Watch[1] = (u64) (uintptr) &memcpy;
    s_Watch[2] = (u64) (uintptr) &memmove;
    s_Watch[3] = (u64) (uintptr) &memset;

    // The PowerPC translator reads its switches from the environment at its
    // first start, which is after this (patch 0061)
    setenv ("PPC_JIT_PERFMAP", PERFMAP_NAME, 1);

    PmuStart ();
    CInterruptSystem::Get ()->ConnectFIQ (GIC_PPI (11), ProfileFIQEntry, 0);
    Arm ();
    CLogger::Get ()->Write (FROM, LogNotice, "Sampling core 0 at %u Hz (virtual timer as FIQ, %u slots, %u MB of perf map)",
                            (unsigned) OKAPIA_PROFILE, SLOTS, (unsigned) (PERFMAP_BYTES >> 20));
}

/*
 *  The perf map, kept in memory
 *
 *  The translator writes through a stdio stream, line buffered (patch 0061);
 *  fopencookie() gives it one whose writes land here. A line is cut at '\n'
 *  and kept unless the same text is already held: the address range and the
 *  guest PC make the line, so a block translated again at the same place is
 *  the same line, before or after a flush, and names the same code.
 */
static u64 LineHash (const char *pLine, size_t nLength)
{
    u64 nHash = 0xCBF29CE484222325ULL;  // FNV-1a
    for (size_t i = 0; i < nLength; i++)
    {
        nHash = (nHash ^ (u8) pLine[i]) * 0x100000001B3ULL;
    }
    return nHash | 1;                   // 0 marks a free slot
}

static void MapKeep (const char *pLine, size_t nLength)
{
    s_nMapLines++;
    if (nLength > 0 && pLine[0] == '#')
    {
        if (s_nMapBytes + nLength + 1 <= PERFMAP_BYTES)   // "# flush": every one kept, they mark time
        {
            memcpy (s_pPerfmap + s_nMapBytes, pLine, nLength);
            s_pPerfmap[s_nMapBytes + nLength] = '\n';
            s_nMapBytes += nLength + 1;
        }
        return;
    }
    const u64 nHash = LineHash (pLine, nLength);
    TMapLine *pFree = 0;
    unsigned i = (unsigned) (nHash >> (64 - MAP_BITS));
    for (unsigned n = 0; n < MAP_PROBES; n++, i = (i + 1) & (MAP_SLOTS - 1))
    {
        TMapLine *pSlot = &s_pMapIndex[i];
        if (pSlot->nHash == 0)
        {
            pFree = pSlot;
            break;
        }
        if (pSlot->nHash == nHash && memcmp (s_pPerfmap + pSlot->nOffset, pLine, nLength) == 0
            && s_pPerfmap[pSlot->nOffset + nLength] == '\n')
        {
            pSlot->nCount++;
            return;
        }
    }
    if (s_nMapBytes + nLength + 1 > PERFMAP_BYTES)
    {
        return;                         // full: the report says so
    }
    if (pFree != 0)
    {
        pFree->nHash = nHash;
        pFree->nOffset = (u32) s_nMapBytes;
        pFree->nCount = 1;
    }
    memcpy (s_pPerfmap + s_nMapBytes, pLine, nLength);
    s_pPerfmap[s_nMapBytes + nLength] = '\n';
    s_nMapBytes += nLength + 1;
    s_nMapDistinct++;
}

static ssize_t MapWrite (void *, const char *pBuffer, size_t nSize)
{
    for (size_t i = 0; i < nSize; i++)
    {
        const char c = pBuffer[i];
        if (c == '\n')
        {
            MapKeep (s_MapPending, s_nMapPending);
            s_nMapPending = 0;
        }
        else if (s_nMapPending < sizeof s_MapPending)
        {
            s_MapPending[s_nMapPending++] = c;
        }
    }
    return (ssize_t) nSize;
}

extern "C" FILE *__real_fopen (const char *pName, const char *pMode);
extern "C" FILE *__wrap_fopen (const char *pName, const char *pMode)
{
    if (pName == 0 || strcmp (pName, PERFMAP_NAME) != 0)
    {
        return __real_fopen (pName, pMode);
    }
    if (s_pPerfmap == 0 || s_pPerfmapFile != 0)
    {
        return 0;                       // the translator opens it once, at its first start
    }
    cookie_io_functions_t Functions = { 0, MapWrite, 0, 0 };
    s_pPerfmapFile = fopencookie (0, "w", Functions);
    return s_pPerfmapFile;
}

// The times a held line was written, from its offset
static u32 MapCount (const char *pLine, size_t nLength)
{
    const u64 nHash = LineHash (pLine, nLength);
    unsigned i = (unsigned) (nHash >> (64 - MAP_BITS));
    for (unsigned n = 0; n < MAP_PROBES; n++, i = (i + 1) & (MAP_SLOTS - 1))
    {
        const TMapLine *pSlot = &s_pMapIndex[i];
        if (pSlot->nHash == 0)
        {
            break;
        }
        if (pSlot->nHash == nHash && pSlot->nOffset == (u32) (pLine - s_pPerfmap))
        {
            return pSlot->nCount;
        }
    }
    return 1;
}

/*
 *  The report
 *
 *  OKAPIA-PROFILE BEGIN <why> hz=… seconds=… samples=… masked=… dropped=… late=… spurious=…
 *                       perfmap=<bytes>[+full] maplines=<written> mapdistinct=<kept>
 *  S <address> <count>           one an address that was sampled
 *  L <address> <x30> <count>     a sample in a string function, with its caller
 *  M <perf map line>[\t#<n>]     the map's lines that a sample fell in, and every "# flush";
 *                                #<n> when the translator wrote the line n times, and every
 *                                line written REPEATS times or more, sampled or not
 *  OKAPIA-PROFILE END
 *
 *  Written straight to the serial port, not through the logger, whose lines
 *  are timed and whose ring is 16 KB. At 115200 baud the report of a whole
 *  bench takes about half a minute.
 */
static CDevice *s_pSerial;
static char     s_Line[512];

static void Put (const char *pFormat, ...)
{
    va_list Args;
    va_start (Args, pFormat);
    int n = vsnprintf (s_Line, sizeof s_Line, pFormat, Args);
    va_end (Args);
    if (n > 0)
    {
        s_pSerial->Write (s_Line, (size_t) n < sizeof s_Line ? (size_t) n : sizeof s_Line - 1);
    }
}

static int CompareAddress (const void *p1, const void *p2)
{
    const u64 n1 = *(const u64 *) p1, n2 = *(const u64 *) p2;
    return n1 < n2 ? -1 : n1 > n2;
}

// Whether a sampled address lies in [nStart, nStart + nSize)
static bool Sampled (unsigned nSorted, u64 nStart, u64 nSize)
{
    unsigned nLow = 0, nHigh = nSorted;
    while (nLow < nHigh)
    {
        const unsigned nMid = (nLow + nHigh) / 2;
        if (s_pSorted[nMid] < nStart)
        {
            nLow = nMid + 1;
        }
        else
        {
            nHigh = nMid;
        }
    }
    return nLow < nSorted && s_pSorted[nLow] - nStart < nSize;
}

void ProfileDump (const char *pWhy)
{
    if (s_pSlots == 0)
    {
        return;
    }
    const bool bWasRunning = s_bRunning;
    Stop ();
    const u64 nElapsed = CounterRead () - s_nSince;
    u64 nFrequency;
    asm volatile ("mrs %0, cntfrq_el0" : "=r" (nFrequency));

    BoardSerialReplay ();               // opens the port if the preferences had it shut
    s_pSerial = CLogger::Get ()->GetTarget ();
    if (s_pSerial == 0)
    {
        return;
    }

    size_t nMap = 0;
    if (s_pPerfmapFile != 0)
    {
        fflush (s_pPerfmapFile);
        nMap = s_nMapBytes;
    }

    Put ("\nOKAPIA-PROFILE BEGIN %s hz=%u seconds=%u.%03u samples=%u masked=%u dropped=%u late=%u spurious=%u perfmap=%u%s"
         " maplines=%u mapdistinct=%u pairsdropped=%u\n",
         pWhy, (unsigned) OKAPIA_PROFILE, (unsigned) (nElapsed / nFrequency),
         (unsigned) (nElapsed % nFrequency * 1000 / nFrequency),
         s_nSamples, s_nMasked, s_nDropped, s_nLate, s_nSpurious, (unsigned) nMap,
         nMap + 600 >= PERFMAP_BYTES ? "+full" : "", s_nMapLines, s_nMapDistinct, s_nPairsDropped);

    PmuAccumulate ();
    Put ("P cycles=%lu", (unsigned long) s_nPmuCycles);
    for (unsigned i = 0; i < s_nPmuEvents; i++)
    {
        Put (" %s=%lu", s_PmuName[i], (unsigned long) s_PmuTotal[i]);
    }
    Put (" rdcalls=%lu rdsectors=%lu rdms=%lu wrcalls=%lu wrsectors=%lu wrms=%lu\n",
         (unsigned long) s_DiskRead.nCalls, (unsigned long) s_DiskRead.nSectors,
         (unsigned long) (s_DiskRead.nTicks * 1000 / nFrequency),
         (unsigned long) s_DiskWrite.nCalls, (unsigned long) s_DiskWrite.nSectors,
         (unsigned long) (s_DiskWrite.nTicks * 1000 / nFrequency));
    Put ("F reads outside files: calls=%lu sectors=%lu\n", (unsigned long) s_nOtherCalls, (unsigned long) s_nOtherSectors);
    for (unsigned i = 0; i <= FILE_SLOTS; i++)
    {
        const TFileCount &f = s_Files[i];
        if (f.nReads + f.nWrites + f.nSeeks != 0)
        {
            Put ("F size=%lu%s reads=%lu rdbytes=%lu rdms=%lu writes=%lu wrbytes=%lu wrms=%lu seeks=%lu seekms=%lu seeksectors=%lu\n",
                 (unsigned long) f.nSize, i == FILE_SLOTS ? "+others" : "",
                 (unsigned long) f.nReads, (unsigned long) f.nReadBytes, (unsigned long) (f.nReadTicks * 1000 / nFrequency),
                 (unsigned long) f.nWrites, (unsigned long) f.nWriteBytes, (unsigned long) (f.nWriteTicks * 1000 / nFrequency),
                 (unsigned long) f.nSeeks, (unsigned long) (f.nSeekTicks * 1000 / nFrequency), (unsigned long) f.nSeekSectors);
        }
    }

#if OKAPIA_PROFILE_IO
    // I <r|w> <file size> <offset> <bytes> <microseconds> <application>
    Put ("I entries=%u dropped=%u\n", s_nIo, s_nIoDropped);
    for (unsigned i = 0; i < s_nIo; i++)
    {
        const TIoEntry &e = s_Io[i];
        Put ("I %c %lu %lu %u %u %s\n", e.cKind, (unsigned long) e.nFileSize, (unsigned long) e.nOffset,
             e.nBytes, e.nMicros, e.App[0] != '\0' ? e.App : "-");
    }
    s_nIo = s_nIoDropped = 0;
#endif

    unsigned nSorted = 0;
    for (unsigned i = 0; i < SLOTS; i++)
    {
        if (s_pSlots[i].nCount != 0)
        {
            Put ("S %lx %u\n", (unsigned long) s_pSlots[i].nPC, s_pSlots[i].nCount);
            s_pSorted[nSorted++] = s_pSlots[i].nPC;
        }
    }
    qsort (s_pSorted, nSorted, sizeof (u64), CompareAddress);
    for (unsigned i = 0; i < PAIRS; i++)
    {
        if (s_pPairs[i].nCount != 0)
        {
            Put ("L %lx %lx %u\n", (unsigned long) s_pPairs[i].nPC, (unsigned long) s_pPairs[i].nLR,
                 s_pPairs[i].nCount);
        }
    }

    // The map's lines are "<start> <size> <name>" in hex, and "# flush"
    for (char *pLine = s_pPerfmap; pLine < s_pPerfmap + nMap; )
    {
        char *pEnd = (char *) memchr (pLine, '\n', s_pPerfmap + nMap - pLine);
        const size_t nLength = pEnd != 0 ? (size_t) (pEnd - pLine) : (size_t) (s_pPerfmap + nMap - pLine);
        bool bSend = pLine[0] == '#';
        u32 nCount = 1;
        if (!bSend)
        {
            char *pAfter;
            const u64 nStart = strtoull (pLine, &pAfter, 16);
            const u64 nSize  = strtoull (pAfter, 0, 16);
            nCount = MapCount (pLine, nLength);
            bSend = nCount >= REPEATS || Sampled (nSorted, nStart, nSize);
        }
        if (bSend)
        {
            s_pSerial->Write ("M ", 2);
            s_pSerial->Write (pLine, nLength);
            if (nCount > 1)
            {
                Put ("\t#%u", nCount);
            }
            s_pSerial->Write ("\n", 1);
        }
        pLine += nLength + 1;
    }
    Put ("OKAPIA-PROFILE END\n");

    memset (s_pSlots, 0, SLOTS * sizeof (TSlot));
    memset (s_pPairs, 0, PAIRS * sizeof (TPair));
    PmuAccumulate ();                   // the report's own time goes to no one
    memset (s_PmuTotal, 0, sizeof s_PmuTotal);
    memset (&s_DiskRead, 0, sizeof s_DiskRead);
    memset (&s_DiskWrite, 0, sizeof s_DiskWrite);
    memset (s_Files, 0, sizeof s_Files);
    s_nOtherCalls = s_nOtherSectors = 0;
    s_nPmuCycles = 0;
    s_nPairsDropped = 0;
    s_nSamples = s_nMasked = s_nDropped = s_nLate = s_nSpurious = 0;
    if (bWasRunning)
    {
        Arm ();
    }
}


// The guest wrote to the shared folder: OkapiaBench writes its results file
// after each test, so the report since the last mark is that test's. The
// written text, its first line made one word, names the report.
void ProfileMark (const void *pText, size_t nLength)
{
    static char s_Why[96];
    const char *p = (const char *) pText;
    size_t n = 0;
    while (n < nLength && n < sizeof s_Why - 1 && p[n] != '\r' && p[n] != '\n')
    {
        s_Why[n] = p[n] > ' ' && p[n] < 0x7f ? p[n] : '_';
        n++;
    }
    s_Why[n] = 0;
    ProfileDump (n != 0 ? s_Why : "write");
}

#endif

#endif
