/*
 * hfs_check.cpp — a read-only structural check of an HFS volume.
 *
 *   usage: hfs_check [-v] <image>
 *
 * scripts/run-test.sh judges what an abrupt stop leaves on a volume by a full
 * check, compared with the same check of the volume before the run. macOS's
 * fsck_hfs no longer does it for HFS standard: on macOS 27.2.1 (hfs-753.41.1)
 * every full check of an HFS standard volume ends in a trap before its first
 * line, on images Mac OS and libhfs read fine, while HFS+ is still checked
 * (2026-12-20). The script took the silence for "nothing found". This check
 * reads the volume through libhfs and verifies what a stop at the wrong
 * instruction can break:
 *
 *   - both B-trees: node layout, the leaf chain and its links, key order, the
 *     index (heights, keys equal to their child's first key, every leaf
 *     reached), the node map, the header's counts;
 *   - the catalog: one record per ID, a thread for every folder and the folder
 *     for every thread, every parent a folder, valences, the volume's counts,
 *     the next catalog ID above every ID in use;
 *   - the allocation: every fork's extents (overflow records in sequence)
 *     against its physical and logical lengths, inside the volume, never
 *     shared, and against the volume bitmap and its free count.
 *
 * Output: one line per kind of finding, "bad: ..." or "minor: ...", with no
 * numbers in it, so that two checks of one volume compare line by line; -v
 * adds every occurrence with its numbers on stderr. "minor" is what costs no
 * data and what Mac OS itself leaves: counts and free space that disagree,
 * blocks or nodes marked in use that nothing uses. Exit 0 nothing found, 1
 * minor findings only, 2 damage, 3 the volume was not checked (an MFS volume,
 * or no volume at all), with an "unchecked: ..." line.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "libhfs.h"
#include "btree.h"
#include "record.h"
#include "data.h"
#include "volume.h"
}

static bool s_bVerbose;
static block *s_pBitmap;  // the volume bitmap, kept away from libhfs (see Open)
static std::set<std::string> s_Bad, s_Minor;

static void Found (bool bBad, const char *pKind, const char *pFormat, ...)
{
    (bBad ? s_Bad : s_Minor).insert (pKind);
    if (s_bVerbose)
    {
        fprintf (stderr, "%s: %s: ", bBad ? "bad" : "minor", pKind);
        va_list Args;
        va_start (Args, pFormat);
        vfprintf (stderr, pFormat, Args);
        va_end (Args);
        fputc ('\n', stderr);
    }
}

/*
 *  B-trees
 */

struct TCatRecord
{
    CatKeyRec  Key;
    CatDataRec Data;
};

struct TExtRecord
{
    ExtKeyRec  Key;
    ExtDataRec Data;
};

// One key of either tree, unpacked.
struct TKey
{
    CatKeyRec Cat;
    ExtKeyRec Ext;
};

struct TTree
{
    btree      *pTree;
    const char *pName;
    bool        bCatalog;
};

static const unsigned DESCRIPTOR_SIZE = 14;  // NodeDescriptor on disk

// bt_getnode refuses a node its map calls free: read it anyway, the map is
// judged on its own.
static bool ReadNode (btree *pTree, unsigned long nNode, node *pNode)
{
    byte *pMap = pTree->map;
    pTree->map = 0;
    const int nResult = bt_getnode (pNode, pTree, nNode);
    pTree->map = pMap;
    return nResult == 0;
}

static bool LayoutOk (const node &Node)
{
    const unsigned nRecords = Node.nd.ndNRecs;
    if (Node.roff[0] != DESCRIPTOR_SIZE)
    {
        return false;
    }
    for (unsigned i = 0; i < nRecords; i++)
    {
        if (Node.roff[i + 1] <= Node.roff[i])
        {
            return false;
        }
    }
    return Node.roff[nRecords] <= HFS_BLOCKSZ - 2 * (nRecords + 1);
}

