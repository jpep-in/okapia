/*
 * fastseek_circle.h — FatFs's fast seek for the large files on the card.
 *
 * Without it, every seek inside a disk image follows the image's FAT chain
 * from its first cluster, a sector read every 128 clusters
 * (docs/topics/storage.md). A file of 1 MB or more gets a link map when it is
 * opened, from a pool sized at build time; a file that grows leaves fast seek
 * by itself (patches/circle-stdlib/0003). A closed file's map is kept for its
 * next open until clusters may be freed. Called from the final link's f_open
 * and f_close wrappers (wlan_circle.cpp); f_unlink and f_truncate are wrapped
 * here.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OKAPIA_FASTSEEK_CIRCLE_H
#define OKAPIA_FASTSEEK_CIRCLE_H

#include <fatfs/ff.h>

// After a successful f_open: a link map if the file is large enough and a
// slot is free. Never fails the open: without a map the file is read as before.
void FastSeekOpened (FIL *pFile, const TCHAR *pPath);

// Before f_close: the file's slot back to the pool, its map kept for the next
// open of the same file.
void FastSeekClosing (FIL *pFile);

// Before an f_open with FA_CREATE_ALWAYS, which frees the file's clusters:
// every kept map forgotten if the file is large enough to have one.
void FastSeekCreating (const TCHAR *pPath);

// Every kept map forgotten: clusters may be freed and taken again.
void FastSeekForget (void);

#endif
