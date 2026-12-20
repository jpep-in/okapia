/*
 * finder_menu_okapia.cpp — Restart and Shut Down for the Finders that lack them.
 *
 * The Finder of System 1.x has neither; that of 2.0 to 3.3 has Shut Down and no
 * Restart. On the SE, which cannot switch itself off, closing the window was
 * the only way out, and that is a pulled plug: the volume stays marked in use.
 * Measured on the test volumes (docs/notes/research/macii-rom.md): the Special
 * menu is the Finder's menu 5 from 1.0 to 3.3; 1.x's ends on its last command,
 * 2.0 to 3.3's on a separator and Shut Down; 4.0's (menu 15) has both.
 *
 * Nothing here reads a word of the System's: the Finder is the application
 * whose name is FinderName ($2E0), the menu is found by its number, what it
 * lacks by its shape (no separator: both; a separator before the last command:
 * Restart). The commands added are in Okapia's language.
 *
 * How: the first _DrawMenuBar of the Finder, reported by the core on the ROMs
 * with no soft power (patches/macemu/0042, ShutDownTrap), appends the commands
 * with _AppendMenu and tail-patches _MenuSelect once a boot, through a stub in
 * the System heap that ends in Okapia's own opcode. Chosen, the command does
 * what Shut Down does: the Macintosh flushes and unmounts every volume itself,
 * from the Finder's event loop, outside any File Manager call; then Okapia
 * quits, or restarts the Macintosh. Okapia never marks a volume itself.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "emul_op.h"
#include "main.h"
#include "m68k.h"
#include "readcpu.h"
#include "newcpu.h"

#include "okapia_circle.h"
#include "okapia_strings.h"

#include <string.h>

static const char FROM[] = "okapia-finder";

extern void MacRestartNow (void);           // emul_op_hook_okapia.cpp

// Okapia's own opcode, at the far end of the range Basilisk gives its own
// (0x7100 upwards): the stub's, which only this file answers.
static const uint16 OKAPIA_EMUL_OP_MENUSELECT = 0x71ff;

static const unsigned SPECIAL_MENU = 5;

// What this boot has done: the patch is in the System heap, which a restart
// makes again; the commands are in the menu, which a Finder launched again
// builds again (and finds them missing).
static uint32 s_nStub;                      // the _MenuSelect tail patch, 0 until placed
static unsigned s_nRestartItem, s_nShutDownItem;   // ours in the Special menu, 0 for none


void FinderMenuArm (void)
{
    s_nStub = 0;
    s_nRestartItem = s_nShutDownItem = 0;
}

/*
 *  Running Mac code from the trap hook
 *
 *  ShutDownTrap is called from Exception(), the trap not yet dispatched: what
 *  runs here must leave every register as it found it. The scratch block sits
 *  below the stack, the code it runs pushes under it.
 */
struct TSaved
{
    uae_u32 Regs[16];
    uae_u16 nSR;
    uaecptr nPC;
};

static void Save (TSaved *p)
{
    for (int i = 0; i < 16; i++) p->Regs[i] = regs.regs[i];
    p->nSR = regs.sr;
    p->nPC = m68k_getpc ();
}

static void Restore (const TSaved *p)
{
    for (int i = 0; i < 16; i++) regs.regs[i] = p->Regs[i];
    regs.sr = p->nSR;
    MakeFromSR ();
    m68k_setpc (p->nPC);
    fill_prefetch_0 ();
}

// UTF-8 to MacRoman as a Pascal string, for the few letters the labels use.
static void PascalMacRoman (uint32 nAt, const char *pText)
{
    static const struct { unsigned nCode; uint8 nMac; } s_Map[] =
    {
        { 0xe9, 0x8e }, { 0xc9, 0x83 }, { 0xe8, 0x8f }, { 0xe0, 0x88 }, { 0xe7, 0x8d },
        { 0xea, 0x90 }, { 0xf4, 0x99 }, { 0xee, 0x94 }, { 0xfb, 0x9e }, { 0xe2, 0x89 },
    };
    unsigned n = 0;
    for (const unsigned char *p = (const unsigned char *) pText; *p != 0 && n < 60; n++)
    {
        unsigned nCode = *p++;
        if ((nCode & 0xe0) == 0xc0 && (*p & 0xc0) == 0x80)
        {
            nCode = ((nCode & 0x1f) << 6) | (*p++ & 0x3f);
        }
        uint8 nMac = nCode < 0x80 ? (uint8) nCode : '?';
        for (const auto &M : s_Map)
        {
            if (M.nCode == nCode) nMac = M.nMac;
        }
        WriteMacInt8 (nAt + 1 + n, nMac);
    }
    WriteMacInt8 (nAt, (uint8) n);
}

