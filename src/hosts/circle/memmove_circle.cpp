/*
 * memmove_circle.cpp — the PowerPC engine's memmove (okapia_memmove.h).
 *
 * Bound by --wrap=memmove on the PowerPC engine's partial link (ENGINEPPC_WRAPS
 * in src/kernel/Makefile), so it takes the calls of that half only: QuickDraw's
 * native blits (NQD_bitblt, one memmove per row), resources copied into the
 * Mac's RAM (CheckLoad), the CPU's decode cache and std::vector. All of them
 * move ordinary memory. Circle's own memmove stays for everyone else: its
 * drivers copy to and from the coherent region, which is Device memory, where
 * an unaligned access faults.
 *
 * Compiled in the PowerPC half (PLATFORM_SRCS), because check-wraps.sh wants a
 * half's wrappers defined in that half; the merge renames it like the rest.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "okapia_memmove.h"

extern "C" void *__wrap_memmove (void *pDest, const void *pSource, size_t nBytes)
{
    return OkapiaMemMove (pDest, pSource, nBytes);
}
