/*
 * okapia_diagnostics.h — whether this build carries the diagnostics.
 *
 * The PowerPC engine's diagnostics (the stall sampler, the trap and
 * application-name logs, the input log, a scaled guest clock...) are compiled
 * only with OKAPIA_DIAGNOSTICS=1, beside PPC_DIAGNOSTICS on the macemu side.
 * Each reads its OKAPIA_DIAG_* variable once, never per instruction or per
 * interrupt. The default build has none of them.
 *
 * Copyright (C) 2026  Okapia contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef OKAPIA_DIAGNOSTICS_H
#define OKAPIA_DIAGNOSTICS_H

#ifndef OKAPIA_DIAGNOSTICS
#define OKAPIA_DIAGNOSTICS 0
#endif

#endif
