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
            unsigned s_nClockNum, s_nClockDen;     // PROBE_CLOCK (guest_clock.cpp)
            GuestClockScale (&s_nClockNum, &s_nClockDen);
            unsigned nWanted = (unsigned)
                ((u64) ppc_check_ticks_quantum * TARGET_USEC * s_nClockDen / s_nClockNum / GuestClockSpeed () / nPer);   // fast start: the seam keeps up with guest time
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

#ifdef OKAPIA_HOSTED
/*
 *  PROBE: the stall sampler. kill -USR1 <pid> while the Macintosh is frozen: the
 *  seam dumps the registers once (PowerPC back chain, and the 68k state when the
 *  ROM's emulator runs: 68k PC in r24, D0-D7 in r8-r15, A0-A6 in r16-r22, A7 in
 *  r1), then takes STALL_SAMPLES samples, about three seconds, and prints the
 *  PowerPC and 68k PCs it saw most. Everything goes to stderr, the session's log.
 */
#include <signal.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xlowmem.h"
extern bool ppc_probe_regs (uint32 *pGPR, uint32 *pPC, uint32 *pLR, uint32 *pCTR);   // sheepshaver_glue.cpp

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

// PROBE_TRAPS: Process Manager, event and Apple Event traps as the 68k emulator dispatches them (a block
// starting in the dispatch table's A-line entries, ROM+0x4b0000 + 8 x (trap & 0xfff)), with the host time
void ProbeTrapAt (uint32 nPC, const uint32 *r)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("PROBE_TRAPS") != 0;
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
    const unsigned nLen = ReadMacInt8 (0x910) < 32 ? ReadMacInt8 (0x910) : 31;
    for (unsigned i = 0; i < nLen; i++) { const char c = (char) ReadMacInt8 (0x911 + i); Name[i] = c >= 32 && c < 127 ? c : '?'; }
    Name[nLen] = 0;
    const uint32 a7 = r[1];
    fprintf (stderr, "PROBE TRAP %llu us %04x d0 %08x sp %04x %08x %08x from %08x \"%s\"\n",
             (unsigned long long) CTimer::GetClockTicks64 (), nTrap, r[8], (unsigned) ReadMacInt16 (a7),
             ReadMacInt32 (a7), ReadMacInt32 (a7 + 4), r[24], Name);
    // PROBE_TRAPDUMP=file: at the 2000th call with a zero long at a7 (the JIT's busy loop), the 68k registers,
    // the stack and the code around every A6-chain return address, as "addr: word..." lines
    static int s_nZero;
    extern bool g_bProbeNative;
    if (ReadMacInt32 (a7) == 0 && (t == 0xa970) && ++s_nZero == 2000 && (g_bProbeNative = true))
        if (const char *pFile = getenv ("PROBE_TRAPDUMP"))
            if (FILE *f = fopen (pFile, "w"))
            {
                fprintf (f, "# \"%s\" 68k pc %08x d0-d7", Name, r[24]);
                for (int i = 8; i < 16; i++) fprintf (f, " %08x", r[i]);
                fprintf (f, " a0-a7");
                for (int i = 16; i < 23; i++) fprintf (f, " %08x", r[i]);
                fprintf (f, " %08x\n", r[1]);
                auto Dump = [f] (uint32 nFrom, uint32 nLen) {
                    for (uint32 a = nFrom & ~15u; a < nFrom + nLen; a += 16)
                    {
                        if (!StallReadable (a, 16)) continue;
                        fprintf (f, "%08x:", a);
                        for (uint32 k = 0; k < 16; k += 2) fprintf (f, " %04x", (unsigned) ReadMacInt16 (a + k));
                        fprintf (f, "\n");
                    }
                };
                Dump (a7, 0x200);
                Dump (r[24] - 0x100, 0x200);
                uint32 a6 = r[22];
                for (unsigned i = 0; i < 16 && (a6 & 1) == 0 && StallReadable (a6, 8); i++)
                {
                    const uint32 nRet = ReadMacInt32 (a6 + 4);
                    fprintf (f, "# a6 %08x return %08x\n", a6, nRet);
                    Dump (a6, 0x40);
                    Dump (nRet - 0x200, 0x240);
                    const uint32 nNext = ReadMacInt32 (a6);
                    if (nNext <= a6) break;
                    a6 = nNext;
                }
                fclose (f);
                fprintf (stderr, "PROBE TRAPDUMP written to %s\n", pFile);
            }
}