// The record's key, checked for size and unpacked; pData and nData give what
// follows it.
static bool RecordKey (const TTree &T, const node &Node, unsigned nRecord, TKey *pKey,
                       const byte **ppData, unsigned *pnData)
{
    const byte *pRecord = HFS_NODEREC (Node, nRecord);
    const unsigned nLength = HFS_RECLEN (Node, nRecord);
    const unsigned nKey = HFS_RECKEYLEN (pRecord);
    if (nLength < 1 || HFS_RECKEYSKIP (pRecord) > nLength)
    {
        return false;
    }
    if (T.bCatalog)
    {
        // Reserved byte, parent ID, then the name with its length byte.
        if (nKey < 6 || nKey > 37 || pRecord[6] > 31 || 6u + pRecord[6] > nKey)
        {
            return false;
        }
        r_unpackcatkey (pRecord, &pKey->Cat);
    }
    else
    {
        if (nKey != 7)
        {
            return false;
        }
        r_unpackextkey (pRecord, &pKey->Ext);
    }
    *ppData = HFS_RECDATA (pRecord);
    *pnData = nLength - HFS_RECKEYSKIP (pRecord);
    return true;
}

static int Compare (const TTree &T, const TKey &A, const TKey &B)
{
    return T.bCatalog ? r_comparecatkeys (&A.Cat, &B.Cat) : r_compareextkeys (&A.Ext, &B.Ext);
}

static unsigned CatDataSize (int nType)
{
    switch (nType)
    {
    case cdrDirRec:  return 70;
    case cdrFilRec:  return 102;
    case cdrThdRec:
    case cdrFThdRec: return 46;
    default:         return 0;
    }
}

struct TWalk
{
    const TTree            *pT;
    unsigned long           nNodes;
    std::vector<bool>       Reached;   // header, map, index and leaf nodes
    std::vector<bool>       InChain;   // leaves found by the leaf chain
    std::vector<bool>       ByIndex;   // leaves found through the index
};

static void Descend (TWalk &W, unsigned long nNode, int nHeight, const TKey *pExpected, int nDepth)
{
    const TTree &T = *W.pT;
    if (nNode == 0 || nNode >= W.nNodes)
    {
        Found (true, "B-tree index points outside its tree", "%s: node %lu", T.pName, nNode);
        return;
    }
    if (nDepth > 8)
    {
        Found (true, "B-tree index deeper than its header says", "%s: node %lu", T.pName, nNode);
        return;
    }
    node Node;
    if (!ReadNode (T.pTree, nNode, &Node))
    {
        Found (true, "B-tree node unreadable", "%s: node %lu (%s)", T.pName, nNode, hfs_error);
        return;
    }
    if (Node.nd.ndNHeight != nHeight
        || Node.nd.ndType != (nHeight == 1 ? ndLeafNode : ndIndxNode))
    {
        Found (true, "B-tree node of the wrong height or type", "%s: node %lu, type %d height %d, %d expected",
               T.pName, nNode, Node.nd.ndType, Node.nd.ndNHeight, nHeight);
        return;
    }
    if (!LayoutOk (Node) || Node.nd.ndNRecs == 0)
    {
        Found (true, "B-tree node with invalid record offsets", "%s: node %lu", T.pName, nNode);
        return;
    }

    if (nHeight == 1)
    {
        if (W.ByIndex[nNode])
        {
            Found (true, "B-tree node reached twice through the index", "%s: node %lu", T.pName, nNode);
            return;
        }
        W.ByIndex[nNode] = true;
        if (!W.InChain[nNode])
        {
            Found (true, "B-tree leaf missing from the leaf chain", "%s: node %lu", T.pName, nNode);
        }
    }
    else
    {
        if (W.Reached[nNode])
        {
            Found (true, "B-tree node reached twice through the index", "%s: node %lu", T.pName, nNode);
            return;
        }
        W.Reached[nNode] = true;
    }

    TKey Previous;
    for (unsigned i = 0; i < Node.nd.ndNRecs; i++)
    {
        TKey Key;
        const byte *pData;
        unsigned nData;
        if (!RecordKey (T, Node, i, &Key, &pData, &nData))
        {
            Found (true, "B-tree record with an invalid key", "%s: node %lu record %u", T.pName, nNode, i);
            return;
        }
        if (i == 0 && pExpected != 0 && Compare (T, Key, *pExpected) != 0)
        {
            Found (true, "B-tree index key differs from its child's first key", "%s: node %lu", T.pName, nNode);
        }
        if (i > 0 && Compare (T, Previous, Key) >= 0)
        {
            Found (true, "B-tree keys out of order", "%s: node %lu record %u", T.pName, nNode, i);
        }
        Previous = Key;
        if (nHeight > 1)
        {
            if (nData < 4)
            {
                Found (true, "B-tree record with an invalid key", "%s: index node %lu record %u", T.pName, nNode, i);
                continue;
            }
            unsigned long nChild;
            d_fetchul (&pData, &nChild);
            Descend (W, nChild, nHeight - 1, &Key, nDepth + 1);
        }
    }
}

