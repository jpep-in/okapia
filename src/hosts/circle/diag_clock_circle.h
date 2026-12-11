/*
 * diag_clock_circle.h — clock_gettime for kpx's diagnostics on the board.
 *
 * kpx's diagnostics (PPC_DIAGNOSTICS, diagnostics.h) stamp their lines with
 * clock_gettime, which circle-stdlib's newlib neither declares (no
 * _POSIX_TIMERS) nor defines. Built with OKAPIA_PPC_DIAGNOSTICS=1 only, a tool
 * for measuring like OKAPIA_PROFILE: src/kernel/Makefile includes this in the
 * PowerPC engine, and jit_ppc_circle.cpp defines the function from Circle's
 * microsecond clock, in the same half, so the ppc__ rename matches. Every
 * clock reads the same time: the board has one thread and no other.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef OKAPIA_DIAG_CLOCK_CIRCLE_H
#define OKAPIA_DIAG_CLOCK_CIRCLE_H

#include <sys/types.h>
#include <time.h>

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC         ((clockid_t) 4)
#endif
#ifndef CLOCK_THREAD_CPUTIME_ID
#define CLOCK_THREAD_CPUTIME_ID ((clockid_t) 3)
#endif

#ifdef __cplusplus
extern "C"
#endif
int clock_gettime (clockid_t ClockID, struct timespec *pTime);

#endif
