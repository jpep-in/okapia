/*
 * jit_ppc_circle.cpp — what the PowerPC to AArch64 translator asks of the
 * board (OKAPIA_JIT_PPC=1, experimental). The twin of jit_arm64_circle.cpp.
 *
 * The translator is upstream-shaped code in kpx_cpu (patches/macemu/0027,
 * src/cpu/jit_arm64/ppc-jit-arm64.cpp). A host with no mmap defines
 * JIT_PPC_OWN_MEMORY and supplies jit_ppc_host_alloc_code: the block both
 * translators share (ExecMemArena, execmem_circle.h), so an engine switch with
 * both on claims nothing more. The translator calls it once, at its first
 * start, and keeps it: an in-place restart forgets the translations, not the
 * memory. The other hook, jit_ppc_host_poll, is the same on every host
 * (src/common/sheepshaver/cpu_ticks_okapia.cpp).
 *
 * Compiled into the PowerPC half (PLATFORM_SRCS), so its names are renamed
 * ppc__ with the rest of that half; ExecMemArena is the shared half's.
 * Without PPC_ENABLE_JIT_ARM64 the file is empty.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifdef PPC_ENABLE_JIT_ARM64

#include "sysdeps.h"
#include "okapia_circle.h"
#include "execmem_circle.h"

#include <stdlib.h>
#include <string.h>

#define FROM "jit-ppc"

void *jit_ppc_host_alloc_code (size_t size)
{
    void *pCode = ExecMemArena (size);
    if (pCode != 0)
    {
        // The free heap after the translator's tables, which it claimed just
        // before: after an engine switch the one figure that says the arena
        // was not claimed twice
        CLogger::Get ()->Write (FROM, LogNotice, "PowerPC translator: %u KB of code at %lx, %u KB free",
                                (unsigned) (size >> 10), (unsigned long) pCode,
                                (unsigned) (CMemorySystem::Get ()->GetHeapFreeSpace (HEAP_ANY) >> 10));
    }
    return pCode;
}

// The translator reads its switches and test modes from the environment once,
// at its first start (PPC_JIT_IRQ, PPC_JIT_FLUSH, PPC_JIT_STATS...: 0027's
// header). A bare-metal kernel has none, so the build hands them over as one
// string, OKAPIA_JIT_PPC_ENV="NAME=value NAME=value", which kernel_ppc.cpp has
// set here before init_emul_ppc.
#ifdef JIT_PPC_ENV
void JitPpcPrepare (void)
{
    static bool s_bDone;
    if (s_bDone)
    {
        return;
    }
    s_bDone = true;

    static char s_Env[] = JIT_PPC_ENV;
    for (char *pSave = 0, *pItem = strtok_r (s_Env, " ", &pSave); pItem != 0;
         pItem = strtok_r (0, " ", &pSave))
    {
        char *pValue = strchr (pItem, '=');
        if (pValue == 0)
        {
            CLogger::Get ()->Write (FROM, LogWarning, "OKAPIA_JIT_PPC_ENV: \"%s\" has no value", pItem);
            continue;
        }
        *pValue++ = '\0';
        setenv (pItem, pValue, 1);
        CLogger::Get ()->Write (FROM, LogNotice, "%s=%s", pItem, pValue);
    }
}
#endif

/*
 *  JIT_PPC_SELFTEST: the translator run once on the board before the Macintosh
 *
 *  The twin of ExecMemSelfTest (execmem_circle.cpp), one level up: not a page
 *  made executable but the translator's own emission, run through the CPU the
 *  Macintosh is about to use, at the first level where translated code runs.
 *  kernel_ppc.cpp calls it between init_emul_ppc and emul_ppc; nothing has
 *  touched Mac RAM yet, and what the test writes there is put back.
 *
 *  call_macos5 runs a routine through execute() with LR at an EXEC_RETURN
 *  trampoline and gives r3 back, saving and restoring r2-r7, LR, CTR and the
 *  PC around it (sheepshaver_glue.cpp); the routine restores CR itself. Three
 *  things are checked, each by a result that comes out wrong without it:
 *
 *  - fresh emission into the arena, a chained loop (bdnz, patched into a
 *    direct branch once its target is translated), a store and a load through
 *    the fast path: sum 1..10, shifted left 4, through memory = 0x370;
 *  - a block already run, marked by an invalidation of one of its words
 *    (its first instruction rewritten into a branch): li r6,1 made li r6,2
 *    must give 0x410, not the old translation's 0x370;
 *  - re-emission over code already run (a block rewritten and translated
 *    again where it was, being the last code emitted): li r3 with three
 *    values in turn, each one returned.
 *
 *  QEMU runs stale instructions without complaint (docs/notes/research/
 *  jit-68k.md), so only a Pi makes the last two prove the cache maintenance.
 *  The counters line must move too: an unchanged one would mean the
 *  interpreter ran it.
 */