static void CheckTree (const TTree &T, std::vector<TCatRecord> *pCat, std::vector<TExtRecord> *pExt)
{
    btree *pTree = T.pTree;
    const BTHdrRec &Header = pTree->hdr;

    TWalk W;
    W.pT = &T;
    W.nNodes = Header.bthNNodes;
    W.Reached.assign (W.nNodes, false);
    W.InChain.assign (W.nNodes, false);
    W.ByIndex.assign (W.nNodes, false);
    if (W.nNodes == 0)
    {
        Found (true, "B-tree with no nodes", "%s", T.pName);
        return;
    }
    if (Header.bthNodeSize != HFS_BLOCKSZ)
    {
        Found (true, "B-tree header invalid", "%s: node size %u", T.pName, Header.bthNodeSize);
        return;
    }
    W.Reached[0] = true;

    // The map nodes, chained from the header node.
    unsigned long nNode = pTree->hdrnd.nd.ndFLink;
    for (unsigned nGuard = 0; nNode != 0 && nGuard < W.nNodes; nGuard++)
    {
        node Map;
        if (nNode >= W.nNodes || W.Reached[nNode] || !ReadNode (pTree, nNode, &Map)
            || Map.nd.ndType != ndMapNode)
        {
            Found (true, "B-tree map node chain broken", "%s: node %lu", T.pName, nNode);
            break;
        }
        W.Reached[nNode] = true;
        nNode = Map.nd.ndFLink;
    }

    // The leaf chain, which a sequential read of the tree follows.
    unsigned long nRecords = 0, nPrevious = 0;
    TKey Previous;
    bool bHavePrevious = false;
    nNode = Header.bthFNode;
    while (nNode != 0)
    {
        if (nNode >= W.nNodes || W.InChain[nNode] || W.Reached[nNode])
        {
            Found (true, "B-tree leaf chain broken", "%s: node %lu after %lu", T.pName, nNode, nPrevious);
            break;
        }
        node Leaf;
        if (!ReadNode (pTree, nNode, &Leaf))
        {
            Found (true, "B-tree node unreadable", "%s: node %lu (%s)", T.pName, nNode, hfs_error);
            break;
        }
        if (Leaf.nd.ndType != ndLeafNode || Leaf.nd.ndNHeight != 1)
        {
            Found (true, "B-tree leaf chain broken", "%s: node %lu is no leaf", T.pName, nNode);
            break;
        }
        W.InChain[nNode] = true;
        W.Reached[nNode] = true;
        if (Leaf.nd.ndBLink != nPrevious)
        {
            Found (true, "B-tree leaf back link wrong", "%s: node %lu links back to %lu, not %lu",
                   T.pName, nNode, (unsigned long) Leaf.nd.ndBLink, nPrevious);
        }
        if (!LayoutOk (Leaf))
        {
            Found (true, "B-tree node with invalid record offsets", "%s: node %lu", T.pName, nNode);
        }
        else for (unsigned i = 0; i < Leaf.nd.ndNRecs; i++)
        {
            TKey Key;
            const byte *pData;
            unsigned nData;
            nRecords++;
            if (!RecordKey (T, Leaf, i, &Key, &pData, &nData))
            {
                Found (true, "B-tree record with an invalid key", "%s: node %lu record %u", T.pName, nNode, i);
                continue;
            }
            if (bHavePrevious && Compare (T, Previous, Key) >= 0)
            {
                Found (true, "B-tree keys out of order", "%s: node %lu record %u", T.pName, nNode, i);
            }
            Previous = Key;
            bHavePrevious = true;

            if (T.bCatalog)
            {
                const unsigned nNeeded = nData > 0 ? CatDataSize (pData[0]) : 0;
                if (nNeeded == 0)
                {
                    Found (true, "catalog record of an unknown type", "node %lu record %u", nNode, i);
                    continue;
                }
                if (nData < nNeeded)
                {
                    Found (true, "catalog record too short", "node %lu record %u", nNode, i);
                    continue;
                }
                TCatRecord Record;
                Record.Key = Key.Cat;
                r_unpackcatdata (pData, &Record.Data);
                pCat->push_back (Record);
            }
            else
            {
                if (nData < 12)
                {
                    Found (true, "extent record too short", "node %lu record %u", nNode, i);
                    continue;
                }
                TExtRecord Record;
                Record.Key = Key.Ext;
                r_unpackextdata (pData, &Record.Data);
                pExt->push_back (Record);
            }
        }
        nPrevious = nNode;
        nNode = Leaf.nd.ndFLink;
    }
    if (nPrevious != Header.bthLNode)
    {
        Found (true, "B-tree leaf chain broken", "%s: ends at %lu, the header says %lu",
               T.pName, nPrevious, (unsigned long) Header.bthLNode);
    }
    if (nRecords != Header.bthNRecs)
    {
        Found (false, "B-tree header's record count wrong", "%s: %lu, %lu counted",
               T.pName, (unsigned long) Header.bthNRecs, nRecords);
    }

    // The index, which every lookup goes through.
    if (Header.bthRoot == 0)
    {
        if (Header.bthDepth != 0 || nRecords != 0)
        {
            Found (true, "B-tree header invalid", "%s: no root, depth %u, %lu records",
                   T.pName, Header.bthDepth, nRecords);
        }
    }
    else
    {
        Descend (W, Header.bthRoot, Header.bthDepth, 0, 1);
        for (unsigned long i = 0; i < W.nNodes; i++)
        {
            if (W.InChain[i] && !W.ByIndex[i])
            {
                Found (true, "B-tree leaf unreachable through the index", "%s: node %lu", T.pName, i);
            }
        }
    }

    // The node map against the nodes in use.
    unsigned long nMarked = 0;
    for (unsigned long i = 0; i < W.nNodes; i++)
    {
        const bool bMarked = pTree->map != 0 && i < pTree->mapsz * 8 && BMTST (pTree->map, i);
        const bool bUsed = W.Reached[i] || W.ByIndex[i];
        nMarked += bMarked;
        if (bUsed && !bMarked)
        {
            Found (true, "B-tree node in use is free in the node map", "%s: node %lu", T.pName, i);
        }
        else if (bMarked && !bUsed)
        {
            Found (false, "B-tree node marked in use is in no tree", "%s: node %lu", T.pName, i);
        }
    }
    if (Header.bthFree != W.nNodes - nMarked)
    {
        Found (false, "B-tree header's free node count wrong", "%s: %lu, %lu counted",
               T.pName, (unsigned long) Header.bthFree, W.nNodes - nMarked);
    }
}

