//
// mac_ram_okapia.h — the one big block, shared by both emulators.
//
// A quarter of a gigabyte is not something an image that carries two engines
// can allocate twice: Circle serves blocks larger than its largest bucket by
// walking forward through free space, so the second request either fails on a
// 1 GB board or succeeds and leaves the board with nothing (docs/contributing/
// guide.md, resource budget). Only one Macintosh runs at a time, so only one block is needed — and
// the engine that takes over inherits it rather than asking for its own.
//
// Claimed at the largest size any engine asks for, and never given back. The
// two engines lay their regions out differently inside it, which is their
// business: this only owns the extent.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//
#ifndef _okapia_mac_ram_circle_h
#define _okapia_mac_ram_circle_h

#include <stddef.h>

// What every engine adds on top of the Mac's RAM, so that the first claim is
// big enough for the second engine too and the block is never re-taken.
// SheepShaver needs the most: 5 MB of ROM area, a 64 KB interrupt stack, 512 KB
// of SheepMem and sixteen megabytes of frame buffer — 2560x1440 in millions of
// colours — plus up to a megabyte of alignment, 22.6 MB in all
// (src/common/sheepshaver/mac_layout.h). Twenty-four covers it.
#define OKAPIA_MAC_BLOCK_OVERHEAD (24 * 1024 * 1024)

// The block, or 0, cleared at every claim: a start meets zeros, never the
// board's power-on noise nor the last Macintosh (a Restart keeps DRAM).
// A second call with the same or a smaller size answers the
// same pointer and allocates nothing; a larger one is refused rather than
// quietly served from a second block, because that is the bug this exists to
// prevent and it should be read about, not survived.
extern void *MacRamClaim (size_t nBytes);

#endif
