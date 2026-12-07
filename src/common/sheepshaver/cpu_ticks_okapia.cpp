/*
 * cpu_ticks_okapia.cpp — the PowerPC engine's periodic seam.
 *
 * The 68k engine gets one for free: uae_cpu counts opcodes and calls
 * cpu_do_check_ticks() when the counter wraps. kpx_cpu has nothing of the kind,
 * because every host it was written for had a thread to spare — SheepShaver's
 * tick, its PRAM writer and its input all live in one, beside the emulator.
 *
 * Okapia has none. Its 60 Hz tick is a Circle timer interrupt on core 0, where
 * blocking on the SD card is not allowed, and the interpreter on the other core
 * never returns until the Macintosh stops. So without a seam inside the loop
 * there is no moment at all in which this engine may write to the card — which
 * is why the PowerPC Macintosh had no PRAM persistence before this file
 * existed, and why its input reached adb.cpp from the wrong core.
 *
 * patches/macemu/0004 adds the call site; this is what it calls. Everything
 * here runs on the emulation core, between two PowerPC instructions.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"
#include "okapia_circle.h"
#include "guest_clock.h"
#include "okapia_diagnostics.h"
#include "hal_circle.h"

#include "cpu_emulation.h"
#include "main.h"

#define FROM "okapia-ppc"

// input_okapia.cpp — the USB handlers on core 0 only record; this hands the
// events to adb.cpp from the core that reads them.
extern void InputDrain (void);

// ether_okapia.cpp — polls the board's network interface, lets the Wi-Fi's
// tasks run and raises the Ethernet interrupt when a frame waits.
extern void EtherPoll (void);
extern void ClockPoll (void);     // clock_circle.cpp, shared

// xpram_okapia.cpp — compares the Mac's parameter RAM with what is on the card
// and writes when they differ. The 68k engine is told the moment it changes
// (emul_op_hook_okapia.cpp); SheepShaver's ROM has no equivalent opcode, so
// here it is polled — 256 bytes, at the rate below.
extern void XPRAMWatchdog (void);

// One PRAM comparison every this many visits. The drain has to be prompt; the
// watchdog only has to beat the next power cut, and a memcmp on the emulation
// core is not free.
static const unsigned PRAM_EVERY = 64;

// sheepshaver_glue.cpp (patches/macemu/0027): the PowerPC translator's
// counters as one line; false when it does not run
extern bool ppc_jit_report (char *pBuf, size_t nSize);

static unsigned s_nVisits;
static unsigned s_nLastReport;

#ifdef OKAPIA_PPC_PROFILE
/*
 *  The PowerPC profile (docs/notes/research/jit-ppc.md, Instruments): where the
 *  CPU is at each visit of the seam, about 1,000 times a second. The classes
 *  are what a translator has to serve: the ROM's 68k emulator (its code from
 *  ROMBase + 0x460000, its dispatch table of 65,536 entries of 8 bytes from
 *  + 0x480000, rom_patches.cpp), the rest of the ROM, and RAM, where System and
 *  applications run native code; then the run mode SheepShaver keeps in
 *  XLM_RUN_MODE, and nested execute() calls. Reported with perfreport, as a
 *  share of the visits since the last report. Build flag only: on the desktop
 *  PPCEXTRA=-DOKAPIA_PPC_PROFILE.
 */
#include "xlowmem.h"
extern bool ppc_sample (uint32 *pPC, uint32 *pR24, int *pDepth);   // patches/macemu/0026
extern bool ppc_regs_use (uint64 *pCounts);                         // the same, with PPC_PROFILE_REGS_USE

enum { ProfEmuCode, ProfEmuTable, ProfRom, ProfRam, ProfOther, ProfModeNative, ProfModeEmulOp,
       ProfNested, ProfCount };
static unsigned s_nProf[ProfCount];
static unsigned s_nProfSamples;

static void ProfileSample (void)
{
    uint32 nPC, nR24;
    int nDepth;
    if (!ppc_sample (&nPC, &nR24, &nDepth))
    {
        return;
    }
    s_nProfSamples++;
    const uint32 nRom = nPC - ROMBase;
    if (nRom >= 0x460000 && nRom < 0x480000)        s_nProf[ProfEmuCode]++;
    else if (nRom >= 0x480000 && nRom < 0x500000)   s_nProf[ProfEmuTable]++;
    else if (nRom < ROM_AREA_SIZE)                  s_nProf[ProfRom]++;
    else if (nPC - RAMBase < RAMSize)               s_nProf[ProfRam]++;
    else                                            s_nProf[ProfOther]++;
    const uint32 nMode = ReadMacInt32 (XLM_RUN_MODE);
    if (nMode == MODE_NATIVE)       s_nProf[ProfModeNative]++;
    else if (nMode == MODE_EMUL_OP) s_nProf[ProfModeEmulOp]++;
    if (nDepth > 1)                 s_nProf[ProfNested]++;
}

