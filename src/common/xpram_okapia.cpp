/*
 * xpram_okapia.cpp — the Mac's parameter RAM, kept on the card.
 *
 * 256 bytes holding what the Mac remembers between sessions: startup disk,
 * sound volume, mouse tracking, the desktop pattern. Replaces
 * dummy/xpram_dummy.cpp, which names the file relatively — that resolves
 * against FatFs's current directory rather than against anything this kernel
 * chose, so the file's location was an accident that happened to work.
 *
 * Upstream saves it once, at a clean shutdown. That is a poor trade here: a
 * pulled plug is a case this project takes seriously, and losing the Mac's
 * settings to one is avoidable. XPRAMWatchdog() writes the file when anything
 * in it changes, called from the Mac's own PRAM access rather than from a
 * timer — see emul_op_hook_okapia.cpp.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"
#include "okapia_circle.h"
#include "okapia_card.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "xpram.h"

#ifdef SHEEPSHAVER
extern uint32 nk2_version;   // main_okapia.cpp: the NanoKernel 2 route when not 0, known before the PRAM is read
#endif

#define FROM "okapia-pram"

// At the root of the card, beside the preferences and the disk images.
//
// One name per engine, because the two Macintosh do not share a parameter RAM:
// SheepShaver's is 8192 bytes and Basilisk's is 256, and the fields inside them
// are at different offsets. One file would be read back by the other machine as
// its own settings — and the shorter read succeeds, so it would be taken for
// good ones. The preferences are engine-agnostic on purpose (docs/preferences.md); a
// Mac's PRAM is the Mac's, and a PowerMac and a Quadra each keep their own.
#ifdef SHEEPSHAVER
static const char XPRAM_FILE_NAME[] = "/SheepShaver_XPRAM";
#else
static const char XPRAM_FILE_NAME[] = "/BasiliskII_XPRAM";
#endif

// What is currently on the card, so a write only happens on a real change.
static uint8 s_Saved[XPRAM_SIZE];

void LoadXPRAM (const char *vmdir)
{
    (void) vmdir;                       // no VM directory: the card is the VM

    FILE *f = fopen (CardPath (XPRAM_FILE_NAME), "rb");
    if (f == 0)
    {
        CLogger::Get ()->Write (FROM, LogNotice,
                                "No %s yet; the Mac starts with an empty PRAM",
                                XPRAM_FILE_NAME);
        memset (s_Saved, 0, sizeof s_Saved);
        return;
    }

    // One byte more than wanted: a file of exactly the right length reads
    // XPRAM_SIZE and no more. Without this a *longer* file would read as a
    // perfectly good PRAM, which is how the wrong machine's settings get in.
    // Static: SheepShaver's PRAM is 8 KB and Circle's stacks are not generous.
    static uint8 Buffer[XPRAM_SIZE + 1];
    size_t nRead = fread (Buffer, 1, sizeof Buffer, f);
    fclose (f);

    if (nRead == XPRAM_SIZE)
    {
        memcpy (XPRAM, Buffer, XPRAM_SIZE);
#ifdef SHEEPSHAVER
        // NanoKernel 2 route, 9.2.2: the display mode Mac OS saves in PRAM ($80-$89, at 0x1380 in SheepShaver's
        // 8 KB NVRAM) makes 9.2.2 open the screen in it at the next start, and that start stops before the Finder
        // (Ticks frozen). Forgetting it starts at 640x480 and lets the Finder switch, as on the first start.
        // Not $8A: that is the Memory Manager's byte, 0x25 for the Modern Memory Manager (SheepShaver's main.cpp sets
        // it only in a new PRAM). Cleared with the rest, it stayed 0 on the card, and the 8.5 CD on its own ROM 1.1.2
        // stopped at once from then on (2026-12-03).
        if (nk2_version != 0)
        {
            memset (XPRAM + 0x1380, 0, 0x0a);
            fprintf (stderr, "NK2 XPRAM: the saved display mode ($80-$89) forgotten\n");
        }
#endif
    }

    if (nRead != XPRAM_SIZE)
    {
        // Short means truncated, which means the last write did not finish.
        // Starting from zero is what a Mac does with a dead PRAM battery, and
        // it is honest; pretending a partial file is settings is not.
        CLogger::Get ()->Write (FROM, LogWarning,
                                "%s is %s than %u bytes — starting from an empty PRAM",
                                XPRAM_FILE_NAME,
                                nRead > XPRAM_SIZE ? "longer" : "shorter",
                                XPRAM_SIZE);
        memset (XPRAM, 0, XPRAM_SIZE);
    }
    else
    {
        CLogger::Get ()->Write (FROM, LogNotice, "Read %s", XPRAM_FILE_NAME);
    }

    memcpy (s_Saved, XPRAM, XPRAM_SIZE);
}

void SaveXPRAM (void)
{
    FILE *f = fopen (CardPath (XPRAM_FILE_NAME), "wb");
    if (f == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "Cannot write %s", XPRAM_FILE_NAME);
        return;
    }

    size_t nWritten = fwrite (XPRAM, 1, XPRAM_SIZE, f);
    if (fclose (f) != 0 || nWritten != XPRAM_SIZE)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "%s: wrote %u of %u bytes",
                                XPRAM_FILE_NAME, (unsigned) nWritten, XPRAM_SIZE);
        return;
    }

    memcpy (s_Saved, XPRAM, XPRAM_SIZE);
}

void ZapPRAM (void)
{
    remove (XPRAM_FILE_NAME);

    // The live copy has to go too, not just the file and the shadow. Clearing
    // only those leaves XPRAM holding the settings the user asked to discard,
    // and the watchdog below would write them straight back at the Mac's very
    // next clock access — a few milliseconds later, since MacOS reads the
    // clock constantly. Zapping would silently undo itself.
    memset (XPRAM, 0, XPRAM_SIZE);
    memset (s_Saved, 0, sizeof s_Saved);

    CLogger::Get ()->Write (FROM, LogNotice, "PRAM zapped");
}

/*
 *  Write the PRAM back as soon as it changes.
 *
 *  On the 68k engine this is driven by the event, not by a timer: every read and
 *  write of the Mac's clock/PRAM chip arrives as M68K_EMUL_OP_CLKNOMEM, and that
 *  is the only path by which XPRAM changes once the Mac is running
 *  (emul_op.cpp:159 and :170). emul_op_hook_okapia.cpp watches for it, so the
 *  comparison happens exactly when something could have changed and never
 *  otherwise.
 *
 *  The PowerPC engine has no such opcode, so there it is polled instead, from
 *  the periodic seam (sheepshaver/cpu_ticks_okapia.cpp) — later and dumber, but
 *  it is the only moment that engine has.
 *
 *  Either way it runs in the emulation thread, the same context as Sys_write, so
 *  writing to the card here is allowed — which it would not be from the tick
 *  handler, that one running at IRQ level.
 */

void XPRAMWatchdog (void)
{
    if (memcmp (s_Saved, XPRAM, XPRAM_SIZE) == 0)
    {
        return;
    }

    // The Mac writes PRAM one byte at a time, so a single settings change
    // arrives as a burst of these. Say it once and drop to debug after: the
    // file is a single sector, and writing it three times in ten milliseconds
    // costs less than the machinery needed to coalesce the burst.
    static bool s_bReported;
    CLogger::Get ()->Write (FROM, s_bReported ? LogDebug : LogNotice,
                            "PRAM changed, writing it back");
    s_bReported = true;

    SaveXPRAM ();
}
