/*
 * guest_clock.h — the Macintosh's sense of elapsed time, and fast start.
 *
 * Every guest clock that measures intervals (the PowerPC timebase and with it
 * the decrementer, Microseconds(), the Time Manager, the 60 Hz tick) reads
 * GuestClockUsec() instead of the host's counter. Normally the two are the
 * same. With fast start (OKAPIA_FASTSTART=<speed>, experimental, off by
 * default), guest time runs <speed> times as fast as the host's from power-on
 * until the Finder is up and idle, so that the waits a startup sits through by
 * the clock (timeouts, settling delays) pass in a fraction of the time. The
 * date is not one of these clocks: it stays the host's.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef OKAPIA_GUEST_CLOCK_H
#define OKAPIA_GUEST_CLOCK_H

#include <circle/types.h>
#include "okapia_diagnostics.h"

void     GuestClockStart (void);                    // at each start of the Macintosh (TickInit)
u64      GuestClockUsec (void);                     // guest microseconds, monotonic
#if OKAPIA_DIAGNOSTICS
void     GuestClockScale (unsigned *pNum, unsigned *pDen);  // OKAPIA_DIAG_CLOCK=N/D: guest time x N/D, for the whole run
#endif
unsigned GuestClockSpeed (void);                    // the rate guest time runs at now: 1 normally
void     GuestClockPoll (void);                     // from the CPU's 1 kHz seam: the end rules
void     GuestClockIdle (void);                     // the Macintosh has nothing to do (MSR[POW], SynchIdleTime)
void     GuestClockInput (const char *pWhat);       // a key or the mouse button went down
void     GuestClockSoundCheck (bool (*pPlaying) (void));  // sound plays: guest time keeps the host's pace

#endif