#ifdef JIT_PPC_SELFTEST

#include "cpu_emulation.h"

extern bool ppc_jit_running (void);                       // patches/macemu/0027
extern bool ppc_jit_report (char *pBuf, size_t nSize);

static inline uint32 PpcLi (unsigned d, unsigned v)  { return 0x38000000u | d << 21 | (v & 0xFFFF); }

// The loop: r3 = scratch word, r4 = count; r5 sum, r6 term, r7 CR
static const uint32 s_Loop[] =
{
    0x7CE00026,                     //  0 mfcr   r7
    0x7C8903A6,                     //  1 mtctr  r4
    0x38A00000,                     //  2 li     r5,0
    0x38C00001,                     //  3 li     r6,1      (made li r6,2)
    0x7CA53214,                     //  4 add    r5,r5,r6
    0x38C60001,                     //  5 addi   r6,r6,1
    0x4200FFF8,                     //  6 bdnz   4
    0x54A52036,                     //  7 rlwinm r5,r5,4,0,27 (slwi r5,r5,4)
    0x90A30000,                     //  8 stw    r5,0(r3)
    0x80830000,                     //  9 lwz    r4,0(r3)
    0x2C040000,                     // 10 cmpwi  r4,0
    0x7CEFF120,                     // 11 mtcrf  0xff,r7
    0x7C832378,                     // 12 mr     r3,r4
    0x4E800020,                     // 13 blr
};

static uint8 s_Saved[0x200];