/*
 *  Catalog
 */

static const unsigned long ROOT_PARENT = 1, ROOT_FOLDER = 2;

static void CheckCatalog (hfsvol *pVolume, const std::vector<TCatRecord> &Cat)
{
    std::map<unsigned long, const TCatRecord *> ById, FolderThread, FileThread;
    std::map<unsigned long, unsigned long> Children;
    unsigned long nFiles = 0, nFolders = 0, nRootFiles = 0, nRootFolders = 0, nHighest = 0;

    for (const TCatRecord &R : Cat)
    {
        unsigned long nId = 0;
        switch (R.Data.cdrType)
        {
        case cdrDirRec:
            nId = R.Data.u.dir.dirDirID;
            if (nId != ROOT_FOLDER)
            {
                nFolders++;
                nRootFolders += R.Key.ckrParID == ROOT_FOLDER;
            }
            break;
        case cdrFilRec:
            nId = R.Data.u.fil.filFlNum;
            nFiles++;
            nRootFiles += R.Key.ckrParID == ROOT_FOLDER;
            break;
        case cdrThdRec:
        case cdrFThdRec:
            if (R.Key.ckrCName[0] != 0)
            {
                Found (true, "thread record with a name in its key", "ID %lu", (unsigned long) R.Key.ckrParID);
            }
            (R.Data.cdrType == cdrThdRec ? FolderThread : FileThread)[R.Key.ckrParID] = &R;
            nHighest = R.Key.ckrParID > nHighest ? R.Key.ckrParID : nHighest;
            continue;
        }
        if (!ById.insert (std::make_pair (nId, &R)).second)
        {
            Found (true, "two catalog records with one ID", "ID %lu", nId);
        }
        Children[R.Key.ckrParID]++;
        nHighest = nId > nHighest ? nId : nHighest;
    }

    auto Folder = [&] (unsigned long nId) -> const TCatRecord *
    {
        auto It = ById.find (nId);
        return It != ById.end () && It->second->Data.cdrType == cdrDirRec ? It->second : 0;
    };

    const TCatRecord *pRoot = Folder (ROOT_FOLDER);
    if (pRoot == 0 || pRoot->Key.ckrParID != ROOT_PARENT)
    {
        Found (true, "root folder missing", "no folder 2 in folder 1");
    }

    for (const auto &Entry : ById)
    {
        const TCatRecord &R = *Entry.second;
        const unsigned long nId = Entry.first;
        if (nId != ROOT_FOLDER && Folder (R.Key.ckrParID) == 0)
        {
            Found (true, "record whose parent folder does not exist", "ID %lu in %lu \"%s\"",
                   nId, (unsigned long) R.Key.ckrParID, R.Key.ckrCName);
        }
        if (R.Data.cdrType != cdrDirRec)
        {
            continue;
        }
        auto Thread = FolderThread.find (nId);
        if (Thread == FolderThread.end ())
        {
            Found (true, "folder without its thread record", "ID %lu \"%s\"", nId, R.Key.ckrCName);
        }
        else if (Thread->second->Data.u.dthd.thdParID != R.Key.ckrParID
                 || strcmp (Thread->second->Data.u.dthd.thdCName, R.Key.ckrCName) != 0)
        {
            Found (true, "thread record names another place", "folder %lu \"%s\"", nId, R.Key.ckrCName);
        }
        auto Count = Children.find (nId);
        const unsigned long nCounted = Count != Children.end () ? Count->second : 0;
        if (R.Data.u.dir.dirVal != nCounted)
        {
            Found (true, "folder valence wrong", "ID %lu \"%s\": %u, %lu counted",
                   nId, R.Key.ckrCName, R.Data.u.dir.dirVal, nCounted);
        }
    }

    for (int nKind = 0; nKind < 2; nKind++)
    {
        for (const auto &Entry : nKind == 0 ? FolderThread : FileThread)
        {
            auto It = ById.find (Entry.first);
            const int nType = nKind == 0 ? cdrDirRec : cdrFilRec;
            const unsigned long nParent = nKind == 0 ? Entry.second->Data.u.dthd.thdParID
                                                     : Entry.second->Data.u.fthd.fthdParID;
            const char *pName = nKind == 0 ? Entry.second->Data.u.dthd.thdCName
                                           : Entry.second->Data.u.fthd.fthdCName;
            if (It == ById.end () || It->second->Data.cdrType != nType)
            {
                Found (true, "thread record without its folder or file", "ID %lu", Entry.first);
            }
            else if (It->second->Key.ckrParID != nParent || strcmp (It->second->Key.ckrCName, pName) != 0)
            {
                Found (true, "thread record names another place", "ID %lu", Entry.first);
            }
        }
    }

    const MDB &Mdb = pVolume->mdb;
    if ((unsigned long) Mdb.drNxtCNID <= nHighest)
    {
        Found (true, "next catalog ID already in use", "drNxtCNID %lu, highest ID %lu",
               (unsigned long) Mdb.drNxtCNID, nHighest);
    }
    if (Mdb.drFilCnt != nFiles || Mdb.drDirCnt != nFolders
        || Mdb.drNmFls != nRootFiles || Mdb.drNmRtDirs != nRootFolders)
    {
        Found (false, "volume's file and folder counts wrong",
               "files %lu/%lu, folders %lu/%lu, in the root %u/%lu and %u/%lu (MDB/counted)",
               (unsigned long) Mdb.drFilCnt, nFiles, (unsigned long) Mdb.drDirCnt, nFolders,
               Mdb.drNmFls, nRootFiles, Mdb.drNmRtDirs, nRootFolders);
    }
}