// PROBE: the current context's 68k A6 chain and PowerPC back chain, from anywhere (PROBE_WATCH_APNAME)
void ProbeChains (const char *pWhy)
{
    uint32 r[32], nPC, nLR, nCTR;
    if (!ppc_probe_regs (r, &nPC, &nLR, &nCTR)) return;
    fprintf (stderr, "PROBE CHAIN %s: pc %08x lr %08x r1 %08x mode %u 68k pc %08x a6 %08x a7 %08x\n", pWhy, nPC, nLR, r[1],
             (unsigned) ReadMacInt32 (XLM_RUN_MODE), r[24], r[22], r[1]);
    uint32 a6 = r[22];
    for (unsigned i = 0; i < 12 && (a6 & 1) == 0 && StallReadable (a6, 8); i++)
    {
        const uint32 nRet = ReadMacInt32 (a6 + 4);
        fprintf (stderr, "PROBE CHAIN   68k a6 %08x return %08x\n", a6, nRet);
        const uint32 nNext = ReadMacInt32 (a6);
        if (nNext <= a6) break;
        a6 = nNext;
    }
    uint32 nSP = r[1];
    for (unsigned i = 0; i < 12 && StallReadable (nSP, 12) && (nSP & 3) == 0; i++)
    {
        fprintf (stderr, "PROBE CHAIN   ppc sp %08x saved lr %08x\n", nSP, ReadMacInt32 (nSP + 8));
        const uint32 nNext = ReadMacInt32 (nSP);
        if (nNext <= nSP) break;
        nSP = nNext;
    }
}

static void StallDump (void)
{
    uint32 r[32], nPC, nLR, nCTR;
    if (!ppc_probe_regs (r, &nPC, &nLR, &nCTR)) return;
    char Name[33] = "";
    const unsigned nLen = ReadMacInt8 (0x910) < 32 ? ReadMacInt8 (0x910) : 31;
    for (unsigned i = 0; i < nLen; i++) { const char c = (char) ReadMacInt8 (0x911 + i); Name[i] = c >= 32 && c < 127 ? c : '?'; }
    Name[nLen] = 0;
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
 *  PROBE_DIV0: the 68k zero-divide trap ("an error of type 4"). A stub in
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
    if (s_nDiv0Stub == 0)
    {
        if (getenv ("PROBE_DIV0") == 0 || ReadMacInt32 (0x14) == 0) return;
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
        fprintf (stderr, "PROBE DIV0: zero-divide trap at %08x\n", b);
    }
    const uint32 nVector = ReadMacInt32 (0x14);
    if (nVector != s_nDiv0Stub && nVector != 0)
    {
        WriteMacInt32 (s_nDiv0Stub + DIV0_CHAIN, nVector);
        WriteMacInt32 (0x14, s_nDiv0Stub);
        fprintf (stderr, "PROBE DIV0: vector 5 was %08x, the trap put in front (Ticks %u)\n", nVector,
                 (unsigned) ReadMacInt32 (0x16a));
    }
    const uint32 nCount = ReadMacInt32 (s_nDiv0Stub + DIV0_COUNT);
    if (nCount == s_nDiv0Seen) return;
    s_nDiv0Seen = nCount;
    const uint32 f = s_nDiv0Stub + DIV0_FRAME;
    const uint32 nPC = ReadMacInt32 (f + 2), nAt = ReadMacInt32 (f + 8);
    char Name[33] = "";
    const unsigned nLen = ReadMacInt8 (0x910) < 32 ? ReadMacInt8 (0x910) : 31;
    for (unsigned i = 0; i < nLen; i++) { const char c = (char) ReadMacInt8 (0x911 + i); Name[i] = c >= 32 && c < 127 ? c : '?'; }
    Name[nLen] = 0;
    fprintf (stderr, "PROBE DIV0 #%u: zero divide, pc %08x, instruction at %08x, sr %04x, format/vector %04x, "
             "CurApName \"%s\", Ticks %u\n", nCount, nPC, nAt, ReadMacInt16 (f), ReadMacInt16 (f + 6), Name,
             (unsigned) ReadMacInt32 (0x16a));
    StallWords ("DIV0 code at instruction-32", nAt - 32, 40, 2);
}

