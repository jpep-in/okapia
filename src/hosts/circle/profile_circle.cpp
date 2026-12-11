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
    s_nPairsDropped = 0;
    s_nSamples = s_nMasked = s_nDropped = s_nLate = s_nSpurious = 0;
    if (bWasRunning)
    {
        Arm ();
    }
}

#endif

#endif
