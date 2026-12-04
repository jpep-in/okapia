/*
 * okapia_newvolume.h — the screen that makes a volume.
 *
 * Reached from the command row at the top of the chooser's list, because what
 * it makes lands in that list. It asks two things and nothing else: what the
 * Macintosh will call the volume, and how big it is.
 *
 * It does not ask for a file name. The Mac's volume name is written in MacRoman
 * and may hold characters no FAT directory entry will take, so the firmware
 * picks the file name itself and the user names the volume — which is the only
 * one of the two a Macintosh ever shows.
 *
 * Nothing here knows what a card is. The sizes it offers are handed to it, and
 * that is what enforces the one rule this screen must not get wrong: a volume
 * that does not fit cannot be created. The size is typed, in megabytes, or set
 * with a slider whose stops are the sizes handed in; the largest of them is
 * the most the card can give, and a typed size above it, or below
 * NEWVOLUME_MIN_MB, leaves Create grey and says what is allowed.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef _okapia_newvolume_h
#define _okapia_newvolume_h

#include "okapia_widgets.h"

// 27 characters and a terminator: HFS_MAX_VLEN, which is what hfs_format()
// refuses beyond (libhfs/hfs.h:28).
static const unsigned NEWVOLUME_NAME = 28;

// The slider's stops: the eight rungs, 20 MB to 2 GB, and the most the card can
// give when that falls between two of them. A larger size is typed; the thumb
// then stays at the right end.
static const unsigned NEWVOLUME_SIZES = 9;

// The smallest volume asked for by hand. libhfs formats a megabyte; nothing
// smaller is a volume anybody means.
static const unsigned long NEWVOLUME_MIN_MB = 1;

// HFS standard's ceiling, 2 TB: its sizes are 32-bit counts of 512-byte blocks.
// libhfs grows the allocation block with the volume (hfs.c:1571), so it is the
// volume's own fields that stop first.
static const unsigned long NEWVOLUME_HFS_MAX_MB = 2UL * 1024 * 1024 - 1;

// "2097151" and a terminator, with room for a digit too many, which is refused
// rather than silently cut.
static const unsigned NEWVOLUME_SIZE_TEXT = 9;

// The slider's units between two stops: a typed size between two of them puts
// the thumb between their ticks, in proportion.
static const unsigned NEWVOLUME_STEP = 100;

struct TNewVolume
{
    char Name[NEWVOLUME_NAME];

    // The slider's stops, smallest first, in megabytes; the last is the most
    // the card can give. The caller works these out from what the card has
    // left and its own margin; an empty list means nothing fits, and the
    // screen then says so instead of offering a choice it would have to take
    // back.
    unsigned long SizeMB[NEWVOLUME_SIZES];
    unsigned      nSizes;

    // The size as typed, in megabytes: the field's own storage.
    char          SizeText[NEWVOLUME_SIZE_TEXT];

    unsigned long nFreeMB;              // what is left on the card, for the eye
    // The most a typed size may be: the card's room less its margin, the
    // largest file the card's file system holds, and HFS's own ceiling.
    unsigned long nMaxMB;
};

enum TNewVolumeAction
{
    NewVolumeNothing,                   // the model changed; repaint
    NewVolumeCreate,
    NewVolumeCancel
};

void NewVolumeDraw (TSurface *pSurface, TNewVolume *pNew);
void NewVolumeRepaint (TSurface *pSurface);
unsigned NewVolumeWidgets (TWidget **ppList);

// Brings the controls in step with the model: the button that cannot work says
// so before it is pressed, which is the same promise the chooser's Start makes.
void NewVolumeSync (TNewVolume *pNew);

TNewVolumeAction NewVolumeOperate (TNewVolume *pNew, int nIndex);

// After the screen reported a change: the slider moved, and the field takes its
// stop; or the field was typed in, and the slider follows the number. Only
// digits are kept in the field.
struct TScreen;
void NewVolumeChanged (TNewVolume *pNew, TScreen *pScreen);

// The size typed, in megabytes; 0 when the field holds no number.
unsigned long NewVolumeSizeMB (const TNewVolume *pNew);

// Whether the last layout ran out of room, asked by the checks in every
// language — the same reason the chooser answers it.
bool NewVolumeOverflowed (void);

// The frame the last layout drew, so a check can say that nothing strayed into
// its border — every element spilling out was invisible in the numbers until
// the numbers were asked for.
TRect NewVolumeDialog (void);

// Whether the model is one that could be created: a name of at least one
// character, and a size between NEWVOLUME_MIN_MB and the largest stop. Public because the caller must not have to
// re-derive the rule to know whether its own work is about to be wasted.
bool NewVolumeReady (const TNewVolume *pNew);

#endif