// A Pascal toolbox call, its arguments pushed by code written at nCode.
static void Run (uint32 nCode, M68kRegisters *pR)
{
    Execute68k (nCode, pR);
}

/*
 *  The Special menu
 */

// The Finder is the application FinderName names: no word of the System's.
static bool InFinder (void)
{
    const unsigned n = ReadMacInt8 (0x910);             // CurApName
    if (n == 0 || n != ReadMacInt8 (0x2e0) || n > 15)   // FinderName, a Str15
    {
        return false;
    }
    for (unsigned i = 1; i <= n; i++)
    {
        if (ReadMacInt8 (0x910 + i) != ReadMacInt8 (0x2e0 + i)) return false;
    }
    return true;
}

// The menu's handle in MenuList ($A1C): lastMenu, lastRight, a word, then six
// bytes a menu (its handle, its left edge).
static uint32 SpecialMenu (void)
{
    const uint32 hList = ReadMacInt32 (0xa1c);
    if (hList == 0 || ReadMacInt32 (hList) == 0) return 0;
    const uint32 pList = ReadMacInt32 (hList);
    const unsigned nLast = ReadMacInt16 (pList);
    for (unsigned o = 6; o <= nLast && o < 6 * 32; o += 6)
    {
        const uint32 h = ReadMacInt32 (pList + o);
        if (h != 0 && ReadMacInt32 (h) != 0 && ReadMacInt16 (ReadMacInt32 (h)) == SPECIAL_MENU) return h;
    }
    return 0;
}

// Its items, in order: whether each is a separator, as far as 16 of them.
static unsigned Items (uint32 hMenu, bool *pSeparator, uint32 *pAt)
{
    const uint32 m = ReadMacInt32 (hMenu);
    uint32 q = m + 14;
    q += 1 + ReadMacInt8 (q);                           // the title
    unsigned n = 0;
    while (ReadMacInt8 (q) != 0 && n < 16)
    {
        const unsigned l = ReadMacInt8 (q);
        pSeparator[n] = ReadMacInt8 (q + 1) == '-';
        pAt[n] = q;
        n++;
        q += 1 + l + 4;
    }
    return n;
}

// The Mac code, written in the scratch block: _AppendMenu (hMenu, Text).
static void AppendItem (uint32 nScratch, uint32 hMenu, const char *pText)
{
    const uint32 nText = nScratch + 64;
    PascalMacRoman (nText, pText);
    static const uint16 Code[] =
    {
        0x2f3c, 0, 0,               // move.l #hMenu,-(sp)
        0x4879, 0, 0,               // pea    Text
        0xa933,                     // _AppendMenu
        0x4e75,                     // rts
    };
    for (unsigned i = 0; i < sizeof Code / sizeof Code[0]; i++) WriteMacInt16 (nScratch + 2 * i, Code[i]);
    WriteMacInt32 (nScratch + 2, hMenu);
    WriteMacInt32 (nScratch + 8, nText);
    M68kRegisters r;
    memset (&r, 0, sizeof r);
    Run (nScratch, &r);
}

// Two items exchanged in place: what follows the last one does not move, the
// two together being as long as before. Restart goes before Shut Down, as the
// Finder of 4.0 puts them.
static void SwapLastTwo (uint32 hMenu)
{
    bool Sep[16];
    uint32 At[16];
    const unsigned n = Items (hMenu, Sep, At);
    if (n < 2) return;
    const uint32 a = At[n - 2], b = At[n - 1];
    const unsigned la = 1 + ReadMacInt8 (a) + 4, lb = 1 + ReadMacInt8 (b) + 4;
    uint8 Buf[160];
    if (la + lb > sizeof Buf) return;
    for (unsigned i = 0; i < la; i++) Buf[lb + i] = ReadMacInt8 (a + i);
    for (unsigned i = 0; i < lb; i++) Buf[i] = ReadMacInt8 (b + i);
    for (unsigned i = 0; i < la + lb; i++) WriteMacInt8 (a + i, Buf[i]);
}

