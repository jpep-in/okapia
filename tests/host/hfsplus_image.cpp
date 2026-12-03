/*
 * hfsplus_image.cpp — a small HFS+ volume, built in memory for the tests.
 *
 * Everything the reader in src/common/hfs_volume_okapia.cpp parses is written
 * here as TN1150 lays it out: the volume header and its copy at the end, the
 * catalog and extents B-trees (header node, leaves linked by fLink, index
 * levels up to a single root), the root folder, folder and file thread
 * records, and extents overflow records for every fork cut into more than
 * eight pieces. What the reader does not look at — the allocation file, the
 * B-tree map records, dates — is left at zero.
 *
 * Names sort by parent and then by UTF-16 code unit. HFS+ sorts names
 * case-insensitively (FastUnicodeCompare), but the reader never compares two
 * names, so any order that puts the empty name first is a catalog it must read.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hfsplus_image.h"

#include <algorithm>
#include <string.h>

namespace
{

typedef std::vector<uint8_t> TBytes;

void Put16 (uint8_t *p, uint32_t v) { p[0] = (uint8_t) (v >> 8); p[1] = (uint8_t) v; }
void Put32 (uint8_t *p, uint32_t v) { Put16 (p, v >> 16); Put16 (p + 2, v); }
void Put64 (uint8_t *p, uint64_t v) { Put32 (p, (uint32_t) (v >> 32)); Put32 (p + 4, (uint32_t) v); }
void Add16 (TBytes &b, uint32_t v)  { b.push_back ((uint8_t) (v >> 8)); b.push_back ((uint8_t) v); }
void Add32 (TBytes &b, uint32_t v)  { Add16 (b, v >> 16); Add16 (b, v); }

// UTF-8 to UTF-16, the Basic Multilingual Plane only: enough for test names.
std::vector<uint16_t> Utf16 (const char *p)
{
    std::vector<uint16_t> Out;
    const uint8_t *s = (const uint8_t *) p;
    while (*s != 0)
    {
        if (*s < 0x80)
        {
            Out.push_back (*s++);
        }
        else if ((*s & 0xE0) == 0xC0)
        {
            Out.push_back ((uint16_t) ((s[0] & 0x1F) << 6 | (s[1] & 0x3F)));
            s += 2;
        }
        else
        {
            Out.push_back ((uint16_t) ((s[0] & 0x0F) << 12 | (s[1] & 0x3F) << 6 | (s[2] & 0x3F)));
            s += 3;
        }
    }
    return Out;
}

struct TRecord
{
    TBytes Key;                     // length field included
    TBytes Data;
};

TBytes CatalogKey (uint32_t nParent, const char *pName)
{
    const std::vector<uint16_t> Name = Utf16 (pName);
    TBytes Key;
    Add16 (Key, 6 + 2 * (uint32_t) Name.size ());
    Add32 (Key, nParent);
    Add16 (Key, (uint32_t) Name.size ());
    for (uint16_t c : Name)
    {
        Add16 (Key, c);
    }
    return Key;
}

bool CatalogLess (const TRecord &a, const TRecord &b)
{
    // Parent (big-endian, so bytes compare as numbers), then the name's units.
    const int c = memcmp (&a.Key[2], &b.Key[2], 4);
    if (c != 0)
    {
        return c < 0;
    }
    return std::lexicographical_compare (a.Key.begin () + 8, a.Key.end (), b.Key.begin () + 8, b.Key.end ());
}

bool ExtentLess (const TRecord &a, const TRecord &b)
{
    return memcmp (&a.Key[2], &b.Key[2], 10) < 0;
}

struct TExtent
{
    uint32_t nStart, nCount;
};

struct TFork
{
    uint64_t             nSize = 0;
    uint32_t             nFileID = 0;
    uint8_t              nForkType = 0;    // 0 data, 0xFF resource
    std::vector<TExtent> Extents;
};

// Blocks handed out in order, a free block left between the pieces of one fork
// so that no two of them could be read as one.
struct TAllocator
{
    uint32_t nNext;

    std::vector<TExtent> Take (uint32_t nBlocks, unsigned nPieces)
    {
        std::vector<TExtent> Out;
        if (nBlocks == 0)
        {
            return Out;
        }
        nPieces = std::max (1u, std::min (nPieces, nBlocks));
        for (unsigned i = 0; i < nPieces; i++)
        {
            const uint32_t n = nBlocks / nPieces + (i < nBlocks % nPieces ? 1 : 0);
            Out.push_back ({ nNext, n });
            nNext += n + 1;
        }
        return Out;
    }
};

void ForkData (uint8_t *p, const TFork &Fork)
{
    uint32_t nBlocks = 0;
    for (const TExtent &e : Fork.Extents)
    {
        nBlocks += e.nCount;
    }
    Put64 (p, Fork.nSize);
    Put32 (p + 12, nBlocks);
    for (size_t i = 0; i < Fork.Extents.size () && i < 8; i++)
    {
        Put32 (p + 16 + 8 * i, Fork.Extents[i].nStart);
        Put32 (p + 20 + 8 * i, Fork.Extents[i].nCount);
    }
}

// Extents past the first eight, eight to a record, keyed by the fork block the
// record's first extent starts at.
void Overflow (const TFork &Fork, std::vector<TRecord> &Out)
{
    uint32_t nCovered = 0;
    for (size_t i = 0; i < Fork.Extents.size (); i++)
    {
        if (i >= 8 && i % 8 == 0)
        {
            TRecord r;
            Add16 (r.Key, 10);
            r.Key.push_back (Fork.nForkType);
            r.Key.push_back (0);
            Add32 (r.Key, Fork.nFileID);
            Add32 (r.Key, nCovered);
            r.Data.assign (64, 0);
            for (size_t j = 0; j < 8 && i + j < Fork.Extents.size (); j++)
            {
                Put32 (&r.Data[8 * j], Fork.Extents[i + j].nStart);
                Put32 (&r.Data[8 * j + 4], Fork.Extents[i + j].nCount);
            }
            Out.push_back (r);
        }
        nCovered += Fork.Extents[i].nCount;
    }
}

TBytes MakeNode (uint32_t nNodeSize, uint8_t nKind, uint8_t nHeight, const std::vector<TBytes> &Records)
{
    TBytes Node (nNodeSize, 0);
    Node[8] = nKind;
    Node[9] = nHeight;
    Put16 (&Node[10], (uint32_t) Records.size ());
    uint32_t nOffset = 14;
    for (size_t i = 0; i < Records.size (); i++)
    {
        memcpy (&Node[nOffset], Records[i].data (), Records[i].size ());
        Put16 (&Node[nNodeSize - 2 * (i + 1)], nOffset);
        nOffset += (uint32_t) Records[i].size ();
    }
    Put16 (&Node[nNodeSize - 2 * (Records.size () + 1)], nOffset);
    return Node;
}

struct TTree
{
    std::vector<TBytes> Nodes;
    uint32_t            nRoot = 0, nDepth = 0;
};

// Sorted records into a B-tree: leaves filled in order, then index levels
// pointing at the first key of each node below, until one node is left.
TTree BuildTree (const std::vector<TRecord> &Records, uint32_t nNodeSize, uint32_t nMaxKey,
                 bool bVariableIndexKeys, uint32_t nAttributes)
{
    TTree Tree;
    Tree.Nodes.push_back (TBytes ());               // the header, written last

    struct TEntry { TBytes Bytes; TBytes Key; };
    std::vector<TEntry> Level;
    for (const TRecord &r : Records)
    {
        TEntry e { r.Key, r.Key };
        e.Bytes.insert (e.Bytes.end (), r.Data.begin (), r.Data.end ());
        Level.push_back (e);
    }

    uint32_t nFirstLeaf = 0, nLastLeaf = 0;
    for (uint8_t nHeight = 1; !Level.empty (); nHeight++)
    {
        const uint8_t nKind = nHeight == 1 ? 0xFF : 0x00;
        std::vector<TEntry> Up;
        std::vector<TBytes> Pending;
        TBytes              FirstKey;
        uint32_t            nUsed = 0, nPrevious = 0;

        auto Flush = [&] ()
        {
            const uint32_t nNode = (uint32_t) Tree.Nodes.size ();
            Tree.Nodes.push_back (MakeNode (nNodeSize, nKind, nHeight, Pending));
            if (nPrevious != 0)
            {
                Put32 (&Tree.Nodes[nPrevious][0], nNode);       // fLink
                Put32 (&Tree.Nodes[nNode][4], nPrevious);       // bLink
            }
            nFirstLeaf = nHeight == 1 && nFirstLeaf == 0 ? nNode : nFirstLeaf;
            nLastLeaf  = nHeight == 1 ? nNode : nLastLeaf;
            nPrevious  = nNode;

            TEntry e { FirstKey, FirstKey };
            Add32 (e.Bytes, nNode);
            Up.push_back (e);
            Pending.clear ();
            nUsed = 0;
        };

        for (const TEntry &e : Level)
        {
            if (!Pending.empty () && 14 + nUsed + e.Bytes.size () + 2 * (Pending.size () + 2) > nNodeSize)
            {
                Flush ();
            }
            if (Pending.empty ())
            {
                FirstKey = e.Key;
            }
            Pending.push_back (e.Bytes);
            nUsed += (uint32_t) e.Bytes.size ();
        }
        Flush ();

        Tree.nDepth = nHeight;
        if (Up.size () == 1)
        {
            Tree.nRoot = nPrevious;
            break;
        }
        // Index records carry the key as the index wants it; keep the real one
        // for the level above. Fixed index keys: the length field says
        // maxKeyLength, and the key is padded to it.
        Level.clear ();
        for (TEntry &e : Up)
        {
            if (!bVariableIndexKeys)
            {
                TBytes Padded (2 + nMaxKey, 0);
                memcpy (&Padded[0], e.Key.data (), e.Key.size ());
                Put16 (&Padded[0], nMaxKey);
                TBytes Bytes = Padded;
                Bytes.insert (Bytes.end (), e.Bytes.end () - 4, e.Bytes.end ());
                Level.push_back ({ Bytes, e.Key });
            }
            else
            {
                Level.push_back (e);
            }
        }
    }

    TBytes Header (106, 0);
    Put16 (&Header[0], Tree.nDepth);
    Put32 (&Header[2], Tree.nRoot);
    Put32 (&Header[6], (uint32_t) Records.size ());
    Put32 (&Header[10], nFirstLeaf);
    Put32 (&Header[14], nLastLeaf);
    Put16 (&Header[18], nNodeSize);
    Put16 (&Header[20], nMaxKey);
    Put32 (&Header[22], (uint32_t) Tree.Nodes.size ());
    Header[37] = 0xCF;                              // kHFSCaseFolding
    Put32 (&Header[38], nAttributes);
    Tree.Nodes[0] = MakeNode (nNodeSize, 1, 0, { Header });
    return Tree;
}

uint32_t BlocksFor (uint64_t nBytes, uint32_t nBlockSize)
{
    return (uint32_t) ((nBytes + nBlockSize - 1) / nBlockSize);
}

uint64_t Physical (const TFork &Fork, uint64_t nOffset, uint32_t nBlockSize)
{
    uint64_t nBlock = nOffset / nBlockSize;
    for (const TExtent &e : Fork.Extents)
    {
        if (nBlock < e.nCount)
        {
            return ((uint64_t) e.nStart + nBlock) * nBlockSize + nOffset % nBlockSize;
        }
        nBlock -= e.nCount;
    }
    return 0;
}

void WriteFork (TBytes &Image, const TFork &Fork, const uint8_t *pData, uint32_t nBlockSize)
{
    for (uint64_t i = 0; i < Fork.nSize; i++)
    {
        Image[Physical (Fork, i, nBlockSize)] = pData[i];
    }
}

TBytes FolderRecord (uint32_t nID)
{
    TBytes r (88, 0);
    Put16 (&r[0], 1);
    Put32 (&r[8], nID);
    return r;
}

TBytes ThreadRecord (uint16_t nType, uint32_t nParent, const char *pName)
{
    const std::vector<uint16_t> Name = Utf16 (pName);
    TBytes r;
    Add16 (r, nType);
    Add16 (r, 0);
    Add32 (r, nParent);
    Add16 (r, (uint32_t) Name.size ());
    for (uint16_t c : Name)
    {
        Add16 (r, c);
    }
    return r;
}

} // namespace

std::vector<uint8_t> MakeHfsPlus (const THfsPlusSpec &Spec, THfsPlusLayout *pLayout)
{
    const uint32_t nBlockSize = Spec.nBlockSize;
    TAllocator Alloc { BlocksFor (4096, nBlockSize) };      // the volume header's blocks

    // The files' data first: the catalog records where it is.
    std::vector<TFork> Files (Spec.nEntries), Resources (Spec.nEntries);
    for (unsigned i = 0; i < Spec.nEntries; i++)
    {
        const THfsPlusEntry &e = Spec.pEntries[i];
        if (!e.bFolder)
        {
            Files[i].nSize   = e.nSize;
            Files[i].nFileID = e.nID;
            Files[i].Extents = Alloc.Take (BlocksFor (e.nSize, nBlockSize), e.nPieces);
            Resources[i].nSize     = e.nResourceSize;
            Resources[i].nFileID   = e.nID;
            Resources[i].nForkType = 0xFF;
            Resources[i].Extents   = Alloc.Take (BlocksFor (e.nResourceSize, nBlockSize),
                                                 e.nResourcePieces);
        }
    }

    const char *pVolumeName = "Okapia HD";
    std::vector<TRecord> Catalog;
    Catalog.push_back ({ CatalogKey (1, pVolumeName), FolderRecord (2) });
    Catalog.push_back ({ CatalogKey (2, ""), ThreadRecord (3, 1, pVolumeName) });
    for (unsigned i = 0; i < Spec.nEntries; i++)
    {
        const THfsPlusEntry &e = Spec.pEntries[i];
        if (e.bFolder)
        {
            Catalog.push_back ({ CatalogKey (e.nParent, e.pName), FolderRecord (e.nID) });
            Catalog.push_back ({ CatalogKey (e.nID, ""), ThreadRecord (3, e.nParent, e.pName) });
            continue;
        }
        TBytes File (248, 0);
        Put16 (&File[0], 2);
        Put32 (&File[8], e.nID);
        memcpy (&File[48], e.pType, 4);
        memcpy (&File[52], "chrp", 4);
        ForkData (&File[88], Files[i]);
        ForkData (&File[168], Resources[i]);
        Catalog.push_back ({ CatalogKey (e.nParent, e.pName), File });
        Catalog.push_back ({ CatalogKey (e.nID, ""), ThreadRecord (4, e.nParent, e.pName) });
    }
    std::sort (Catalog.begin (), Catalog.end (), CatalogLess);

    // kBTBigKeysMask, and kBTVariableIndexKeysMask as asked: a real catalog has both.
    const TTree CatalogTree = BuildTree (Catalog, Spec.nNodeSize, 516, Spec.bVariableIndexKeys,
                                         2 | (Spec.bVariableIndexKeys ? 4 : 0));
    TFork CatalogFork;
    CatalogFork.nFileID = 4;
    CatalogFork.nSize   = (uint64_t) CatalogTree.Nodes.size () * Spec.nNodeSize;
    CatalogFork.Extents = Alloc.Take (BlocksFor (CatalogFork.nSize, nBlockSize), Spec.nCatalogPieces);

    std::vector<TRecord> Extents;
    if (!Spec.bDropOverflow)
    {
        for (const TFork &f : Files)
        {
            Overflow (f, Extents);
        }
        for (const TFork &f : Resources)
        {
            Overflow (f, Extents);
        }
        Overflow (CatalogFork, Extents);
    }
    std::sort (Extents.begin (), Extents.end (), ExtentLess);
    // The extents tree's index keys are fixed at maxKeyLength (10), as on a real volume.
    const TTree ExtentsTree = BuildTree (Extents, Spec.nNodeSize, 10, false, 2);
    TFork ExtentsFork;
    ExtentsFork.nFileID = 3;
    ExtentsFork.nSize   = (uint64_t) ExtentsTree.Nodes.size () * Spec.nNodeSize;
    ExtentsFork.Extents = Alloc.Take (BlocksFor (ExtentsFork.nSize, nBlockSize), 1);

    const uint32_t nTotal = Alloc.nNext + BlocksFor (2048, nBlockSize);
    TBytes Image ((size_t) nTotal * nBlockSize, 0);

    for (unsigned i = 0; i < Spec.nEntries; i++)
    {
        if (!Spec.pEntries[i].bFolder)
        {
            WriteFork (Image, Files[i], Spec.pEntries[i].pData, nBlockSize);
            WriteFork (Image, Resources[i], Spec.pEntries[i].pResource, nBlockSize);
        }
    }
    TBytes Nodes;
    for (const TBytes &n : CatalogTree.Nodes)
    {
        Nodes.insert (Nodes.end (), n.begin (), n.end ());
    }
    WriteFork (Image, CatalogFork, Nodes.data (), nBlockSize);
    Nodes.clear ();
    for (const TBytes &n : ExtentsTree.Nodes)
    {
        Nodes.insert (Nodes.end (), n.begin (), n.end ());
    }
    WriteFork (Image, ExtentsFork, Nodes.data (), nBlockSize);

    uint8_t *h = &Image[1024];
    Put16 (h, 0x482B);                              // 'H+'
    Put16 (h + 2, 4);
    Put32 (h + 4, 0x100);                           // unmounted cleanly
    memcpy (h + 8, "8.10", 4);
    Put32 (h + 0x28, nBlockSize);
    Put32 (h + 0x2C, nTotal);
    Put32 (h + 0x40, 100);                          // nextCatalogID
    Put32 (h + 0x50, Spec.nBlessed);
    ForkData (h + 0xC0, ExtentsFork);
    ForkData (h + 0x110, CatalogFork);
    memcpy (&Image[Image.size () - 1024], h, 512);  // the alternate header

    if (pLayout != 0)
    {
        pLayout->nCatalogDepth    = CatalogTree.nDepth;
        pLayout->nCatalogNodes    = (uint32_t) CatalogTree.Nodes.size ();
        pLayout->nOverflowRecords = (uint32_t) Extents.size ();
        pLayout->nCatalogRoot     = Physical (CatalogFork, (uint64_t) CatalogTree.nRoot * Spec.nNodeSize, nBlockSize);
    }
    return Image;
}