static void ProfileReport (void)
{
    const unsigned n = s_nProfSamples ? s_nProfSamples : 1;
    #define PCT(i) (unsigned) ((s_nProf[i] * 100ULL + n / 2) / n)
    CLogger::Get ()->Write (FROM, LogNotice,
                            "profile: %u samples; 68k emulator %u%% + dispatch table %u%%, "
                            "other ROM %u%%, RAM %u%%, elsewhere %u%%; mode native %u%%, "
                            "EmulOp %u%%; nested %u%%",
                            s_nProfSamples, PCT (ProfEmuCode), PCT (ProfEmuTable), PCT (ProfRom),
                            PCT (ProfRam), PCT (ProfOther), PCT (ProfModeNative),
                            PCT (ProfModeEmulOp), PCT (ProfNested));
    #undef PCT
    memset (s_nProf, 0, sizeof s_nProf);
    s_nProfSamples = 0;

    // Which GPRs the window used, most first, with their share of all GPR
    // operands: the translator's pinned set is drawn from this. Only when the
    // build counts them (PPCEXTRA=-DPPC_PROFILE_REGS_USE=1 as well).
    uint64 nCount[32];
    if (!ppc_regs_use (nCount))
    {
        return;
    }
    uint64 nTotal = 0;
    unsigned nOrder[32];
    for (unsigned i = 0; i < 32; i++)
    {
        nTotal += nCount[i];
        nOrder[i] = i;
    }
    for (unsigned i = 1; i < 32; i++)          // 32 entries: an insertion sort
    {
        const unsigned k = nOrder[i];
        unsigned j = i;
        for (; j > 0 && nCount[nOrder[j - 1]] < nCount[k]; j--)
        {
            nOrder[j] = nOrder[j - 1];
        }
        nOrder[j] = k;
    }
    char Line[256];
    unsigned nLen = 0;
    uint64 nCum = 0;
    for (unsigned i = 0; i < 16 && nTotal != 0; i++)
    {
        nCum += nCount[nOrder[i]];
        nLen += snprintf (Line + nLen, sizeof Line - nLen, " r%u %u%%", nOrder[i],
                          (unsigned) ((nCount[nOrder[i]] * 100 + nTotal / 2) / nTotal));
    }
    CLogger::Get ()->Write (FROM, LogNotice, "registers:%s (16 = %u%% of GPR operands)", Line,
                            (unsigned) (nTotal ? (nCum * 100 + nTotal / 2) / nTotal : 0));
}
#endif

// The lifetime average hid the whole problem once: 87 Hz over a run whose last
// window was 116. What the pointer is given is the rate now, not the average.
static unsigned s_nVisitsAtReport;

/*
 *  The seam's own cadence, measured rather than assumed
 *
 *  PPC_CHECK_TICKS is a count of interpreted instructions, and a count of
 *  instructions is a rate only on a machine whose speed never varies. This
 *  one's does: at the fixed 50000 the seam was measured at 87 Hz averaged over
 *  a run and 116 Hz over its last window, so the pointer reached the Macintosh
 *  at a rate that followed what the Macintosh happened to be doing.
 *
 *  patches/macemu/0004 therefore compares against this variable rather than the
 *  constant, and the constant becomes its starting value. The arithmetic below
 *  is the 68k engine's, deliberately unchanged (cpu_ticks_okapia.cpp): the two
 *  seams have the same job and there is no reason for them to drift apart.
 *
 *  A kilohertz for the same reason as there: a USB mouse reports at about
 *  100 Hz, and a drain that is not comfortably faster than its input merges
 *  reports. It costs less here than on the 68k, since this engine hands the
 *  Macintosh a position rather than a delta and a merged report is only late,
 *  never wrong -- but late is what a pointer is judged on.
 */
uint32 ppc_check_ticks_quantum = PPC_CHECK_TICKS;

static const unsigned TARGET_USEC     = 1000;
static const unsigned QUANTUM_MIN     = 2000;
static const unsigned QUANTUM_MAX     = 4000000;
static const unsigned CALIBRATE_EVERY = 64;     // visits

static unsigned s_nSinceCalibration;
static unsigned s_nCalibratedAt;