// The tail patch: _MenuSelect called through, its answer handed to Okapia's
// opcode, then to the caller.
static bool PlaceStub (uint32 nScratch)
{
    M68kRegisters r;
    memset (&r, 0, sizeof r);
    r.d[0] = 64;
    Execute68kTrap (0xa51e, &r);                        // _NewPtr ,SYS
    const uint32 nStub = r.a[0];
    if ((int16) r.d[0] != 0 || nStub == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "No room in the System heap for the menu patch");
        return false;
    }
    memset (&r, 0, sizeof r);
    r.d[0] = 0x13d;                                     // _MenuSelect
    Execute68kTrap (0xa746, &r);                        // _GetToolTrapAddress
    const uint32 nOriginal = r.a[0];

    static const uint16 Code[] =
    {
        0x42a7,                     // clr.l   -(sp)            the answer's room
        0x2f2f, 0x0008,             // move.l  8(sp),-(sp)      startPt
        0x4eb9, 0, 0,               // jsr     original
        OKAPIA_EMUL_OP_MENUSELECT,  // Okapia reads the answer at (sp), may change it
        0x2f5f, 0x0008,             // move.l  (sp)+,8(sp)      into the caller's
        0x205f,                     // move.l  (sp)+,a0         return address
        0x588f,                     // addq.l  #4,sp            startPt
        0x4ed0,                     // jmp     (a0)
    };
    for (unsigned i = 0; i < sizeof Code / sizeof Code[0]; i++) WriteMacInt16 (nStub + 2 * i, Code[i]);
    WriteMacInt32 (nStub + 8, nOriginal);

    memset (&r, 0, sizeof r);
    r.d[0] = 0x13d;
    r.a[0] = nStub;
    Execute68kTrap (0xa647, &r);                        // _SetToolTrapAddress
    s_nStub = nStub;
    CLogger::Get ()->Write (FROM, LogNotice, "_MenuSelect patched at %08x (was %08x)", nStub, nOriginal);
    (void) nScratch;
    return true;
}

static void AddCommands (void)
{
    const uint32 hMenu = SpecialMenu ();
    if (hMenu == 0) return;
    bool Sep[16];
    uint32 At[16];
    const unsigned n = Items (hMenu, Sep, At);
    // Its shape, never its words. No separator at all: 1.x's, both missing.
    // A separator just before the last command (Shut Down): 2.0 to 3.3's,
    // Restart missing. Anything else — ours already in, a later Finder's —
    // is left alone. A Finder launched again builds its menu again, and gets
    // them again.
    bool bAnySep = false;
    for (unsigned i = 0; i < n; i++) bAnySep = bAnySep || Sep[i];
    const bool bBoth = n > 0 && n < 14 && !bAnySep;
    const bool bRestartOnly = n >= 2 && n < 15 && Sep[n - 2] && !Sep[n - 1];
    if (!bBoth && !bRestartOnly)
    {
        return;
    }

    TSaved Saved;
    Save (&Saved);
    m68k_areg (regs, 7) -= 256;
    const uint32 nScratch = m68k_areg (regs, 7);
    if (s_nStub != 0 || PlaceStub (nScratch))
    {
        if (bBoth)
        {
            AppendItem (nScratch, hMenu, "(-");
            AppendItem (nScratch, hMenu, Str (StrMacRestart));
            AppendItem (nScratch, hMenu, Str (StrMacShutDown));
            s_nRestartItem = n + 2;
            s_nShutDownItem = n + 3;
        }
        else
        {
            AppendItem (nScratch, hMenu, Str (StrMacRestart));
            SwapLastTwo (hMenu);
            // The Finder's own Shut Down, one further down, is ours too: 2.0's
            // and 2.1's do nothing from a hard disk, and the shape that says
            // which Finder this is is the same from 2.0 to 3.3.
            s_nRestartItem = n;
            s_nShutDownItem = n + 1;
        }
        CLogger::Get ()->Write (FROM, LogNotice, "Special menu: %s added (items %u and %u)",
                                bBoth ? "Restart and Shut Down" : "Restart (and Shut Down taken over)",
                                s_nRestartItem, s_nShutDownItem);
    }
    Restore (&Saved);
}

/*
 *  The commands
 */