void JitPpcSelfTest (void)
{
    if (!ppc_jit_running ())
    {
        CLogger::Get ()->Write (FROM, LogWarning, "self-test skipped: the translator is not running "
                                "(jitppc false, or no memory for it)");
        return;
    }

    // Halfway up Mac RAM: the Macintosh has not run, and the ROM's boot puts
    // nothing there before it does
    const uint32 nBase  = RAMBase + RAMSize / 2;
    const uint32 nLoop  = nBase;
    const uint32 nOne   = nBase + 0x80;         // li r3,v; blr
    const uint32 nTVec1 = nBase + 0x100;        // transition vectors: code, TOC
    const uint32 nTVec2 = nBase + 0x108;
    const uint32 nWord  = nBase + 0x180;
    const uint32 nEnd   = nBase + sizeof s_Saved;
    memcpy (s_Saved, Mac2HostAddr (nBase), sizeof s_Saved);

    for (unsigned i = 0; i < sizeof s_Loop / sizeof s_Loop[0]; i++)
    {
        WriteMacInt32 (nLoop + 4 * i, s_Loop[i]);
    }
    WriteMacInt32 (nOne, PpcLi (3, 0x1111));
    WriteMacInt32 (nOne + 4, 0x4E800020);
    WriteMacInt32 (nTVec1, nLoop);
    WriteMacInt32 (nTVec1 + 4, 0);
    WriteMacInt32 (nTVec2, nOne);
    WriteMacInt32 (nTVec2 + 4, 0);
    FlushCodeCache (nBase, nEnd);           // what the Mac's MakeExecutable does

    char Before[256], After[256];
    ppc_jit_report (Before, sizeof Before);
    const unsigned nHeap = (unsigned) (CMemorySystem::Get ()->GetHeapFreeSpace (HEAP_ANY) >> 10);

    const uint32 nFresh = call_macos5 (nTVec1, nWord, 10, 0, 0, 0);
    WriteMacInt32 (nLoop + 12, PpcLi (6, 2));
    FlushCodeCache (nLoop + 12, nLoop + 16);
    const uint32 nMarked = call_macos5 (nTVec1, nWord, 10, 0, 0, 0);

    uint32 Again[3];
    static const unsigned Values[3] = { 0x1111, 0x2222, 0x3333 };
    for (unsigned i = 0; i < 3; i++)
    {
        if (i != 0)
        {
            WriteMacInt32 (nOne, PpcLi (3, Values[i]));
            FlushCodeCache (nOne, nOne + 4);
        }
        Again[i] = call_macos5 (nTVec2, 0, 0, 0, 0, 0);
    }

    ppc_jit_report (After, sizeof After);
    const unsigned nHeapAfter = (unsigned) (CMemorySystem::Get ()->GetHeapFreeSpace (HEAP_ANY) >> 10);

    // Mac RAM as it was, and what was made from it marked
    memcpy (Mac2HostAddr (nBase), s_Saved, sizeof s_Saved);
    FlushCodeCache (nBase, nEnd);

    const bool bOk =    nFresh == 0x370 && nMarked == 0x410
                     && Again[0] == 0x1111 && Again[1] == 0x2222 && Again[2] == 0x3333
                     && strcmp (Before, After) != 0 && nHeap == nHeapAfter;
    CLogger::Get ()->Write (FROM, bOk ? LogNotice : LogError,
                            "self-test %s: loop %X (want 370), marked %X (want 410), "
                            "re-emitted %X %X %X (want 1111 2222 3333), counters %s, heap %u KB %s",
                            bOk ? "PASS" : "FAIL", (unsigned) nFresh, (unsigned) nMarked,
                            (unsigned) Again[0], (unsigned) Again[1], (unsigned) Again[2],
                            strcmp (Before, After) != 0 ? "moved" : "UNCHANGED (interpreted?)",
                            nHeapAfter, nHeap == nHeapAfter ? "unchanged" : "CHANGED");
    CLogger::Get ()->Write (FROM, LogNotice, "self-test %s", After);
}

#endif

#if PPC_DIAGNOSTICS
// kpx's diagnostics stamp their lines with it (diag_clock_circle.h)
extern "C" int clock_gettime (clockid_t, struct timespec *pTime)
{
    const u64 nMicros = CTimer::GetClockTicks64 ();
    pTime->tv_sec = (time_t) (nMicros / 1000000);
    pTime->tv_nsec = (long) (nMicros % 1000000) * 1000;
    return 0;
}

// The desktop's (cpu_ticks_okapia.cpp, OKAPIA_HOSTED): a trap's registers and
// the translator's chains, through signals and files a board has not. kpx
// calls them only under OKAPIA_DIAG_TRAPS or OKAPIA_DIAG_JIT_CHAINS.
void DiagTrapAt (uint32, const uint32 *)
{
    static bool s_bSaid;
    if (!s_bSaid)
    {
        s_bSaid = true;
        CLogger::Get ()->Write ("okapia-ppc", LogWarning, "DiagTrapAt: the desktop's diagnostic, not on the board");
    }
}

void DiagChains (const char *)
{
    static bool s_bSaid;
    if (!s_bSaid)
    {
        s_bSaid = true;
        CLogger::Get ()->Write ("okapia-ppc", LogWarning, "DiagChains: the desktop's diagnostic, not on the board");
    }
}
#endif

#endif