static void Recalibrate (void)
{
    if (++s_nSinceCalibration < CALIBRATE_EVERY)
    {
        return;
    }

    const unsigned nNow = CTimer::GetClockTicks ();
    if (s_nCalibratedAt != 0)
    {
        const unsigned nPer = (nNow - s_nCalibratedAt) / s_nSinceCalibration;
        if (nPer != 0)
        {
            // Proportional and damped: the interpreter's speed changes with
            // what the guest is running, and a quantum that chases every
            // window oscillates instead of settling.
            // Fast start: the seam keeps up with guest time
#if OKAPIA_DIAGNOSTICS
            unsigned nClockNum, nClockDen;      // OKAPIA_DIAG_CLOCK (guest_clock.cpp)
            GuestClockScale (&nClockNum, &nClockDen);
            unsigned nWanted = (unsigned)
                ((u64) ppc_check_ticks_quantum * TARGET_USEC * nClockDen / nClockNum / GuestClockSpeed () / nPer);
#else
            unsigned nWanted = (unsigned)
                ((u64) ppc_check_ticks_quantum * TARGET_USEC / GuestClockSpeed () / nPer);
#endif
            nWanted = (ppc_check_ticks_quantum + nWanted) / 2;
            if (nWanted < QUANTUM_MIN) nWanted = QUANTUM_MIN;
            if (nWanted > QUANTUM_MAX) nWanted = QUANTUM_MAX;
            ppc_check_ticks_quantum = nWanted;
        }
    }
    s_nCalibratedAt = nNow;
    s_nSinceCalibration = 0;
}

/*
 *  mac_encoding_okapia.cpp asks before running 68k code on the guest. This
 *  engine never lets it: SheepShaver's 68k is the Toolbox's, reached through a
 *  nanokernel, and re-entering it from inside an ExtFS callback is not a thing
 *  upstream ever does here. Answering no costs the Japanese-System check and
 *  leaves the MacRoman conversion, which is the right guess on this hardware.
 */
bool MacIsExecuting (void)
{
    return false;
}

#if OKAPIA_DIAGNOSTICS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// CurApName ($910), printable, at most 31 characters
static void CurApName (char *pName)
{
    const unsigned nLen = ReadMacInt8 (0x910) < 32 ? ReadMacInt8 (0x910) : 31;
    for (unsigned i = 0; i < nLen; i++)
    {
        const char c = (char) ReadMacInt8 (0x911 + i);
        pName[i] = c >= 32 && c < 127 ? c : '?';
    }
    pName[nLen] = 0;
}
#endif

#if OKAPIA_DIAGNOSTICS && defined (OKAPIA_HOSTED)
/*
 *  The stall sampler. kill -USR1 <pid> while the Macintosh is frozen: the
 *  seam dumps the registers once (PowerPC back chain, and the 68k state when the
 *  ROM's emulator runs: 68k PC in r24, D0-D7 in r8-r15, A0-A6 in r16-r22, A7 in
 *  r1), then takes STALL_SAMPLES samples, about three seconds, and prints the
 *  PowerPC and 68k PCs it saw most. Everything goes to stderr, the session's log.
 */
#include <signal.h>
#include <unistd.h>
#include "xlowmem.h"
extern bool ppc_sample_regs (uint32 *pGPR, uint32 *pPC, uint32 *pLR, uint32 *pCTR);   // sheepshaver_glue.cpp

static const unsigned STALL_SAMPLES = 3000;
static volatile sig_atomic_t s_bStallAsked;
static bool s_bStallHandler;
static unsigned s_nStallLeft, s_nStallPPC, s_nStall68k, s_nStallRound;
static uint32 s_StallPPC[STALL_SAMPLES], s_Stall68k[STALL_SAMPLES];

enum { STALL_CTX = 64 };
static struct { uint32 r[32]; uint32 nPC; } s_Ctx[STALL_CTX];
static unsigned s_nCtx;
static void Stall68k (const uint32 *r);

static void StallSignal (int) { s_bStallAsked = 1; }

static bool StallReadable (uint32 nAddr, uint32 nLen)
{
    return (nAddr - RAMBase < RAMSize && nAddr - RAMBase + nLen <= RAMSize)
        || (nAddr - ROMBase < ROM_AREA_SIZE && nAddr - ROMBase + nLen <= ROM_AREA_SIZE);
}

static void StallWords (const char *pWhat, uint32 nFrom, unsigned nCount, unsigned nSize)
{
    fprintf (stderr, "STALL %s %08x:", pWhat, nFrom);
    for (unsigned i = 0; i < nCount; i++)
    {
        const uint32 a = nFrom + i * nSize;
        if (!StallReadable (a, nSize)) { fprintf (stderr, " --"); continue; }
        fprintf (stderr, nSize == 4 ? " %08x" : " %04x", nSize == 4 ? ReadMacInt32 (a) : ReadMacInt16 (a));
    }
    fprintf (stderr, "\n");
}

