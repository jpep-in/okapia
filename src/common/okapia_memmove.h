/*
 * okapia_memmove.h — a memmove for ordinary memory, wide whatever the alignment.
 *
 * Circle's memcpy moves eight bytes at a time only when both pointers are
 * aligned on eight and the length reaches 128, and its memmove copies byte by
 * byte whenever it has to run backwards (libs/circle/lib/util_fast.S,
 * util.cpp). QuickDraw's rows meet none of that: a glyph, an icon or a
 * rectangle starts at any pixel, so NQD_bitblt's memmove per row was a byte
 * loop most of the time — 5 % of core 0 in a whole OkapiaBench run on the Pi
 * (docs/contributing/testing-and-debugging.md#profiling-on-the-pi).
 *
 * This one moves sixteen bytes at a time with unaligned loads and aligned
 * stores, and handles overlap in either direction. Unaligned accesses are
 * fine in Normal memory (Circle leaves SCTLR_EL1.A clear and nothing here is
 * built with -mstrict-align) and fault in Device memory: the output frame
 * buffer and Circle's coherent region are Device. So it is not Circle's
 * memmove, only the PowerPC engine's (--wrap=memmove on its partial link,
 * memmove_circle.cpp), whose callers move the Mac's RAM and the host's heap.
 *
 * A header, so that the host tests check the very code the kernel runs.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OKAPIA_MEMMOVE_H
#define OKAPIA_MEMMOVE_H

#include <stddef.h>
#include <stdint.h>

namespace okapia_memmove
{
struct T16 { uint64_t a, b; };

// Constant sizes: the compiler makes each a single load or store, never a call
static inline T16  Load16 (const uint8_t *p)          { T16 v; __builtin_memcpy (&v, p, 16); return v; }
static inline void Store16 (uint8_t *p, const T16 &v) { __builtin_memcpy (p, &v, 16); }
static inline uint64_t Load8 (const uint8_t *p)       { uint64_t v; __builtin_memcpy (&v, p, 8); return v; }
static inline void Store8 (uint8_t *p, uint64_t v)    { __builtin_memcpy (p, &v, 8); }
static inline uint32_t Load4 (const uint8_t *p)       { uint32_t v; __builtin_memcpy (&v, p, 4); return v; }
static inline void Store4 (uint8_t *p, uint32_t v)    { __builtin_memcpy (p, &v, 4); }
static inline uint16_t Load2 (const uint8_t *p)       { uint16_t v; __builtin_memcpy (&v, p, 2); return v; }
static inline void Store2 (uint8_t *p, uint16_t v)    { __builtin_memcpy (p, &v, 2); }
}

// GCC would otherwise recognise the loops below as a copy and call memmove,
// which is this function
#if defined(__GNUC__) && !defined(__clang__)
__attribute__ ((optimize ("no-tree-loop-distribute-patterns")))
#endif
static inline void *OkapiaMemMove (void *pDest, const void *pSource, size_t nBytes)
{
    using namespace okapia_memmove;
    uint8_t *d = (uint8_t *) pDest;
    const uint8_t *s = (const uint8_t *) pSource;

    // Up to 32 bytes: everything is loaded before anything is stored, so
    // overlap does not matter. Two possibly overlapping accesses cover any
    // length between one size and the next.
    if (nBytes <= 16)
    {
        if (nBytes >= 8)
        {
            const uint64_t x = Load8 (s), y = Load8 (s + nBytes - 8);
            Store8 (d, x); Store8 (d + nBytes - 8, y);
        }
        else if (nBytes >= 4)
        {
            const uint32_t x = Load4 (s), y = Load4 (s + nBytes - 4);
            Store4 (d, x); Store4 (d + nBytes - 4, y);
        }
        else if (nBytes >= 2)
        {
            const uint16_t x = Load2 (s), y = Load2 (s + nBytes - 2);
            Store2 (d, x); Store2 (d + nBytes - 2, y);
        }
        else if (nBytes == 1)
        {
            *d = *s;
        }
        return pDest;
    }
    if (nBytes <= 32)
    {
        const T16 x = Load16 (s), y = Load16 (s + nBytes - 16);
        Store16 (d, x); Store16 (d + nBytes - 16, y);
        return pDest;
    }

    // The first and last sixteen bytes are loaded before any store and stored
    // after all of them: whatever the overlap, they still hold the source's
    // bytes, and they cover the ragged ends the aligned loop leaves.
    const T16 Head = Load16 (s), Tail = Load16 (s + nBytes - 16);

    if ((uintptr_t) d - (uintptr_t) s >= nBytes)
    {
        // Forwards: the destination is below the source, or apart from it.
        // Each chunk is loaded before the store that could reach it.
        const size_t nSkew = 16 - ((uintptr_t) d & 15);         // 1 to 16
        uint8_t *pD = d + nSkew;
        const uint8_t *pS = s + nSkew;
        size_t nLeft = nBytes - nSkew;
        while (nLeft > 32)
        {
            const T16 x = Load16 (pS), y = Load16 (pS + 16);
            Store16 (pD, x); Store16 (pD + 16, y);
            pD += 32; pS += 32; nLeft -= 32;
        }
        if (nLeft > 16)
        {
            Store16 (pD, Load16 (pS));
        }
    }
    else
    {
        // Backwards: the destination overlaps the source from above
        size_t nSkew = (uintptr_t) (d + nBytes) & 15;
        if (nSkew == 0)
        {
            nSkew = 16;
        }
        uint8_t *pD = d + nBytes - nSkew;
        const uint8_t *pS = s + nBytes - nSkew;
        size_t nLeft = nBytes - nSkew;
        while (nLeft > 32)
        {
            pD -= 32; pS -= 32; nLeft -= 32;
            const T16 y = Load16 (pS + 16), x = Load16 (pS);
            Store16 (pD + 16, y); Store16 (pD, x);
        }
        if (nLeft > 16)
        {
            pD -= 16; pS -= 16;
            Store16 (pD, Load16 (pS));
        }
    }
    Store16 (d + nBytes - 16, Tail);
    Store16 (d, Head);
    return pDest;
}

#endif
