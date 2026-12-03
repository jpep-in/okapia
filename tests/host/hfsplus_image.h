/*
 * hfsplus_image.h — a small HFS+ volume, built in memory for the tests.
 *
 * No HFS+ image can live in the repository (no Apple file, no disk image), and
 * the host's own tools make HFS+ volumes nobody controls the shape of. This one
 * is built from TN1150 by hand, with the shapes the reader has to survive asked
 * for by name: a catalog deep enough for index levels, forks split past the
 * eight extents a fork record holds, index keys fixed or variable.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef OKAPIA_HFSPLUS_IMAGE_H
#define OKAPIA_HFSPLUS_IMAGE_H

#include <stdint.h>
#include <vector>

// One folder or file. Names are UTF-8, stored as UTF-16 as HFS+ stores them.
struct THfsPlusEntry
{
    uint32_t       nID;
    uint32_t       nParent;
    const char    *pName;
    bool           bFolder;
    const char    *pType;           // files: four characters
    const uint8_t *pData;           // files: the data fork
    uint32_t       nSize;
    unsigned       nPieces;         // files: how many extents the fork is cut into
    const uint8_t *pResource = nullptr;   // files: the resource fork, if any
    uint32_t       nResourceSize = 0;
    unsigned       nResourcePieces = 1;
};

struct THfsPlusSpec
{
    uint32_t             nBlockSize;
    uint32_t             nNodeSize;
    bool                 bVariableIndexKeys;    // the catalog's; the extents tree's never are
    uint32_t             nBlessed;              // finderInfo[0]
    unsigned             nCatalogPieces;
    bool                 bDropOverflow;         // leave the extents file empty: a damaged volume
    const THfsPlusEntry *pEntries;              // the root folder (2) is added
    unsigned             nEntries;
};

struct THfsPlusLayout
{
    uint32_t nCatalogDepth;
    uint32_t nCatalogNodes;
    uint32_t nOverflowRecords;
    uint64_t nCatalogRoot;          // byte offset of the catalog's root node in the image
};

std::vector<uint8_t> MakeHfsPlus (const THfsPlusSpec &Spec, THfsPlusLayout *pLayout);

#endif