static const char *StallWhere (uint32 nPC)
{
    const uint32 nRom = nPC - ROMBase;
    if (nRom >= 0x460000 && nRom < 0x500000) return "68k emulator";
    if (nRom < ROM_AREA_SIZE)                return "ROM";
    if (nPC - RAMBase < RAMSize)             return "RAM";
    return "elsewhere";
}

// The 68k state the ROM's emulator holds in PowerPC registers.
static void Stall68k (const uint32 *r)
{
    fprintf (stderr, "STALL 68k pc %08x d0-d7 %08x %08x %08x %08x %08x %08x %08x %08x\n", r[24],
             r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
    fprintf (stderr, "STALL 68k a0-a7 %08x %08x %08x %08x %08x %08x %08x %08x\n",
             r[16], r[17], r[18], r[19], r[20], r[21], r[22], r[1]);
    StallWords ("68k code at pc-16", r[24] - 16, 24, 2);
    StallWords ("68k stack", r[1], 32, 4);
    StallWords ("68k at a0", r[16], 16, 4);
    StallWords ("68k at a4", r[20], 16, 4);
    fprintf (stderr, "STALL 68k sr high byte %02x (r25)\n", (unsigned) r[25] & 0xff);
    // The A6 chain: each frame's return address, and the code before it
    uint32 a6 = r[22];
    for (unsigned i = 0; i < 24 && (a6 & 1) == 0 && StallReadable (a6, 8); i++)
    {
        const uint32 nRet = ReadMacInt32 (a6 + 4);
        fprintf (stderr, "STALL 68k frame %2u a6 %08x return %08x\n", i, a6, nRet);
        if ((nRet & 1) == 0 && StallReadable (nRet - 8, 8)) StallWords ("68k call before", nRet - 8, 4, 2);
        const uint32 nNext = ReadMacInt32 (a6);
        if (nNext <= a6) break;
        a6 = nNext;
    }
}

// The window list (WindowList, $9D6): kind, visible, hilited, structure box, update box, title
static void StallWindows (void)
{
    uint32 w = ReadMacInt32 (0x9d6);
    for (unsigned i = 0; i < 16 && w != 0 && StallReadable (w, 0x9c); i++)
    {
        char Title[64] = "";
        const uint32 h = ReadMacInt32 (w + 0x86);
        if (h != 0 && StallReadable (h, 4))
        {
            const uint32 t = ReadMacInt32 (h);
            if (t != 0 && StallReadable (t, 64))
            {
                const unsigned n = ReadMacInt8 (t) < 63 ? ReadMacInt8 (t) : 63;
                for (unsigned k = 0; k < n; k++) { const char c = (char) ReadMacInt8 (t + 1 + k); Title[k] = c >= 32 && c < 127 ? c : '?'; }
                Title[n] = 0;
            }
        }
        int16 Box[2][4] = {{0}};
        for (unsigned j = 0; j < 2; j++)
        {
            const uint32 rh = ReadMacInt32 (w + (j == 0 ? 0x72 : 0x7a));
            if (rh == 0 || !StallReadable (rh, 4)) continue;
            const uint32 rp = ReadMacInt32 (rh);
            if (rp == 0 || !StallReadable (rp, 10)) continue;
            for (unsigned k = 0; k < 4; k++) Box[j][k] = (int16) ReadMacInt16 (rp + 2 + 2 * k);
        }
        fprintf (stderr, "STALL window %08x kind %d visible %u hilited %u struct %d,%d,%d,%d update %d,%d,%d,%d \"%s\"\n", w,
                 (int16) ReadMacInt16 (w + 0x6c), ReadMacInt8 (w + 0x6e), ReadMacInt8 (w + 0x6f),
                 Box[0][0], Box[0][1], Box[0][2], Box[0][3], Box[1][0], Box[1][1], Box[1][2], Box[1][3], Title);
        w = ReadMacInt32 (w + 0x90);
    }
}

// OKAPIA_DIAG_TRAPS: Process Manager, event and Apple Event traps as the 68k emulator dispatches them (a block
// starting in the dispatch table's A-line entries, ROM+0x4b0000 + 8 x (trap & 0xfff)), with the host time
void DiagTrapAt (uint32 nPC, const uint32 *r)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("OKAPIA_DIAG_TRAPS") != 0;
    if (!s_nOn) return;
    if (nPC - ROMBase - 0x460000 >= 0xa0000) return;		// in the 68k emulator: r24 is the 68k PC
    static uint32 s_nLast;
    const uint32 nAt = r[24] & ~1u;
    if (nAt == s_nLast || nAt < 0x1000) return;
    s_nLast = nAt;
    const unsigned nTrap = ReadMacInt16 (nAt);
    if ((nTrap & 0xf000) != 0xa000) return;
    const unsigned t = nTrap & 0xf9ff;		// the auto-pop and flag bits off
    if (t != 0xa88f && t != 0xa860 && t != 0xa970 && t != 0xa816 && t != 0xa971 && t != 0xa8fd) return;
    static unsigned s_nPrinted;
    if (s_nPrinted++ >= 400000) return;
    char Name[33];
    CurApName (Name);
    const uint32 a7 = r[1];
    fprintf (stderr, "DIAG TRAP %llu us %04x d0 %08x sp %04x %08x %08x from %08x \"%s\"\n",
             (unsigned long long) CTimer::GetClockTicks64 (), nTrap, r[8], (unsigned) ReadMacInt16 (a7),
             ReadMacInt32 (a7), ReadMacInt32 (a7 + 4), r[24], Name);
}