/*
 *  PROBE_TIMEDBRA=n: hold the four SetupTimeK constants (TimeDBRA $D00, TimeSCCDBRA $D02,
 *  TimeSCSIDBRA $B24, TimeRAMDBRA $CEA) at n. Upstream fakes them at 100 on the NK1
 *  route, the NK2 route leaves them at 0; the .ENET driver times 4 x TimeDBRA DBRAs
 *  with the Time Manager and divides by the elapsed microseconds, which is 0 then.
 */
static void TimeDbraVisit (void)
{
    static int s_nWanted = -1;
    if (s_nWanted < 0)
    {
        const char *p = getenv ("PROBE_TIMEDBRA");
        s_nWanted = p != 0 ? atoi (p) : 0;
    }
    if (s_nWanted == 0) return;
    static const uint32 Addr[] = { 0xd00, 0xd02, 0xb24, 0xcea };
    for (unsigned i = 0; i < 4; i++)
    {
        const unsigned nWas = ReadMacInt16 (Addr[i]);
        if (nWas == (unsigned) s_nWanted) continue;
        WriteMacInt16 (Addr[i], s_nWanted);
        fprintf (stderr, "PROBE TIMEDBRA: $%03x was %u, now %d (Ticks %u)\n", (unsigned) Addr[i], nWas,
                 s_nWanted, (unsigned) ReadMacInt32 (0x16a));
    }
}

/*
 *  PROBE_HLE: _OSDispatch (the Process Manager) seen from the host, whatever the CPU mode: once Ticks reach
 *  PROBE_HLE_TICKS (3000), the toolbox trap table's entry ($E00 + 4 x $8F) is pointed at a stub, an EMUL_OP
 *  then a jmp to the routine it replaced. Native callers come through Mixed Mode and the same table. Each call
 *  after PROBE_HLE_FROM ms of host time is logged; the selector is at 4(a7), after the return address.
 */
static uint32 s_nHleStub, s_nHleChain, s_nHleRet;
static void HleVisit (void)
{
    static int s_nOn = -1;
    static uint32 s_nTicks;
    if (s_nOn < 0)
    {
        s_nOn = getenv ("PROBE_HLE") != 0;
        s_nTicks = getenv ("PROBE_HLE_TICKS") ? atoi (getenv ("PROBE_HLE_TICKS")) : 3000;
    }
    if (!s_nOn || ReadMacInt32 (0x16a) < s_nTicks) return;
    const uint32 nSlot = 0xe00 + 0x8f * 4, nNow = ReadMacInt32 (nSlot);
    if (s_nHleStub == 0)
    {
        if (nNow == 0 || nNow == 0xffffffff) return;
        const uint32 b = s_nHleStub = SheepMem::ReserveProc (16);
        WriteMacInt16 (b, M68K_EMUL_OP_PROBE_HOOK);
        WriteMacInt16 (b + 2, 0x4ef9);              // jmp chain.l
        WriteMacInt32 (b + 4, s_nHleChain = nNow);
        FlushCodeCache (b, b + 16);
        const uint32 t = s_nHleRet = SheepMem::ReserveProc (16);     // the return stub: EMUL_OP, jmp saved.l
        WriteMacInt16 (t, M68K_EMUL_OP_PROBE_HOOK);
        WriteMacInt16 (t + 2, 0x4ef9);
        WriteMacInt32 (t + 4, 0);
        FlushCodeCache (t, t + 16);
        WriteMacInt32 (nSlot, b);
        fprintf (stderr, "PROBE HLE: _OSDispatch %08x hooked through %08x (Ticks %u)\n", nNow, b, (unsigned) ReadMacInt32 (0x16a));
        return;
    }
    static uint32 s_nSeen;
    if (nNow != s_nHleStub && nNow != s_nSeen)  // someone patched it after us: logged, not re-hooked (a loop otherwise)
    {
        s_nSeen = nNow;
        fprintf (stderr, "PROBE HLE: _OSDispatch's entry now %08x, not the hook\n", nNow);
    }
}