/*
 *  Allocation
 */

typedef std::pair<unsigned long, int> TForkId;  // file number, fork type

struct TAllocation
{
    unsigned long                              nBlocks;
    std::vector<unsigned long>                 Owner;  // 1 + index of the fork, 0 free
    std::vector<TForkId>                       Forks;
    std::map<TForkId, std::vector<const TExtRecord *>> Overflow;
    std::set<TForkId>                          OverflowUsed;
};

static unsigned long Claim (TAllocation &A, unsigned long nOwner, const ExtDataRec &Extents)
{
    unsigned long nCount = 0;
    for (int i = 0; i < 3; i++)
    {
        const unsigned long nStart = Extents[i].xdrStABN, nLength = Extents[i].xdrNumABlks;
        nCount += nLength;
        if (nStart + nLength > A.nBlocks)
        {
            Found (true, "extent beyond the volume's end", "file %lu: %lu+%lu of %lu blocks",
                   A.Forks[nOwner - 1].first, nStart, nLength, A.nBlocks);
            continue;
        }
        for (unsigned long b = nStart; b < nStart + nLength; b++)
        {
            if (A.Owner[b] != 0 && A.Owner[b] != nOwner)
            {
                Found (true, "allocation block shared by two forks", "block %lu: files %lu and %lu",
                       b, A.Forks[A.Owner[b] - 1].first, A.Forks[nOwner - 1].first);
            }
            A.Owner[b] = nOwner;
        }
    }
    return nCount;
}