// The current context's 68k A6 chain and PowerPC back chain, from anywhere (OKAPIA_DIAG_WATCH_APNAME)
void DiagChains (const char *pWhy)
{
    uint32 r[32], nPC, nLR, nCTR;
    if (!ppc_sample_regs (r, &nPC, &nLR, &nCTR)) return;
    fprintf (stderr, "DIAG CHAIN %s: pc %08x lr %08x r1 %08x mode %u 68k pc %08x a6 %08x a7 %08x\n", pWhy, nPC, nLR, r[1],
             (unsigned) ReadMacInt32 (XLM_RUN_MODE), r[24], r[22], r[1]);
    uint32 a6 = r[22];
    for (unsigned i = 0; i < 12 && (a6 & 1) == 0 && StallReadable (a6, 8); i++)
    {
        const uint32 nRet = ReadMacInt32 (a6 + 4);
        fprintf (stderr, "DIAG CHAIN   68k a6 %08x return %08x\n", a6, nRet);
        const uint32 nNext = ReadMacInt32 (a6);
        if (nNext <= a6) break;
        a6 = nNext;
    }
    uint32 nSP = r[1];
    for (unsigned i = 0; i < 12 && StallReadable (nSP, 12) && (nSP & 3) == 0; i++)
    {
        fprintf (stderr, "DIAG CHAIN   ppc sp %08x saved lr %08x\n", nSP, ReadMacInt32 (nSP + 8));
        const uint32 nNext = ReadMacInt32 (nSP);
        if (nNext <= nSP) break;
        nSP = nNext;
    }
}

static void StallDump (void)
{
    uint32 r[32], nPC, nLR, nCTR;
    if (!ppc_sample_regs (r, &nPC, &nLR, &nCTR)) return;
    char Name[33];
    CurApName (Name);
    fprintf (stderr, "STALL round %u: Ticks %u, CurApName \"%s\", run mode %u, ROM at %08x\n", s_nStallRound,
             (unsigned) ReadMacInt32 (0x16a), Name, (unsigned) ReadMacInt32 (XLM_RUN_MODE), (unsigned) ROMBase);
    fprintf (stderr, "STALL pc %08x (%s, ROM+%x) lr %08x ctr %08x\n", nPC, StallWhere (nPC), nPC - ROMBase, nLR, nCTR);
    fprintf (stderr, "STALL timing words: TimeDBRA %u TimeSCCDB %u TimeSCSIDB %u TimeVIADB %u\n", (unsigned) ReadMacInt16 (0xd00),
             (unsigned) ReadMacInt16 (0xd02), (unsigned) ReadMacInt16 (0xb24), (unsigned) ReadMacInt16 (0xcea));
    for (unsigned i = 0; i < 32; i += 8)
    {
        fprintf (stderr, "STALL r%-2u %08x %08x %08x %08x %08x %08x %08x %08x\n", i,
                 r[i], r[i + 1], r[i + 2], r[i + 3], r[i + 4], r[i + 5], r[i + 6], r[i + 7]);
    }
    StallWords ("code at pc-32", nPC - 32, 16, 4);
    uint32 nSP = r[1];
    for (unsigned i = 0; i < 16 && StallReadable (nSP, 12) && (nSP & 3) == 0; i++)
    {
        fprintf (stderr, "STALL frame %2u sp %08x saved lr %08x\n", i, nSP, ReadMacInt32 (nSP + 8));
        const uint32 nNext = ReadMacInt32 (nSP);
        if (nNext <= nSP) break;
        nSP = nNext;
    }
    if (nPC - ROMBase >= 0x460000 && nPC - ROMBase < 0x500000) Stall68k (r);
    StallWindows ();
}

static int StallCompare (const void *a, const void *b)
{
    const uint32 x = *(const uint32 *) a, y = *(const uint32 *) b;
    return x < y ? -1 : x > y;
}