void ProbeHleHook (M68kRegisters *r)
{
    // PROBE_HLE_RET: the results of Mac OS Install's GetProcessInformation ($3A) and $12 calls, through a
    // return address redirected to a second stub; one pending call at a time, told apart from a nested entry
    // by its a7 (above the entry's)
    static uint32 s_nRetA7, s_nRetSel, s_nRetPtr;
    static bool s_bRet = getenv ("PROBE_HLE_RET") != 0;
    static bool s_bQuiet = getenv ("PROBE_HLE_QUIET") != 0;
    static bool s_bOnly3a = getenv ("PROBE_HLE_ONLY3A") != 0;
    if (s_nRetA7 && r->a[7] > s_nRetA7 && r->a[7] <= s_nRetA7 + 32)
    {
        // PROBE_HLE_FAKEACTIVE: an 'adkp' process (the Installer Engine) reported with processActiveTime 1, not 0
        static bool s_bFake = getenv ("PROBE_HLE_FAKEACTIVE") != 0;
        if (s_bFake && s_nRetSel == 0x3a && ReadMacInt32 (s_nRetPtr + 0x14) == 0x61646b70 && ReadMacInt32 (s_nRetPtr + 0x34) == 0)
        {
            static unsigned s_nFaked;
            WriteMacInt32 (s_nRetPtr + 0x34, 1);
            if (s_nFaked++ == 0) fprintf (stderr, "PROBE HLE FAKEACTIVE: the Engine's processActiveTime 0 reported as 1\n");
        }
        // PROBE_HLE_FINDACT: where the Process Manager keeps a process's active time. Every guest RAM long equal to
        // the active time Mac OS Install reads for itself ('chsk'), narrowed at each new value; once one is left, its
        // writes are watched (probe_watch_addr, PROBE_WATCH set) and the block around it dumped
        static bool s_bFind = getenv ("PROBE_HLE_FINDACT") != 0;
        if (s_bFind && s_nRetSel == 0x3a && ReadMacInt32 (s_nRetPtr + 0x14) == 0x6368736b)
        {
            enum { MAX_CAND = 1 << 16 };
            static uint32 s_Cand[MAX_CAND], s_nCand, s_nLastVal;
            static int s_nState;            // 0 none, 1 narrowing, 2 found
            const uint32 v = ReadMacInt32 (s_nRetPtr + 0x34);
            if (s_nState == 0 && v > 0x100)
            {
                s_nCand = 0;
                for (uint32 a = RAMBase; a < RAMBase + RAMSize && s_nCand < MAX_CAND; a += 2)
                    if (ReadMacInt32 (a) == v) s_Cand[s_nCand++] = a;
                if (s_nCand < MAX_CAND) { s_nState = 1; s_nLastVal = v; }
                fprintf (stderr, "PROBE HLE FINDACT: %u candidates for %08x\n", s_nCand, v);
            }
            else if (s_nState == 1 && v != s_nLastVal)
            {
                unsigned n = 0;
                for (unsigned i = 0; i < s_nCand; i++) if (ReadMacInt32 (s_Cand[i]) == v) s_Cand[n++] = s_Cand[i];
                s_nCand = n; s_nLastVal = v;
                fprintf (stderr, "PROBE HLE FINDACT: %u candidates for %08x\n", n, v);
                if (n <= 4) for (unsigned i = 0; i < n; i++)
                {
                    const uint32 c = s_Cand[i];
                    fprintf (stderr, "PROBE HLE FINDACT: at %08x, around it:\n", c);
                    for (uint32 a = (c & ~15u) - 0x100; a < (c & ~15u) + 0x100; a += 16)
                        fprintf (stderr, "  %08x: %08x %08x %08x %08x\n", a, ReadMacInt32 (a), ReadMacInt32 (a + 4), ReadMacInt32 (a + 8), ReadMacInt32 (a + 12));
                }
                if (n == 1)
                {
                    extern uint32 probe_watch_addr;
                    probe_watch_addr = s_Cand[0];
                    setenv ("PROBE_WATCH", "5a5a5a5a", 0);
                    s_nState = 2;
                }
                if (n == 0) s_nState = 0;
            }
        }
        if (s_bQuiet) { s_nRetA7 = 0; return; }
        fprintf (stderr, "PROBE HLE %llu us return sel %02x d0 %08x (a7) %04x rec", (unsigned long long) CTimer::GetClockTicks64 (),
                 s_nRetSel, r->d[0], ReadMacInt16 (r->a[7]));
        for (unsigned k = 0; k < (s_nRetSel == 0x3a ? 60u : 16u); k += 4) fprintf (stderr, " %08x", ReadMacInt32 (s_nRetPtr + k));
        fprintf (stderr, "\n");
        s_nRetA7 = 0;
        return;
    }
    // PROBE_HLE_SLOW=ms: every _OSDispatch call by "Installer Engine" costs that much host time (a slow Engine)
    static int s_nSlow = getenv ("PROBE_HLE_SLOW") ? atoi (getenv ("PROBE_HLE_SLOW")) : 0;
    if (s_nSlow && ReadMacInt8 (0x910) == 16 && ReadMacInt8 (0x911) == 'I' && ReadMacInt8 (0x91b) == 'E') usleep (s_nSlow * 1000);
    static uint32 s_nFrom = getenv ("PROBE_HLE_FROM") ? atoi (getenv ("PROBE_HLE_FROM")) : 140000;
    const uint64 nUs = CTimer::GetClockTicks64 ();
    static uint32 s_nUntil = getenv ("PROBE_HLE_UNTIL") ? atoi (getenv ("PROBE_HLE_UNTIL")) : 0;
    static bool s_bAll = getenv ("PROBE_HLE_ALL") != 0;
    if (nUs / 1000 < s_nFrom || (s_nUntil && nUs / 1000 >= s_nUntil)) return;
    const uint32 a7 = r->a[7];
    const unsigned nSel = ReadMacInt16 (a7 + 4);
    static unsigned s_nPrinted;
    if ((!s_bAll && (nSel == 0x37 || nSel == 0x3d || nSel == 0x39 || nSel == 0x3a)) || (!s_bQuiet && s_nPrinted++ >= 200000)) return;
    char Name[33];
    const unsigned nLen = ReadMacInt8 (0x910) < 32 ? ReadMacInt8 (0x910) : 31;
    for (unsigned i = 0; i < nLen; i++) { const char c = (char) ReadMacInt8 (0x911 + i); Name[i] = c >= 32 && c < 127 ? c : '?'; }
    Name[nLen] = 0;
    if (s_bRet && s_nRetA7 == 0 && s_nHleRet && (nSel == 0x3a || (nSel == 0x12 && !s_bOnly3a)) && nLen == 14 && Name[0] == 'M' && Name[7] == 'I')
    {
        s_nRetA7 = a7; s_nRetSel = nSel;
        s_nRetPtr = nSel == 0x3a ? ReadMacInt32 (a7 + 6) : ReadMacInt32 (a7 + 8);
        WriteMacInt32 (s_nHleRet + 4, ReadMacInt32 (a7));
        FlushCodeCache (s_nHleRet, s_nHleRet + 16);
        WriteMacInt32 (a7, s_nHleRet);
    }
    if (s_bQuiet) return;
    fprintf (stderr, "PROBE HLE %llu us sel %02x ret %08x args %08x %08x %08x %08x %08x %08x \"%s\" d0 %08x a0 %08x",
             (unsigned long long) nUs, nSel, ReadMacInt32 (a7), ReadMacInt32 (a7 + 6), ReadMacInt32 (a7 + 10),
             ReadMacInt32 (a7 + 14), ReadMacInt32 (a7 + 18), ReadMacInt32 (a7 + 22), ReadMacInt32 (a7 + 26), Name,
             r->d[0], r->a[0]);
    if (nSel == 0x3a || nSel == 0x3b || nSel == 0x3d || nSel == 0x38)     // the PSN(s) passed by pointer
    {
        const uint32 p = ReadMacInt32 (a7 + 6), q = ReadMacInt32 (a7 + 10);
        fprintf (stderr, " p6 -> %08x %08x p10 -> %08x %08x", ReadMacInt32 (p), ReadMacInt32 (p + 4), ReadMacInt32 (q), ReadMacInt32 (q + 4));
    }
    if (nSel == 0x34)       // PostHighLevelEvent(theEvent, receiverID, refcon, buff, len, options)
    {
        const uint32 e = ReadMacInt32 (a7 + 26), id = ReadMacInt32 (a7 + 22);
        fprintf (stderr, " event what %u msg %08x where %08x receiver %08x %08x options %08x len %u",
                 ReadMacInt16 (e), ReadMacInt32 (e + 2), ReadMacInt32 (e + 10), ReadMacInt32 (id), ReadMacInt32 (id + 4),
                 ReadMacInt32 (a7 + 6), ReadMacInt32 (a7 + 10));
    }
    if (nSel == 0x3c)       // WakeUpProcess(psn)
    {
        const uint32 p = ReadMacInt32 (a7 + 6);
        fprintf (stderr, " psn %08x %08x", ReadMacInt32 (p), ReadMacInt32 (p + 4));
    }
    fprintf (stderr, "\n");
}