// A fork: its first extent record, then its overflow records, which must
// continue it block for block.
static void CheckFork (TAllocation &A, hfsvol *pVolume, unsigned long nFile, int nFork,
                       const ExtDataRec &First, unsigned long nPhysical, unsigned long nLogical, bool bLengths)
{
    const TForkId Id (nFile, nFork);
    A.Forks.push_back (Id);
    const unsigned long nOwner = A.Forks.size ();
    unsigned long nCount = Claim (A, nOwner, First);
    auto It = A.Overflow.find (Id);
    if (It != A.Overflow.end ())
    {
        A.OverflowUsed.insert (Id);
        for (const TExtRecord *pRecord : It->second)
        {
            if (pRecord->Key.xkrFABN != nCount)
            {
                Found (true, "extent records out of sequence", "file %lu fork %02x: record at %u, %lu expected",
                       nFile, nFork & 0xff, pRecord->Key.xkrFABN, nCount);
            }
            nCount += Claim (A, nOwner, pRecord->Data);
        }
    }
    if (!bLengths)
    {
        return;
    }
    if (nCount * pVolume->mdb.drAlBlkSiz != nPhysical)
    {
        Found (true, "fork's physical length disagrees with its extents", "file %lu fork %02x: %lu, extents %lu",
               nFile, nFork & 0xff, nPhysical, nCount * (unsigned long) pVolume->mdb.drAlBlkSiz);
    }
    if (nLogical > nPhysical)
    {
        Found (true, "fork's logical length beyond its physical length", "file %lu fork %02x: %lu > %lu",
               nFile, nFork & 0xff, nLogical, nPhysical);
    }
}