static void StallTop (const char *pWhat, uint32 *pPC, unsigned n, bool b68k = false)
{
    qsort (pPC, n, sizeof *pPC, StallCompare);
    fprintf (stderr, "STALL %s: %u samples\n", pWhat, n);
    for (unsigned nShown = 0; nShown < 20; nShown++)     // the 20 most frequent, by repeated scan
    {
        unsigned nBest = 0, nBestAt = 0;
        for (unsigned i = 0; i < n; )
        {
            unsigned j = i;
            while (j < n && pPC[j] == pPC[i]) j++;
            if (j - i > nBest) { nBest = j - i; nBestAt = i; }
            i = j;
        }
        if (nBest == 0) break;
        const uint32 nAt = pPC[nBestAt];
        fprintf (stderr, "STALL   %08x %5u (%s, ROM+%x)\n", nAt, nBest, StallWhere (nAt), nAt - ROMBase);
        for (unsigned i = 0; b68k && nShown < 3 && i < s_nCtx; i++)
        {
            if (s_Ctx[i].r[24] != nAt) continue;
            fprintf (stderr, "STALL 68k context of %08x (PowerPC pc %08x):\n", nAt, s_Ctx[i].nPC);
            Stall68k (s_Ctx[i].r);
            StallWords ("68k code at pc-48", nAt - 48, 48, 2);
        }
        for (unsigned i = nBestAt; i < nBestAt + nBest; i++) pPC[i] = 0;   // 0 sorts first and is skipped below
        qsort (pPC, n, sizeof *pPC, StallCompare);
        unsigned nZero = 0;
        while (nZero < n && pPC[nZero] == 0) nZero++;
        pPC += nZero; n -= nZero;
    }
}

/*
 *  OKAPIA_DIAG_DIV0: the 68k zero-divide trap ("an error of type 4"). A stub in
 *  SheepMem takes vector 5 (low memory 0x14), records the exception frame and
 *  jumps on to the handler it replaced; the seam re-installs it whenever the
 *  System puts its own handler there, and logs each new divide with the
 *  faulting code. A format $2 frame: SR at 0, PC at 2, format/vector at 6,
 *  the faulting instruction's address at 8.
 */
#include "thunks.h"
#include "emul_op.h"
static uint32 s_nDiv0Stub, s_nDiv0Seen;
enum { DIV0_FRAME = 0x40, DIV0_COUNT = 0x50, DIV0_CHAIN = 0x54, DIV0_SIZE = 0x60 };

static void Div0Visit (void)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("OKAPIA_DIAG_DIV0") != 0;
    if (!s_nOn) return;
    if (s_nDiv0Stub == 0)
    {
        if (ReadMacInt32 (0x14) == 0) return;
        const uint32 b = s_nDiv0Stub = SheepMem::ReserveProc (DIV0_SIZE);
        Mac_memset (b, 0, DIV0_SIZE);
        uint32 p = b;
        for (unsigned k = 0; k < 12; k += 4)        // move.l k(sp),frame+k.l: SR+PC, PC low+format, address
        {
            WriteMacInt16 (p, 0x23ef); WriteMacInt16 (p + 2, k); WriteMacInt32 (p + 4, b + DIV0_FRAME + k); p += 8;
        }
        WriteMacInt16 (p, 0x52b9); WriteMacInt32 (p + 2, b + DIV0_COUNT); p += 6;     // addq.l #1,count.l
        WriteMacInt16 (p, 0x2f39); WriteMacInt32 (p + 2, b + DIV0_CHAIN); p += 6;     // move.l chain.l,-(sp)
        WriteMacInt16 (p, 0x4e75);                                                    // rts: on to the old handler
        FlushCodeCache (b, b + DIV0_SIZE);
        fprintf (stderr, "DIAG DIV0: zero-divide trap at %08x\n", b);
    }
    const uint32 nVector = ReadMacInt32 (0x14);
    if (nVector != s_nDiv0Stub && nVector != 0)
    {
        WriteMacInt32 (s_nDiv0Stub + DIV0_CHAIN, nVector);
        WriteMacInt32 (0x14, s_nDiv0Stub);
        fprintf (stderr, "DIAG DIV0: vector 5 was %08x, the trap put in front (Ticks %u)\n", nVector,
                 (unsigned) ReadMacInt32 (0x16a));
    }
    const uint32 nCount = ReadMacInt32 (s_nDiv0Stub + DIV0_COUNT);
    if (nCount == s_nDiv0Seen) return;
    s_nDiv0Seen = nCount;
    const uint32 f = s_nDiv0Stub + DIV0_FRAME;
    const uint32 nPC = ReadMacInt32 (f + 2), nAt = ReadMacInt32 (f + 8);
    char Name[33];
    CurApName (Name);
    fprintf (stderr, "DIAG DIV0 #%u: zero divide, pc %08x, instruction at %08x, sr %04x, format/vector %04x, "
             "CurApName \"%s\", Ticks %u\n", nCount, nPC, nAt, ReadMacInt16 (f), ReadMacInt16 (f + 6), Name,
             (unsigned) ReadMacInt32 (0x16a));
    StallWords ("DIV0 code at instruction-32", nAt - 32, 40, 2);
}

