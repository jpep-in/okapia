/*
 * guest_clock.cpp — the Macintosh's sense of elapsed time, and fast start
 * (guest_clock.h). Experimental, off by default: per volume, a `faststart <path>`
 * line for the startup volume (the boot menu's box) runs it at
 * GUEST_CLOCK_FAST_SPEED; OKAPIA_FASTSTART=<speed> overrides that for every
 * volume, 0 or 1 turning it off.
 *
 * Guest time is base_guest + (host - base_host) x speed, re-based at every
 * change of speed, so it never goes back and never jumps. Fast start runs it
 * at <speed> from the start of the Macintosh until the first of:
 *   - the Finder is the current application (CurApName $910 = FinderName $2E0)
 *     and the Macintosh has then idled steadily for 1.5 s of guest time (idle
 *     calls no more than 0.25 s apart: MSR[POW] under NanoKernel 2, the
 *     SynchIdleTime patch under NanoKernel 1);
 *   - a key or the mouse button goes down;
 *   - 120 s of guest time after the Finder came up, or 600 s from the start.
 * While sound plays, guest time keeps the host's pace (the sound hardware
 * plays by the clock). When it ends, guest time keeps the lead it gained: every
 * clock here is relative, and the date is the host's, so nothing needs it
 * back. The idea and the end rules are Blue's (src/nk.c, fast start); nothing
 * of its code is taken.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"
#include "okapia_circle.h"
#include "hal_circle.h"
#include "guest_clock.h"
#if OKAPIA_PROFILE_IO           // the board's profiler, src/kernel/Makefile; the desktop has none
#include "profile_circle.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_emulation.h"
#include "prefs.h"

#define FROM "guest-clock"

static unsigned s_nSpeed = 1;           // what fast start runs at (OKAPIA_FASTSTART)
static bool     s_bFast;                // fast start is on now
static unsigned s_nRate = 1;            // the rate applied now: s_nSpeed, or 1
static u64      s_nBaseGuest, s_nBaseHost;
static bool   (*s_pSoundPlaying) (void);

// The end rules, in guest microseconds
static const u64 QUIET_US      = 1500000;      // steady idling after the Finder
static const u64 BUSY_US       = 250000;       // idle calls further apart: busy, not idle
static const u64 AFTER_FINDER  = 120000000;
static const u64 FROM_START    = 600000000;

static u64  s_nBeginGuest, s_nBeginHost, s_nFinderAt, s_nQuietAt, s_nLastIdle;
static bool s_bFinder, s_bIdled, s_bFinderLogged;

extern bool AudioPlaying (void);      // audio_okapia.cpp: SheepShaver's sound component

static inline u64 HostUsec (void)
{
    return CTimer::GetClockTicks64 ();
}

static void Rebase (unsigned nRate)
{
    const u64 nHost = HostUsec ();
    s_nBaseGuest += (nHost - s_nBaseHost) * s_nRate;
    s_nBaseHost = nHost;
    s_nRate = nRate;
    BoardTickSpeed (nRate);
}

#if OKAPIA_DIAGNOSTICS
// OKAPIA_DIAG_CLOCK=N/D: guest time runs N/D as fast as the host's for the whole run, input or not; the 60 Hz tick
// and the CPU seam follow (board_desktop.cpp, cpu_ticks_okapia.cpp). A test of how the guest reacts to its speed
// against its own clock: more or fewer instructions per guest second without touching the CPU.
void GuestClockScale (unsigned *pNum, unsigned *pDen)
{
    static unsigned s_nNum, s_nDen;
    if (s_nDen == 0)
    {
        s_nNum = s_nDen = 1;
        if (const char *p = getenv ("OKAPIA_DIAG_CLOCK"))
        {
            unsigned n = 0, d = 0;
            if (sscanf (p, "%u/%u", &n, &d) == 2 && n != 0 && d != 0)
            {
                s_nNum = n;
                s_nDen = d;
            }
            fprintf (stderr, "DIAG CLOCK: guest time runs %u/%u of the host's\n", s_nNum, s_nDen);
        }
    }
    *pNum = s_nNum;
    *pDen = s_nDen;
}
#endif

static u64 GuestClockRaw (void);
u64 GuestClockUsec (void)
{
#if OKAPIA_DIAGNOSTICS
    unsigned nNum, nDen;
    GuestClockScale (&nNum, &nDen);
    const u64 nRaw = GuestClockRaw ();
    return nNum == nDen ? nRaw : nRaw * nNum / nDen;
#else
    return GuestClockRaw ();
#endif
}

static u64 GuestClockRaw (void)
{
    if (s_bFast)
    {
        const unsigned nRate = ((s_pSoundPlaying != 0 && s_pSoundPlaying ()) || AudioPlaying ()) ? 1 : s_nSpeed;
        if (nRate != s_nRate)
        {
            Rebase (nRate);
        }
    }
    return s_nBaseGuest + (HostUsec () - s_nBaseHost) * s_nRate;
}

unsigned GuestClockSpeed (void)
{
    return s_nRate;
}

void GuestClockSoundCheck (bool (*pPlaying) (void))
{
    s_pSoundPlaying = pPlaying;
}

// The Mac's calibration constants in low memory, measured by its startup
// against the clock: what fast start would distort if it ran during them
static void LogCalibrations (const char *pWhen)
{
    CLogger::Get ()->Write (FROM, LogNotice,
                            "%s: Ticks %u, TimeDBRA %u, TimeSCCDB %u, TimeSCSIDB %u, TimeVIADB %u",
                            pWhen, (unsigned) ReadMacInt32 (0x16A), (unsigned) ReadMacInt16 (0xD00),
                            (unsigned) ReadMacInt16 (0xD02), (unsigned) ReadMacInt16 (0xB24),
                            (unsigned) ReadMacInt16 (0xCEA));
}

static void End (const char *pWhy)
{
    if (!s_bFast)
    {
        return;
    }
    Rebase (1);
    s_bFast = false;
    const u64 nGuest = s_nBaseGuest - s_nBeginGuest, nHost = HostUsec () - s_nBeginHost;
    CLogger::Get ()->Write (FROM, LogNotice,
                            "Fast start over (%s) after %u.%u s, at %u.%u s of guest time, %u.%u s ahead of the host",
                            pWhy, (unsigned) (nHost / 1000000), (unsigned) (nHost / 100000 % 10),
                            (unsigned) (nGuest / 1000000), (unsigned) (nGuest / 100000 % 10),
                            (unsigned) ((nGuest - nHost) / 1000000), (unsigned) ((nGuest - nHost) / 100000 % 10));
    LogCalibrations ("At the end of fast start");
}

// The speed the boot menu's box asks for. Four brought Mac OS 9.2.2 on its own
// ROM to the Finder in 5 s instead of 8 (the NanoKernel 2 route, the JIT on).
static const unsigned GUEST_CLOCK_FAST_SPEED = 4;

// Whether the volume this start is made from has a `faststart` line. The
// startup volume as the engines find it: the first `cdrom` when bootdriver is
// the CD driver's (-62, cdrom.h), else the first `disk`, without the `*` that
// mounts it read-only.
static bool StartupFastStart (void)
{
    const bool bCd = PrefsFindInt32 ("bootdriver") == -62;
    const char *pVolume = PrefsFindString (bCd ? "cdrom" : "disk");
    if (pVolume == 0)
    {
        return false;
    }
    pVolume += *pVolume == '*' ? 1 : 0;
    for (int i = 0; ; i++)
    {
        const char *pLine = PrefsFindString ("faststart", i);
        if (pLine == 0)
        {
            return false;
        }
        if (strcmp (pLine, pVolume) == 0)
        {
            return true;
        }
    }
}

#if OKAPIA_PROFILE_IO
// For the profiler's I/O lines: CurApName ($910, Str31), printable characters
// only, since it is read from the first block of the boot on
static void CurrentApplication (char *pOut, size_t nSize)
{
    unsigned nLen = ReadMacInt8 (0x910);
    nLen = nLen > 31 ? 0 : nLen;
    size_t n = 0;
    for (unsigned i = 1; i <= nLen && n + 1 < nSize; i++)
    {
        const unsigned c = ReadMacInt8 (0x910 + i);
        pOut[n++] = c > ' ' && c < 0x7f ? (char) c : '_';
    }
    pOut[n] = '\0';
}
#endif

void GuestClockStart (void)
{
#if OKAPIA_PROFILE_IO
    ProfileGuestApp (CurrentApplication);
#endif
    // Guest time goes on from where it was: a restart in place must not see
    // the clock go back
    GuestClockRaw ();
    Rebase (1);
    s_bFast = false;
    s_bFinder = s_bIdled = s_bFinderLogged = false;

    const char *pSpeed = getenv ("OKAPIA_FASTSTART");
    // Signed: a negative value turns it off, as 0 and 1 do, and is not wrapped into a huge speed.
    const int nWanted = pSpeed != 0         ? atoi (pSpeed)
                      : StartupFastStart () ? (int) GUEST_CLOCK_FAST_SPEED : 1;
    s_nSpeed = nWanted > 1 ? (unsigned) nWanted : 1;
    if (s_nSpeed <= 1)
    {
        s_nSpeed = 1;
        return;
    }
    if (s_nSpeed > 50)
    {
        s_nSpeed = 50;
    }
    s_nBeginGuest = s_nBaseGuest;
    s_nBeginHost = HostUsec ();
    s_bFast = true;
    Rebase (s_nSpeed);
    CLogger::Get ()->Write (FROM, LogNotice, "Fast start: guest time runs %ux until the Finder is up and idle",
                            s_nSpeed);
}

// Whether the Finder is the current application: CurApName ($910, Str31) is
// FinderName ($2E0, Str15), which the boot blocks set
static bool FinderCurrent (void)
{
    const unsigned nLen = ReadMacInt8 (0x2E0);
    if (nLen == 0 || nLen > 15 || ReadMacInt8 (0x910) != nLen)
    {
        return false;
    }
    for (unsigned i = 1; i <= nLen; i++)
    {
        if (ReadMacInt8 (0x2E0 + i) != ReadMacInt8 (0x910 + i))
        {
            return false;
        }
    }
    return true;
}

void GuestClockPoll (void)
{
    if (!s_bFinderLogged && FinderCurrent ())
    {
        // Once, with or without fast start: the calibrations to compare
        s_bFinderLogged = true;
        LogCalibrations ("The Finder is the current application");
    }
    if (!s_bFast)
    {
        return;
    }
    const u64 nNow = GuestClockRaw ();
    if (!s_bFinder && s_bFinderLogged)
    {
        s_bFinder = true;
        s_nFinderAt = nNow;
        s_nQuietAt = nNow;
        s_bIdled = false;
    }
    if (s_bFinder ? nNow - s_nFinderAt >= AFTER_FINDER : nNow - s_nBeginGuest >= FROM_START)
    {
        End (s_bFinder ? "time limit after the Finder" : "time limit, no Finder");
    }
}

void GuestClockIdle (void)
{
    if (!s_bFast)
    {
        return;
    }
    const u64 nNow = GuestClockRaw ();
    const bool bBusy = nNow - s_nLastIdle > BUSY_US;
    s_nLastIdle = nNow;
    if (!s_bFinder || !s_bIdled || bBusy)
    {
        s_bIdled = s_bFinder;
        s_nQuietAt = nNow;
    }
    else if (nNow - s_nQuietAt >= QUIET_US)
    {
        End ("the Finder is up and idle");
    }
}

void GuestClockInput (const char *pWhat)
{
    if (s_bFast)
    {
        End (pWhat);
    }
}