static void CheckAllocation (hfsvol *pVolume, const std::vector<TCatRecord> &Cat,
                             const std::vector<TExtRecord> &Ext)
{
    const MDB &Mdb = pVolume->mdb;
    TAllocation A;
    A.nBlocks = Mdb.drNmAlBlks;
    A.Owner.assign (A.nBlocks, 0);
    for (const TExtRecord &R : Ext)
    {
        A.Overflow[TForkId (R.Key.xkrFNum, (unsigned char) R.Key.xkrFkType)].push_back (&R);
    }

    const int DATA = 0x00, RESOURCE = 0xff;
    CheckFork (A, pVolume, HFS_CNID_EXT, DATA, Mdb.drXTExtRec, Mdb.drXTFlSize, Mdb.drXTFlSize, true);
    CheckFork (A, pVolume, HFS_CNID_CAT, DATA, Mdb.drCTExtRec, Mdb.drCTFlSize, Mdb.drCTFlSize, true);
    // Bad blocks: overflow records only. An HFS+ volume inside an HFS wrapper is
    // one of them, as Mac OS writes it.
    const ExtDataRec None = { { 0, 0 }, { 0, 0 }, { 0, 0 } };
    CheckFork (A, pVolume, HFS_CNID_BADALLOC, DATA, None, 0, 0, false);
    for (const TCatRecord &R : Cat)
    {
        if (R.Data.cdrType != cdrFilRec)
        {
            continue;
        }
        const auto &File = R.Data.u.fil;
        CheckFork (A, pVolume, File.filFlNum, DATA, File.filExtRec, File.filPyLen, File.filLgLen, true);
        CheckFork (A, pVolume, File.filFlNum, RESOURCE, File.filRExtRec, File.filRPyLen, File.filRLgLen, true);
    }
    for (const auto &Entry : A.Overflow)
    {
        if (A.OverflowUsed.count (Entry.first) == 0)
        {
            Found (false, "extent records of no file", "file %lu fork %02x",
                   Entry.first.first, Entry.first.second & 0xff);
        }
    }

    // The volume bitmap: a block in use marked free is the next one given to a
    // new file, over data.
    unsigned long nFree = 0;
    for (unsigned long b = 0; b < A.nBlocks; b++)
    {
        const bool bMarked = BMTST (s_pBitmap, b) != 0;
        nFree += !bMarked;
        if (A.Owner[b] != 0 && !bMarked)
        {
            Found (true, "blocks in use are free in the volume bitmap", "block %lu (file %lu)",
                   b, A.Forks[A.Owner[b] - 1].first);
        }
        else if (A.Owner[b] == 0 && bMarked)
        {
            Found (false, "blocks marked in use belong to no file", "block %lu", b);
        }
    }
    if (nFree != Mdb.drFreeBks)
    {
        Found (false, "volume's free block count wrong", "%u, %lu counted", Mdb.drFreeBks, nFree);
    }
}

/*
 *  The volume
 */

static int Signature (const char *pPath)
{
    FILE *pFile = fopen (pPath, "rb");
    unsigned char Bytes[2] = { 0, 0 };
    if (pFile != 0)
    {
        if (fseek (pFile, 1024, SEEK_SET) != 0 || fread (Bytes, 1, 2, pFile) != 2)
        {
            Bytes[0] = Bytes[1] = 0;
        }
        fclose (pFile);
    }
    return (Bytes[0] << 8) | Bytes[1];
}