static void StallVisit (void)
{
    Div0Visit ();
    if (!s_bStallHandler)
    {
        s_bStallHandler = true;
        signal (SIGUSR1, StallSignal);
        fprintf (stderr, "STALL sampler ready: kill -USR1 %d\n", (int) getpid ());
    }
    if (s_bStallAsked && s_nStallLeft == 0)
    {
        s_bStallAsked = 0;
        s_nStallRound++;
        StallDump ();
        s_nStallLeft = STALL_SAMPLES;
        s_nStallPPC = s_nStall68k = s_nCtx = 0;
    }
    if (s_nStallLeft == 0) return;
    uint32 r[32], nPC, nLR, nCTR;
    if (!ppc_sample_regs (r, &nPC, &nLR, &nCTR)) return;
    s_StallPPC[s_nStallPPC++] = nPC;
    if (nPC - ROMBase >= 0x460000 && nPC - ROMBase < 0x500000)
    {
        // The registers of each distinct 68k PC's first visit, so the round's end
        // can show the most frequent ones in full, not whichever came first.
        bool bNew = s_nCtx < STALL_CTX;
        for (unsigned i = 0; bNew && i < s_nCtx; i++) bNew = s_Ctx[i].r[24] != r[24];
        if (bNew) { memcpy (s_Ctx[s_nCtx].r, r, sizeof s_Ctx[0].r); s_Ctx[s_nCtx].nPC = nPC; s_nCtx++; }
        s_Stall68k[s_nStall68k++] = r[24];
    }
    if (--s_nStallLeft == 0)
    {
        StallTop ("PowerPC pc", s_StallPPC, s_nStallPPC);
        StallTop ("68k pc (while the emulator runs)", s_Stall68k, s_nStall68k, true);
        fprintf (stderr, "STALL round %u done, Ticks %u\n", s_nStallRound, (unsigned) ReadMacInt32 (0x16a));
    }
}
#endif

// main_okapia.cpp: the flight recorder's ring frozen at the first stray
extern bool g_bFlightFrozenAtStray;
extern bool ppc_flight_dump (void);
extern uint32 gStrayFirst;

#if OKAPIA_DIAGNOSTICS
// OKAPIA_DIAG_APNAMES: every change of CurApName ($910), with the host time: the Process Manager's switches
static void ApNameVisit (void)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("OKAPIA_DIAG_APNAMES") != 0;
    if (!s_nOn) return;
    static char s_Last[33];
    static unsigned s_nPrinted;
    char Name[33];
    CurApName (Name);
    if (strcmp (Name, s_Last) == 0 || s_nPrinted >= 20000) return;
    strcpy (s_Last, Name);
    s_nPrinted++;
    fprintf (stderr, "DIAG APNAME %llu ms Ticks %u \"%s\"\n", (unsigned long long) (CTimer::GetClockTicks64 () / 1000),
             (unsigned) ReadMacInt32 (0x16a), Name);
}

// OKAPIA_DIAG_PULSE=1: one line a host second, cheap enough not to move a speed-dependent race: guest time, Ticks, the
// current application, seams run and the OS event queue's length
static void PulseVisit (void)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("OKAPIA_DIAG_PULSE") != 0;
    if (!s_nOn) return;
    static unsigned s_nSeams, s_nLast, s_nTicksWas;
    s_nSeams++;
    const unsigned nNow = CTimer::GetClockTicks ();
    if (s_nLast != 0 && nNow - s_nLast < 1000000) return;
    s_nLast = nNow;
    char Name[33];
    CurApName (Name);
    unsigned nEvents = 0;
    for (uint32 q = ReadMacInt32 (0x14a + 2); q != 0 && q < 0x40000000 && nEvents < 64; q = ReadMacInt32 (q)) nEvents++;  // EventQueue.qHead
    const unsigned nTicks = ReadMacInt32 (0x16a);
    fprintf (stderr, "PULSE host %u.%03u guest %llu.%03llu Ticks %u (+%u) app \"%s\" seams %u events %u\n",
             nNow / 1000000, nNow / 1000 % 1000, (unsigned long long) (GuestClockUsec () / 1000000),
             (unsigned long long) (GuestClockUsec () / 1000 % 1000), nTicks, nTicks - s_nTicksWas, Name, s_nSeams, nEvents);
    s_nTicksWas = nTicks;
    s_nSeams = 0;
}
#endif