static void StallVisit (void)
{
    HleVisit ();
    TimeDbraVisit ();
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
    if (!ppc_probe_regs (r, &nPC, &nLR, &nCTR)) return;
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

// PROBE_APNAMES: every change of CurApName ($910), with the host time: the Process Manager's switches
static void ApNameVisit (void)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("PROBE_APNAMES") != 0;
    if (!s_nOn) return;
    static char s_Last[33];
    static unsigned s_nPrinted;
    char Name[33];
    const unsigned nLen = ReadMacInt8 (0x910) < 32 ? ReadMacInt8 (0x910) : 31;
    for (unsigned i = 0; i < nLen; i++) { const char c = (char) ReadMacInt8 (0x911 + i); Name[i] = c >= 32 && c < 127 ? c : '?'; }
    Name[nLen] = 0;
    if (strcmp (Name, s_Last) == 0 || s_nPrinted >= 20000) return;
    strcpy (s_Last, Name);
    s_nPrinted++;
    fprintf (stderr, "PROBE APNAME %llu ms Ticks %u \"%s\"\n", (unsigned long long) (CTimer::GetClockTicks64 () / 1000),
             (unsigned) ReadMacInt32 (0x16a), Name);
}

// PROBE_NATIVE: once the trap dump has fired, the PowerPC state at each seam while "Mac OS Install" runs
// outside the 68k emulator: pc, lr and the back chain's saved LRs (PROBE NAT lines, 3000 at most);
// PROBE_NATDUMP=lo-hi,...: those guest ranges dumped as "addr: word..." lines (PROBE NATDUMP) at the first sample
bool g_bProbeNative;
static void ProbeNativeSample (void)
{
    static unsigned s_nSamples;
    if (!g_bProbeNative || s_nSamples >= 3000) return;
    if (ReadMacInt8 (0x910) != 14 || ReadMacInt8 (0x911) != 'M' || ReadMacInt8 (0x918) != 'I') return;  // "Mac OS Install"
    uint32 r[32], nPC, nLR, nCTR;
    if (!ppc_probe_regs (r, &nPC, &nLR, &nCTR)) return;
    if (s_nSamples == 0)
        if (const char *e = getenv ("PROBE_NATDUMP"))
        {
            char b[512]; strncpy (b, e, 511); b[511] = 0;
            for (char *t = strtok (b, ","); t; t = strtok (0, ","))
            {
                const uint32 lo = strtoul (t, 0, 16); const char *d = strchr (t, '-'); const uint32 hi = d ? strtoul (d + 1, 0, 16) : lo + 0x100;
                for (uint32 a = lo & ~15u; a < hi; a += 16)
                {
                    if (!StallReadable (a, 16)) continue;
                    fprintf (stderr, "PROBE NATDUMP %08x:", a);
                    for (uint32 k = 0; k < 16; k += 2) fprintf (stderr, " %04x", (unsigned) ReadMacInt16 (a + k));
                    fprintf (stderr, "\n");
                }
            }
        }
    s_nSamples++;
    fprintf (stderr, "PROBE NAT %u pc %08x lr %08x ctr %08x r1 %08x r3 %08x r24 %08x mode %u chain", s_nSamples, nPC, nLR, nCTR, r[1], r[3], r[24],
             (unsigned) ReadMacInt32 (XLM_RUN_MODE));
    uint32 sp = r[1];
    for (unsigned i = 0; i < 10 && (sp & 3) == 0 && StallReadable (sp, 12); i++)
    {
        const uint32 nNext = ReadMacInt32 (sp);
        if (nNext <= sp || !StallReadable (nNext, 12)) break;
        fprintf (stderr, " %08x", ReadMacInt32 (nNext + 8));
        sp = nNext;
    }
    fprintf (stderr, "\n");
}