// hfs_mount, read only, less two things. libhfs refuses to read an
// allocation block its bitmap calls free (b_readab), so a B-tree block marked
// free — the damage this check exists to find — would make the volume
// unreadable: the bitmap is read, then taken away from libhfs, which checks
// nothing while vbm is null. And a volume not unmounted cleanly is not
// scavenged: it is checked as it is.
static bool Open (hfsvol *pVolume, const char *pPath, int nPartition, const char **ppWhy)
{
    v_init (pVolume, HFS_MODE_RDONLY | HFS_OPT_NOCACHE);
    pVolume->flags |= HFS_VOL_READONLY;
    if (v_open (pVolume, pPath, HFS_MODE_RDONLY) == -1)
    {
        *ppWhy = hfs_error;
        return false;
    }
    bool bOk = v_geometry (pVolume, nPartition) != -1 && v_readmdb (pVolume) != -1
            && v_readvbm (pVolume) != -1;
    if (bOk)
    {
        s_pBitmap = pVolume->vbm;
        pVolume->vbm = 0;
        bOk = bt_readhdr (&pVolume->ext) != -1 && bt_readhdr (&pVolume->cat) != -1;
    }
    if (!bOk)
    {
        *ppWhy = hfs_error;
        if (s_pBitmap != 0)
        {
            pVolume->vbm = s_pBitmap;
            s_pBitmap = 0;
        }
        v_close (pVolume);
        return false;
    }
    return true;
}

int main (int argc, char **argv)
{
    int nArg = 1;
    if (nArg < argc && strcmp (argv[nArg], "-v") == 0)
    {
        s_bVerbose = true;
        nArg++;
    }
    if (nArg + 1 != argc)
    {
        fprintf (stderr, "usage: hfs_check [-v] <image>\n");
        return 3;
    }
    const char *pPath = argv[nArg];

    if (Signature (pPath) == 0xD2D7)
    {
        printf ("unchecked: an MFS volume, which this check does not read\n");
        return 3;
    }
    // A bare volume first, then the first HFS partition; a failure says why
    // the bare volume was refused when it is one.
    static hfsvol Volume;
    hfsvol *pVolume = &Volume;
    const char *pWhy = 0;
    bool bOpen = Open (pVolume, pPath, 0, &pWhy);
    if (!bOpen && Signature (pPath) != 0x4244)
    {
        bOpen = Open (pVolume, pPath, 1, &pWhy);
    }
    if (!bOpen)
    {
        if (Signature (pPath) != 0x4244)
        {
            printf ("unchecked: no HFS volume found (%s)\n", pWhy != 0 ? pWhy : "no reason given");
            return 3;
        }
        printf ("bad: the volume cannot be read\n");
        if (s_bVerbose)
        {
            fprintf (stderr, "bad: the volume cannot be read: %s\n", pWhy != 0 ? pWhy : "?");
        }
        return 2;
    }

    std::vector<TCatRecord> Cat;
    std::vector<TExtRecord> Ext;
    const TTree Extents = { &pVolume->ext, "extents", false };
    const TTree Catalog = { &pVolume->cat, "catalog", true };
    CheckTree (Extents, 0, &Ext);
    CheckTree (Catalog, &Cat, 0);
    CheckCatalog (pVolume, Cat);
    CheckAllocation (pVolume, Cat, Ext);
    pVolume->vbm = s_pBitmap;  // v_close frees it
    v_close (pVolume);

    for (const std::string &Kind : s_Bad)
    {
        printf ("bad: %s\n", Kind.c_str ());
    }
    for (const std::string &Kind : s_Minor)
    {
        printf ("minor: %s\n", Kind.c_str ());
    }
    if (s_bVerbose)
    {
        fprintf (stderr, "%lu catalog records, %lu extent records\n",
                 (unsigned long) Cat.size (), (unsigned long) Ext.size ());
    }
    return !s_Bad.empty () ? 2 : !s_Minor.empty () ? 1 : 0;
}
