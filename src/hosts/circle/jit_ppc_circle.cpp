/*
 * jit_ppc_circle.cpp — what the PowerPC to AArch64 translator asks of the
 * board (OKAPIA_JIT_PPC=1, experimental). The twin of jit_arm64_circle.cpp.
 *
 * The translator is upstream-shaped code in kpx_cpu (patches/macemu/0027,
 * src/cpu/jit_arm64/ppc-jit-arm64.cpp). A host with no mmap defines
 * JIT_PPC_OWN_MEMORY and JIT_PPC_OWN_POLL and supplies two hooks:
 *
 *   memory   jit_ppc_host_alloc_code — the block both translators share
 *            (ExecMemArena, execmem_circle.h), so an engine switch with both
 *            on claims nothing more. The translator calls it once, at its
 *            first start, and keeps it: an in-place restart forgets the
 *            translations, not the memory.
 *   time     jit_ppc_host_poll — called each time translated code comes back
 *            to the loop. The interpreter reaches its seam by counting
 *            instructions (PPC_CHECK_TICKS); translated code retires none the
 *            loop can count, so the seam is reached by the clock, a kilohertz
 *            as on the desktop.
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

// kpx's seam (cpu_ticks_okapia.cpp), declared in ppc-cpu.hpp, which wants the
// whole core ahead of it
extern void powerpc_check_ticks ();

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

// CNTPCT_EL0 through Circle, a register read: microseconds
void jit_ppc_host_poll (void)
{
    static unsigned s_nLastVisit;

    const unsigned nNow = CTimer::GetClockTicks ();
    if (nNow - s_nLastVisit >= 1000)
    {
        s_nLastVisit = nNow;
        powerpc_check_ticks ();
    }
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

#endif
