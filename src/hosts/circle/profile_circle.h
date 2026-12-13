/*
 * profile_circle.h — where the board's time goes, sampled.
 *
 * A Pi has no `sample` and no perf: what the M4 tells with macOS's profiler,
 * the board has to tell itself. This samples the program counter of core 0 at
 * a fixed rate and counts each address in a table; when the Macintosh stops
 * (Shut Down, Restart, an engine switch) the table goes out on the serial port
 * between two marker lines, and scripts/pi-profile.py names the addresses on
 * the host: the kernel's from kernel8.elf, the PowerPC translator's blocks from
 * its perf map (PPC_JIT_PERFMAP, patch 0061), which the board keeps in memory
 * and sends only the lines of that a sample fell in.
 *
 * The clock is the core's virtual timer (CNTV, PPI 27), which nothing else
 * uses, delivered as the FIQ: an FIQ interrupts the IRQ handlers too (Circle's
 * IRQ stub unmasks it, exceptionstub64.S), so the time spent in the timer,
 * USB, sound and display interrupts is in the profile where it is spent,
 * instead of being charged to whatever the interrupt stopped. That needs
 * Circle's ARM stub (armstub8-rpi4.bin, the `armstub=` line of config.txt),
 * which owns the secure side of the GIC; and there is one FIQ on the board.
 *
 * Built only with OKAPIA_PROFILE=<samples per second> (src/kernel/Makefile),
 * on a Pi 4. A tool for measuring and not a feature, like OKAPIA_NETBENCH:
 * without it the calls below cost nothing, and the build changes nothing else.
 * Toggling it needs okapia-clean.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef OKAPIA_PROFILE_CIRCLE_H
#define OKAPIA_PROFILE_CIRCLE_H

#include <stddef.h>

#if OKAPIA_PROFILE

// Once per power-on, before the window and the Macintosh: claims the tables
// and the FIQ, names the perf map for the translator, starts sampling. Says in
// the log what it did, or why it did not.
void ProfileStart (void);

// When a Macintosh has stopped: sends what was counted since the last dump,
// then counts again from zero. pWhy goes on the marker line.
void ProfileDump (const char *pWhy);

// The guest wrote nLength bytes of pText to the shared folder: a report as
// ProfileDump's, named after the text's first line. OkapiaBench writes its
// results file after each test, so a run gives one report per test.
void ProfileMark (const void *pText, size_t nLength);

// The running engine's way to name the guest's current application, for the
// I/O lines a build with OKAPIA_PROFILE_IO=<entries> adds to each report
// (guest_clock.cpp registers it at each start).
void ProfileGuestApp (void (*pName) (char *pOut, size_t nSize));

#else

static inline void ProfileStart (void)
{
}

static inline void ProfileDump (const char *)
{
}

static inline void ProfileMark (const void *, size_t)
{
}

static inline void ProfileGuestApp (void (*) (char *, size_t))
{
}

#endif

#endif