// What Shut Down does, the Macintosh doing it: every volume flushed, and only
// if all were, every volume unmounted. Answers false when a flush failed: the
// Macintosh then carries on, nothing unmounted.
static bool UnmountAll (void)
{
    m68k_areg (regs, 7) -= 128;
    const uint32 pb = m68k_areg (regs, 7);

    // Every open resource file written first, as closing it would: the
    // Finder 1.x's DeskTop otherwise keeps a map the file never got, the
    // volume is flushed past it, and the next Finder calls the disk damaged
    // ("needs minor repairs", documents moved out of their folders). The maps
    // in TopMapHndl ($A50), each naming the next at 16, its file at 20 and
    // its attributes at 22.
    {
        int16 Files[32];
        unsigned nFiles = 0;
        for (uint32 h = ReadMacInt32 (0xa50); h != 0 && ReadMacInt32 (h) != 0 && nFiles < 32;
             h = ReadMacInt32 (ReadMacInt32 (h) + 16))
        {
            const uint32 m = ReadMacInt32 (h);
            const int16 nFile = (int16) ReadMacInt16 (m + 20);
            // The Finder 1.x keeps its DeskTop's map read-only (attributes
            // $80) with changes waiting ($20), and writes it as it closes it:
            // the lock lifted on a file that is neither the System nor the
            // application, the Resource Manager writes it as the close would.
            const uint16 nAttr = ReadMacInt16 (m + 22);
            if (nFile != 2 && nFile != (int16) ReadMacInt16 (0x900) && (nAttr & 0xa000) == 0xa000)
            {
                WriteMacInt16 (m + 22, nAttr & ~0x8000);
            }
            // The application's own is read-only, and so is a map with nothing
            // waiting: neither has anything to write (-199 otherwise).
            if (nFile != (int16) ReadMacInt16 (0x900) && (ReadMacInt16 (m + 22) & 0x8000) == 0)
            {
                Files[nFiles++] = nFile;
            }
        }
        for (unsigned i = 0; i < nFiles; i++)
        {
            static const uint16 Code[] =
            {
                0x3f3c, 0,                  // move.w #refNum,-(sp)
                0xa999,                     // _UpdateResFile
                0x4e75,                     // rts
            };
            for (unsigned k = 0; k < sizeof Code / sizeof Code[0]; k++) WriteMacInt16 (pb + 2 * k, Code[k]);
            WriteMacInt16 (pb + 2, (uint16) Files[i]);
            M68kRegisters r;
            memset (&r, 0, sizeof r);
            Run (pb, &r);
            const int16 nErr = (int16) ReadMacInt16 (0xa60);    // ResErr
            if (nErr != 0)
            {
                CLogger::Get ()->Write (FROM, LogWarning, "Resource file %d: _UpdateResFile %d", Files[i], nErr);
            }
        }
        CLogger::Get ()->Write (FROM, LogNotice, "%u resource file(s) written", nFiles);
    }

    int16 Refs[32];
    unsigned nVols = 0;
    for (uint32 v = ReadMacInt32 (0x358); v != 0 && nVols < 32; v = ReadMacInt32 (v))   // VCBQHdr.qHead
    {
        Refs[nVols++] = (int16) ReadMacInt16 (v + 78);  // vcbVRefNum
    }
    for (int nPass = 0; nPass < 2; nPass++)
    {
        for (unsigned i = 0; i < nVols; i++)
        {
            Mac_memset (pb, 0, 64);
            WriteMacInt16 (pb + 22, (uint16) Refs[i]);  // ioVRefNum
            M68kRegisters r;
            memset (&r, 0, sizeof r);
            r.a[0] = pb;
            Execute68kTrap (nPass == 0 ? 0xa013 : 0xa00e, &r);     // _FlushVol, _UnmountVol
            const int16 nErr = (int16) r.d[0];
            if (nErr != 0)
            {
                CLogger::Get ()->Write (FROM, nPass == 0 ? LogError : LogWarning, "Volume %d: %s %d", Refs[i],
                                        nPass == 0 ? "_FlushVol" : "_UnmountVol", nErr);
                if (nPass == 0) return false;
            }
        }
    }
    CLogger::Get ()->Write (FROM, LogNotice, "%u volume(s) flushed and unmounted", nVols);
    return true;
}

bool FinderMenuEmulOp (uint16 opcode, M68kRegisters *r)
{
    if (opcode != OKAPIA_EMUL_OP_MENUSELECT)
    {
        return false;
    }
    const uint32 nAnswer = ReadMacInt32 (r->a[7]);
    const unsigned nMenu = nAnswer >> 16, nItem = nAnswer & 0xffff;
    if (nMenu != SPECIAL_MENU || nItem == 0 || !InFinder ())
    {
        return true;
    }
    if (nItem != s_nRestartItem && nItem != s_nShutDownItem)
    {
        return true;
    }
    const bool bRestart = nItem == s_nRestartItem;
    CLogger::Get ()->Write (FROM, LogNotice, "%s chosen in the Finder", bRestart ? "Restart" : "Shut Down");
    WriteMacInt32 (r->a[7], 0);                         // the Finder hears of no choice
    // The registers the opcode returns are r's: what the calls below change in
    // the core's own is put back by m68k_emulop().
    if (!UnmountAll ())
    {
        return true;
    }
    if (bRestart)
    {
        MacRestartNow ();
    }
    else
    {
        QuitEmulator ();
    }
    return true;
}

/*
 *  The traps a ROM with no soft power reports (patches/macemu/0042)
 */
extern "C" void __real__Z12ShutDownTraptjj (uint16 opcode, uint32 sp, uint32 d0);

extern "C" void __wrap__Z12ShutDownTraptjj (uint16 opcode, uint32 sp, uint32 d0)
{
    __real__Z12ShutDownTraptjj (opcode, sp, d0);
    if ((opcode & 0xfbff) == 0xa937 && InFinder ())     // _DrawMenuBar
    {
        AddCommands ();
    }
}