// PROBE_PULSE=1: one line a host second, cheap enough not to move a speed-dependent race: guest time, Ticks, the
// current application, seams run, OS event queue length, and the Process Manager's front process serial number
static void ProbePulse (void)
{
    static int s_nOn = -1;
    if (s_nOn < 0) s_nOn = getenv ("PROBE_PULSE") != 0;
    if (!s_nOn) return;
    static unsigned s_nSeams, s_nLast, s_nTicksWas;
    s_nSeams++;
    const unsigned nNow = CTimer::GetClockTicks ();
    if (s_nLast != 0 && nNow - s_nLast < 1000000) return;
    s_nLast = nNow;
    char Name[32]; unsigned nLen = ReadMacInt8 (0x910); if (nLen > 31) nLen = 31;
    for (unsigned i = 0; i < nLen; i++) { const char c = ReadMacInt8 (0x911 + i); Name[i] = c >= 32 && c < 127 ? c : '?'; }
    Name[nLen] = 0;
    unsigned nEvents = 0;
    for (uint32 q = ReadMacInt32 (0x14a + 2); q != 0 && q < 0x40000000 && nEvents < 64; q = ReadMacInt32 (q)) nEvents++;  // EventQueue.qHead
    const unsigned nTicks = ReadMacInt32 (0x16a);
    fprintf (stderr, "PULSE host %u.%03u guest %llu.%03llu Ticks %u (+%u) app \"%s\" seams %u events %u\n",
             nNow / 1000000, nNow / 1000 % 1000, (unsigned long long) (GuestClockUsec () / 1000000),
             (unsigned long long) (GuestClockUsec () / 1000 % 1000), nTicks, nTicks - s_nTicksWas, Name, s_nSeams, nEvents);
    s_nTicksWas = nTicks; s_nSeams = 0;
}

void powerpc_check_ticks (void)
{
    ProbeNativeSample ();
    ProbePulse ();
    s_nVisits++;
    ApNameVisit ();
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
#ifdef OKAPIA_HOSTED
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