void powerpc_check_ticks (void)
{
    s_nVisits++;
#if OKAPIA_DIAGNOSTICS
    PulseVisit ();
    ApNameVisit ();
#endif
    GuestClockPoll ();      // fast start's end rules (guest_clock.cpp)

    if (g_bFlightFrozenAtStray)
    {
        g_bFlightFrozenAtStray = false;
        CLogger::Get ()->Write (FROM, LogWarning, "First stray access at %08X: flight recorder dumped",
                                (unsigned) gStrayFirst);
        ppc_flight_dump ();
    }
#ifdef OKAPIA_PPC_PROFILE
    ProfileSample ();
#endif
#if OKAPIA_DIAGNOSTICS && defined (OKAPIA_HOSTED)
    StallVisit ();
#endif

    Recalibrate ();
    InputDrain ();
    EtherPoll ();
    ClockPoll ();

    if ((s_nVisits % PRAM_EVERY) == 0)
    {
        XPRAMWatchdog ();
    }

    // PPC_CHECK_TICKS is a count of instructions, so the rate it produces
    // depends on how fast this board interprets — which is exactly the number
    // nobody can guess. Report it rather than assume it: a seam that fires
    // twice a second is not a seam, and this says so in five seconds.
    unsigned nNow = CTimer::Get ()->GetTicks () / HZ;
    if (nNow != s_nLastReport && nNow != 0 && (nNow % 5) == 0)
    {
        s_nLastReport = nNow;
        // Here and not in the tick: asking the firmware and writing the card
        // both block.
        const bool bReport = PerfReportWanted ();
        BoardWatchClock (bReport);
        if (bReport)
        {
            CLogger::Get ()->Write (FROM, LogNotice,
                                    "periodic seam: %u visits in %u s (%u Hz "
                                    "lifetime, %u Hz now), quantum %u",
                                    s_nVisits, nNow, s_nVisits / nNow,
                                    (s_nVisits - s_nVisitsAtReport) / 5,
                                    (unsigned) ppc_check_ticks_quantum);
#ifdef OKAPIA_PPC_PROFILE
            ProfileReport ();
#endif
            // The translator's counters, when it runs (patches/macemu/0027)
            char Jit[384];
            if (ppc_jit_report (Jit, sizeof Jit))
            {
                CLogger::Get ()->Write (FROM, LogNotice, "translator: %s", Jit);
            }
        }
        s_nVisitsAtReport = s_nVisits;
        BoardLogFlush ();
    }
}

#if defined (PPC_ENABLE_JIT_ARM64) && defined (__aarch64__)
/*
 *  The PowerPC translator's seam, by the clock: one function on every host
 *
 *  The interpreter reaches the seam by counting instructions; translated code
 *  retires none the loop can count, so kpx's translator calls this each time
 *  its code comes back to the loop (ppc-jit-arm64.cpp, JIT_PPC_OWN_POLL, set by
 *  both hosts' builds), and the seam runs once a millisecond of guest time.
 *
 *  The clock is the architecture's, not a host's: the translator exists only
 *  on AArch64, where the generic counter is readable at EL0 on macOS and at EL1
 *  under Circle, at the rate CNTFRQ_EL0 gives (1 GHz on an M3, 54 MHz on a
 *  Pi 4). Under a nanosecond a read, against 5 ns for mach_absolute_time, 13 for
 *  SDL_GetTicksNS and a division for Circle's CTimer: this runs millions of
 *  times a second. Compared in counter ticks, never converted.
 *
 *  After the seam, jit_polled: on the NanoKernel 2 route the loop then serves
 *  the decrementer, the Heathrow line and the sound DMA, as the interpreter's
 *  loop does at the same place. Without it a NanoKernel 2 waits for its
 *  decrementer forever (docs/notes/research/nk2-on-pi.md). There used to be two
 *  polls, kpx's on the desktop and one of Circle's; only the first had the flag.
 */
extern bool jit_polled;                     // ppc-jit-arm64.cpp (patches/macemu/0053)

static inline uint64 GenericCounter (void)
{
    uint64 nCount;
    __asm__ volatile ("mrs %0, cntvct_el0" : "=r" (nCount));
    return nCount;
}

void jit_ppc_host_poll (void)
{
    static uint64 s_nNext, s_nMillisecond;

    const uint64 nNow = GenericCounter ();
    if (nNow < s_nNext)
    {
        return;
    }
    if (s_nMillisecond == 0)
    {
        uint64 nFrequency;
        __asm__ volatile ("mrs %0, cntfrq_el0" : "=r" (nFrequency));
        s_nMillisecond = nFrequency / 1000;
    }
    // Fast start: the seam keeps up with guest time (guest_clock.cpp)
    s_nNext = nNow + s_nMillisecond / GuestClockSpeed ();
    powerpc_check_ticks ();
    jit_polled = true;
}
#endif