/*
 * okapia_chooser.cpp — the screen that asks which System to start.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "okapia_chooser.h"
#include "okapia_icons.h"
#include "okapia_page.h"
#include "okapia_screen.h"
#include "okapia_strings.h"

#include <string.h>

// The screen's own array. Laid out once and then only restated, so that the
// list keeps pointing at the same rows while the user works.
static const unsigned MAX_WIDGETS = 24;
static TWidget s_Widgets[MAX_WIDGETS];
static TPage   s_Page;

// What each row says, and what the selected volume's line says underneath. Both
// are rebuilt in place, so nothing has to be laid out again when a tick box
// changes what a volume is.
//
// One more row than there are volumes: the first is the command that makes one.
// It is in the list rather than beside it because what it makes appears in the
// list — and it is first because the volumes below it come and go while it
// never does, so its place is the one thing on the screen that never moves.
static TListItem s_Items[CHOOSER_MAX + 1];
static char      s_Rows[CHOOSER_MAX][72];
static char      s_SystemCol[CHOOSER_MAX][32];
static char      s_Detail[96];
static char      s_Rom[96];

static const int RowAction = 0;

// The list is indexed by row and everything else by volume, and the two differ
// by one. They are converted here and nowhere else: an index that means two
// things depending on where you read it is the bug this pair exists to make
// impossible.
static int VolumeOf (int nRow)    { return nRow <= RowAction ? -1 : nRow - 1; }
static int RowOf    (int nVolume) { return nVolume < 0 ? RowAction : nVolume + 1; }

// The components the rest of this file needs to reach again.
static int s_nList     = -1;
static int s_nDetail   = -1;
static int s_nRom      = -1;
static int s_nEngine   = -1;
static int s_nFast     = -1;

// The two answers the emulator popup offers, in the order TChooserCPU numbers
// them minus the two that are not answers: index 0 is CPU68k, index 1 is
// CPUPowerPC.
static TListItem s_EngineItems[2];

// And the three the mount popup offers, in the order TChooserMount numbers
// them, so the index is the value and neither has to be translated into the
// other.
static TListItem s_MountItems[3];

// The columns of the list, a table read left to right as Extensions Manager's
// was: whether the volume is mounted (a verb, the tick that does it), its icon
// and name, its System, how it is mounted, and whether it starts the Macintosh.
// Each row answers for itself, so the whole card can be taken in at a glance
// and set without looking away from the row one is reading.
enum { ColMounted = 1, ColSystem = 2, ColMountAs = 3, ColStartup = 4 };
static TListColumn s_Columns[LIST_COLUMNS];

// Each heading and the order it stands for, 0 being the name's: the one table
// both ways go through.
static const TChooserSort SortOfColumn[LIST_COLUMNS + 1] =
    { SortName, SortMounted, SortSystem, SortMountAs, SortStartup };

static int ColumnOfSort (TChooserSort Sort)
{
    for (unsigned c = 0; c <= LIST_COLUMNS; c++)
    {
        if (SortOfColumn[c] == Sort)
        {
            return (int) c;
        }
    }
    return -1;
}

// The name, and in its own column the System and the processor it is built
// for: "7.1.2, 68k". What is wrong with the volume (in use) is said on the line
// under the list, about the selected row; how it is mounted has its column.
static void RowText (const TChooser *pChooser, unsigned i)
{
    const TChooserVolume *p = &pChooser->Volumes[i];
    StrAppend (s_Rows[i], sizeof s_Rows[i], 0, p->Name);

    char *pOut = s_SystemCol[i];
    if (p->System[0] == '\0')
    {
        StrAppend (pOut, sizeof s_SystemCol[i], 0, "—");
        return;
    }
    unsigned n = StrAppend (pOut, sizeof s_SystemCol[i], 0, p->System);
    static const TStringId Chip[] =
        { StrCpu68k, StrCpu68k, StrCpuPowerpc, StrCpuUniversal };
    if (p->CPU != CPUUnknown)
    {
        n = StrAppend (pOut, sizeof s_SystemCol[i], n, ", ");
        n = StrAppend (pOut, sizeof s_SystemCol[i], n, Str (Chip[p->CPU]));
    }
    // System 6: the Macintosh it starts sees 8 MB at most, which is worth
    // knowing before choosing it rather than after.
    if (p->bAddr24)
    {
        n = StrAppend (pOut, sizeof s_SystemCol[i], n, ", ");
        StrAppend (pOut, sizeof s_SystemCol[i], n, Str (StrAddressing24));
    }
}

// The line under the list: what the selected volume is, in numbers.
static void DetailText (const TChooser *pChooser, int nSel)
{
    s_Detail[0] = '\0';
    if (nSel < 0 || nSel >= (int) pChooser->nCount)
    {
        return;
    }
    const TChooserVolume *p = &pChooser->Volumes[nSel];
    unsigned n = StrAppend (s_Detail, sizeof s_Detail, 0, p->Path);
    n = StrAppend (s_Detail, sizeof s_Detail, n, " · ");
    // Free space is a number one reads before writing something, so a CD-ROM is
    // asked its size instead: "0 MB free" is true of every disc ever pressed and
    // tells nobody anything. Same for the clean bit, which nothing can dirty.
    if (p->Mount == MountCD)
    {
        n = StrAppendNumber (s_Detail, sizeof s_Detail, n, p->nTotalKB / 1024);
        n = StrAppend (s_Detail, sizeof s_Detail, n, " ");
        StrAppend (s_Detail, sizeof s_Detail, n, Str (StrUnitMb));
        return;
    }
    n = StrAppendNumber (s_Detail, sizeof s_Detail, n, p->nFreeKB / 1024);
    n = StrAppend (s_Detail, sizeof s_Detail, n, " ");
    n = StrAppend (s_Detail, sizeof s_Detail, n, Str (StrMbFree));
    n = StrAppend (s_Detail, sizeof s_Detail, n, " · ");
    StrAppend (s_Detail, sizeof s_Detail, n, p->bClean ? Str (StrVolumeClean)
                                                    : Str (StrVolumeInUse));
}

// Which ROM the selected volume would start with, in the order the engines
// take them (kernel_ppc.cpp, main_okapia.cpp): for the PowerPC, `romppc` when the
// card holds it, then the volume's own "Mac OS ROM", then `rom`; for the 68k,
// `rom`. Shown beside the emulator because the two answers go together: the
// emulator decides which ROM, and the ROM is what the Macintosh will be.
static void RomText (const TChooser *pChooser, int nSel)
{
    s_Rom[0] = '\0';
    if (nSel < 0 || nSel >= (int) pChooser->nCount)
    {
        return;
    }
    const TChooserVolume *p = &pChooser->Volumes[nSel];
    const char *pFile = 0, *pName = "", *pVersion = "";
    bool bOwn = false;
    if (p->Engine == CPUPowerPC && pChooser->RomPowerPC[0] != '\0'
        && !(pChooser->bVolumeRomFirst && p->Rom[0] != '\0'))
    {
        pFile    = pChooser->RomPowerPC;
        pName    = pChooser->RomPowerPCName;
        pVersion = pChooser->RomPowerPCVersion;
    }
    else if (p->Engine == CPUPowerPC && p->Rom[0] != '\0')
    {
        pFile = p->Rom;
        bOwn  = true;
    }
    else if (p->nRom68k >= 1 && p->nRom68k <= 2 && pChooser->Rom68kOld[p->nRom68k - 1][0] != '\0')
    {
        // A System before 7.0 on the SE's or the Mac II's (kernel.cpp, ChooseRom)
        pFile    = pChooser->Rom68kOld[p->nRom68k - 1];
        pName    = pChooser->Rom68kOldName[p->nRom68k - 1];
        pVersion = pChooser->Rom68kOldVersion[p->nRom68k - 1];
    }
    else if (pChooser->Rom68k[0] != '\0')
    {
        pFile    = pChooser->Rom68k;
        pName    = pChooser->Rom68kName;
        pVersion = pChooser->Rom68kVersion;
    }
    unsigned n = StrAppend (s_Rom, sizeof s_Rom, 0, Str (StrRomIs));
    n = StrAppend (s_Rom, sizeof s_Rom, n, " ");
    if (pFile == 0)
    {
        StrAppend (s_Rom, sizeof s_Rom, n, Str (StrRomNone));
        return;
    }
    // A ROM on the card by what it says of itself, its file after it:
    // "Quadra 650 $067C.23F2 (okapia.rom)". A card path is "/name": the slash
    // says nothing on a screen about one card.
    const char *pBase = pFile[0] == '/' ? pFile + 1 : pFile;
    if (pName[0] != '\0' || pVersion[0] != '\0')
    {
        n = StrAppend (s_Rom, sizeof s_Rom, n, pName);
        if (pName[0] != '\0' && pVersion[0] != '\0')
        {
            n = StrAppend (s_Rom, sizeof s_Rom, n, " ");
        }
        n = StrAppend (s_Rom, sizeof s_Rom, n, pVersion);
        n = StrAppend (s_Rom, sizeof s_Rom, n, " (");
        n = StrAppend (s_Rom, sizeof s_Rom, n, pBase);
        n = StrAppend (s_Rom, sizeof s_Rom, n, ")");
    }
    else
    {
        n = StrAppend (s_Rom, sizeof s_Rom, n, pBase);
    }
    // Its version beside its name, as the Finder's Get Info gives it: the
    // Mac OS ROM file changed with nearly every System from 8.5 on (8.5's is
    // 1.1.2), and a System wants its own or a later one.
    if (bOwn && p->RomVersion[0] != '\0')
    {
        n = StrAppend (s_Rom, sizeof s_Rom, n, " ");
        n = StrAppend (s_Rom, sizeof s_Rom, n, p->RomVersion);
    }
    if (bOwn)
    {
        n = StrAppend (s_Rom, sizeof s_Rom, n, " ");
        StrAppend (s_Rom, sizeof s_Rom, n, Str (StrRomOfVolume));
    }
}

static TWidget *Add (TWidgetType Type, const TRect &rRect, const char *pText, unsigned nState)
{
    return PageAdd (&s_Page, Type, rRect, pText, nState);
}

unsigned ChooserWidgets (TWidget **ppList)
{
    *ppList = s_Widgets;
    return s_Page.nCount;
}

bool ChooserOverflowed (void)
{
    return s_Page.Layout.bOverflow;
}

// Which *volume* is selected, so the answer means the same thing everywhere. A
// selection sitting on the command row is no volume at all, and says so.
int ChooserSelected (void)
{
    return s_nList < 0 ? -1 : VolumeOf (s_Widgets[s_nList].nChoice);
}

// "9.0.4" as 904, "8.6" as 860; -1 for no System at all.
static int SystemOrder (const char *p)
{
    if (*p == '\0')
    {
        return -1;
    }
    int nPart[3] = { 0, 0, 0 };
    for (unsigned i = 0; i < 3 && *p != '\0'; i++)
    {
        while (*p >= '0' && *p <= '9')
        {
            nPart[i] = nPart[i] * 10 + (*p++ - '0');
        }
        if (*p == '.')
        {
            p++;
        }
    }
    return nPart[0] * 10000 + nPart[1] * 100 + nPart[2];
}

static int CompareText (const char *a, const char *b)
{
    for (;; a++, b++)
    {
        int ca = (unsigned char) *a, cb = (unsigned char) *b;
        ca = ca >= 'A' && ca <= 'Z' ? ca + 32 : ca;
        cb = cb >= 'A' && cb <= 'Z' ? cb + 32 : cb;
        if (ca != cb || ca == 0)
        {
            return ca - cb;
        }
    }
}

// Negative when a goes before b. bStartupA and bStartupB because whether a
// volume is the startup one is the model's, not the volume's.
static int CompareVolumes (const TChooser *pChooser, const TChooserVolume *a, bool bStartupA,
                           const TChooserVolume *b, bool bStartupB)
{
    int n = 0;
    switch (pChooser->Sort)
    {
    case SortSystem:
        {
            const int sa = SystemOrder (a->System), sb = SystemOrder (b->System);
            if ((sa < 0) != (sb < 0))
            {
                return sa < 0 ? 1 : -1;     // no System last, either way
            }
            n = sa - sb;
        }
        break;
    case SortName:      break;
    case SortMounted:   n = (int) b->bMounted - (int) a->bMounted; break;
    case SortMountAs:   n = (int) a->Mount - (int) b->Mount; break;
    case SortStartup:   n = (int) bStartupB - (int) bStartupA; break;
    }
    if (n != 0)
    {
        return pChooser->bSortDown ? -n : n;
    }
    n = CompareText (a->Name, b->Name);
    if (pChooser->Sort == SortName && pChooser->bSortDown)
    {
        n = -n;
    }
    return n != 0 ? n : CompareText (a->Path, b->Path);
}

void ChooserSort (TChooser *pChooser)
{
    // An insertion sort: thirty-two volumes at most, sorted once when the card
    // is read and once per click, and it keeps equal ones where they were.
    for (unsigned i = 1; i < pChooser->nCount; i++)
    {
        const TChooserVolume Moving = pChooser->Volumes[i];
        const bool bStartup = (int) i == pChooser->nStartup;
        unsigned j = i;
        while (j > 0 && CompareVolumes (pChooser, &Moving, bStartup, &pChooser->Volumes[j - 1],
                                        (int) (j - 1) == pChooser->nStartup) < 0)
        {
            pChooser->Volumes[j] = pChooser->Volumes[j - 1];
            if ((int) (j - 1) == pChooser->nStartup)
            {
                pChooser->nStartup = (int) j;
            }
            j--;
        }
        pChooser->Volumes[j] = Moving;
        if (bStartup)
        {
            pChooser->nStartup = (int) j;
        }
    }
}

void ChooserSettleEngines (TChooser *pChooser)
{
    // The rule in one place: a System built for one processor settles which
    // emulator starts it, and only a universal one leaves the question open.
    for (unsigned i = 0; i < pChooser->nCount; i++)
    {
        TChooserVolume *v = &pChooser->Volumes[i];
        if (v->CPU == CPU68k || v->CPU == CPUPowerPC)
        {
            v->Engine = v->CPU;
        }
        else if (v->Engine != CPU68k && v->Engine != CPUPowerPC)
        {
            // Universal with nothing remembered, or no readable System at all:
            // start with what this kernel already carries, which is the answer
            // that needs no reboot.
            v->Engine = pChooser->Built == CPUPowerPC ? CPUPowerPC : CPU68k;
        }
    }
}

// The era belongs to the icons, never to the chrome around them (§7.12) — so
// this is the one place in the firmware that reads a System version to decide
// what something looks like.
static const TGlyphImage *EraIcon (const char *pSystem)
{
    // System 5's System Folder carries the same little Macintosh as System 6's;
    // before it the Finder drew a folder like any other.
    switch (pSystem[0])
    {
    case '1': case '2': case '3': case '4':
                return &OkapiaIconFolder;
    case '5':
    case '6':   return &OkapiaIconSystem6;
    case '7':   return &OkapiaIconSystem7;
    case '8':   return &OkapiaIconMacOS8;
    case '9':   return &OkapiaIconMacOS9;
    default:    return 0;
    }
}

void ChooserSync (TChooser *pChooser)
{
    const int nSel = ChooserSelected ();
    if (s_nList >= 0)
    {
        s_Widgets[s_nList].nSortColumn = ColumnOfSort (pChooser->Sort);
        s_Widgets[s_nList].bSortDown   = pChooser->bSortDown;
    }

    for (unsigned i = 0; i < pChooser->nCount; i++)
    {
        const TChooserVolume *v = &pChooser->Volumes[i];
        RowText (pChooser, i);
        TListItem *pItem = &s_Items[RowOf ((int) i)];
        pItem->nState = StateNormal;
        // The picture belongs with the words, and both are restated here rather
        // than only where the page is laid out: changing how a volume is
        // mounted does not lay the page out again, so an icon set once showed
        // a disc as a folder and a folder as a disc until the next repaint.
        //
        // A disc says what it is before it says what is on it: the era is the
        // System's, the medium is the volume's, and a row wears one picture.
        pItem->pIcon = v->Mount == MountCD ? &OkapiaIconCdrom : EraIcon (v->System);

        // A volume with no System cannot be a startup disk, and one that is not
        // mounted cannot be either — the mark says so by going grey rather than
        // by refusing when it is pressed.
        //
        // A CD-ROM can, and it is not the list order that says so: the ROM is
        // told which *driver* to start from, through the parameter RAM, which
        // is what ChooserBootDriver() answers. That is how a Macintosh started
        // from a disc, and it is the same setting the C key stood for.
        unsigned nStartup = (!v->bBootable || !v->bMounted) ? StateDisabled : StateNormal;
        if ((int) i == pChooser->nStartup)
        {
            nStartup |= StateChecked;
        }
        pItem->nCell[ColStartup - 1] = nStartup;

        // The startup volume must stay mounted, so its own mark is held down
        // rather than left to be turned off from under it.
        unsigned nMounted = v->bMounted ? StateChecked : StateNormal;
        if ((int) i == pChooser->nStartup)
        {
            nMounted |= StateDisabled;
        }
        pItem->nCell[ColMounted - 1] = nMounted;

        pItem->pCellText[ColSystem - 1]   = s_SystemCol[i];
        pItem->nCell[ColSystem - 1]       = StateNormal;
        pItem->nCellChoice[ColMountAs - 1] = (int) v->Mount;
        pItem->nCell[ColMountAs - 1]      = StateNormal;
    }
    DetailText (pChooser, nSel);

    ChooserSettleEngines (pChooser);
    RomText (pChooser, nSel);

    if (s_nEngine >= 0)
    {
        TWidget *pPopup = &s_Widgets[s_nEngine];
        const bool bAsk = nSel >= 0
                       && pChooser->Volumes[nSel].CPU == CPUUniversal;
        pPopup->nChoice = nSel < 0 ? 0
                        : (pChooser->Volumes[nSel].Engine == CPUPowerPC ? 1 : 0);
        // Shown, and greyed when there is nothing to decide: which emulator is
        // about to run is worth reading even when it was not a choice. But a
        // volume with no System starts nothing, and a greyed line naming an
        // emulator and a ROM for it would say otherwise: the line goes.
        const bool bShown = nSel >= 0
                         && pChooser->Volumes[nSel].bBootable
                         && pChooser->Volumes[nSel].System[0] != '\0';
        const unsigned nState = !bShown ? StateDisabled | StateHidden
                              : bAsk    ? StateNormal : StateDisabled;
        WidgetSetState (pPopup, nState);
        WidgetSetState (&s_Widgets[s_nEngine - 1], nState);
        if (s_nRom >= 0)
        {
            WidgetSetState (&s_Widgets[s_nRom], bShown ? StateNormal : StateHidden);
        }
        if (s_nFast >= 0)
        {
            WidgetSetState (&s_Widgets[s_nFast],
                            !bShown ? StateHidden
                            : pChooser->Volumes[nSel].bFastStart ? StateChecked : StateNormal);
        }
    }

    // Nothing to start from is not an error to report at the last moment: the
    // button that cannot work says so before it is pressed. It is the shared
    // footer's, and this is the one page where the answer can change under it.
    if (s_Page.nStart >= 0)
    {
        WidgetSetState (&s_Widgets[s_Page.nStart],
                        pChooser->nStartup >= 0 || PageChromeRestart ()
                        ? StateDefault : StateDefault | StateDisabled);
    }
}

void ChooserTouch (TScreen *pScreen)
{
    // Not the whole page: a redraw of everything at every event flickered and
    // queued the pointer under QEMU (boot-menu.md, Pitfalls). These are the
    // components ChooserSync() restates beyond the rows themselves.
    ScreenTouch (pScreen, s_nDetail);
    ScreenTouch (pScreen, s_nRom);
    if (s_nEngine >= 0)
    {
        ScreenTouch (pScreen, s_nEngine - 1);
        ScreenTouch (pScreen, s_nEngine);
    }
    ScreenTouch (pScreen, s_nFast);
    ScreenTouch (pScreen, s_Page.nStart);
}

TChooserAction ChooserOperate (TChooser *pChooser, int nIndex, unsigned nCell)
{
    const int nSel = ChooserSelected ();

    if (nIndex == s_nEngine && nSel >= 0)
    {
        // Only a universal System has anything to change, and the popup is
        // already greyed otherwise; the test is here as well because a screen
        // that trusts its own greying is a screen that can be driven past it.
        TChooserVolume *v = &pChooser->Volumes[nSel];
        if (v->CPU == CPUUniversal)
        {
            v->Engine = s_Widgets[s_nEngine].nChoice == 1 ? CPUPowerPC : CPU68k;
        }
        ChooserSync (pChooser);
        return ChooserNothing;
    }

    if (nIndex == s_nFast && nSel >= 0)
    {
        // Hidden, and so out of reach, on a volume with no System; tested here
        // as well for the reason the popup's is.
        TChooserVolume *v = &pChooser->Volumes[nSel];
        if (v->bBootable && v->System[0] != '\0')
        {
            v->bFastStart = !v->bFastStart;
        }
        ChooserSync (pChooser);
        return ChooserNothing;
    }

    // A heading: the same one turns the order round, another sorts by itself,
    // ascending. The selection stays on its volume, wherever that goes, and
    // comes into view: a click that sorted the chosen row off the screen would
    // leave the line under the list describing something nobody can see.
    if (nIndex == s_nList && (nCell & LIST_HEADER_CELL) != 0)
    {
        const unsigned nColumn = nCell & ~LIST_HEADER_CELL;
        if (nColumn <= LIST_COLUMNS)
        {
            const TChooserSort Sort = SortOfColumn[nColumn];
            pChooser->bSortDown = Sort == pChooser->Sort ? !pChooser->bSortDown : false;
            pChooser->Sort = Sort;
            char Chosen[sizeof pChooser->Volumes[0].Path] = "";
            if (nSel >= 0)
            {
                StrAppend (Chosen, sizeof Chosen, 0, pChooser->Volumes[nSel].Path);
            }
            ChooserSort (pChooser);
            for (unsigned i = 0; nSel >= 0 && i < pChooser->nCount; i++)
            {
                if (strcmp (pChooser->Volumes[i].Path, Chosen) == 0)
                {
                    s_Widgets[s_nList].nChoice = RowOf ((int) i);
                    WidgetListReveal (&s_Widgets[s_nList], &s_Page.Theme);
                    break;
                }
            }
        }
        ChooserSync (pChooser);
        return ChooserNothing;
    }

    // The command row, which is the only row that means something when the
    // click lands on the row itself rather than on one of its marks.
    if (nIndex == s_nList && nCell == 0 && s_Widgets[s_nList].nChoice == RowAction)
    {
        ChooserSync (pChooser);
        return ChooserNewVolume;
    }

    if (nIndex != s_nList || nCell == 0 || nSel < 0)
    {
        ChooserSync (pChooser);
        return ChooserNothing;
    }
    TChooserVolume *p = &pChooser->Volumes[nSel];

    if (nCell == ColStartup)
    {
        // It behaves as one of a set and not as a switch: a machine has to
        // start from something, so choosing this one is all it can mean.
        pChooser->nStartup = nSel;
        p->bMounted = true;
    }
    else if (nCell == ColMountAs)
    {
        const int nPick = s_Widgets[s_nList].nCellPick;
        p->Mount = nPick == (int) MountCD ? MountCD
                 : (nPick == (int) MountHDReadOnly ? MountHDReadOnly : MountHD);
    }
    else if (nCell == ColMounted)
    {
        p->bMounted = !p->bMounted;
        if (!p->bMounted && pChooser->nStartup == nSel)
        {
            pChooser->nStartup = -1;
        }
    }
    ChooserSync (pChooser);
    return ChooserNothing;
}

unsigned ChooserDiskLines (const TChooser *pChooser, char Lines[][CHOOSER_LINE],
                           unsigned nMax)
{
    unsigned n = 0;
    // The startup volume first. Everything else keeps the order the card gave
    // it, which is the order the user has been reading all along.
    for (int nPass = 0; nPass < 2 && n < nMax; nPass++)
    {
        for (unsigned i = 0; i < pChooser->nCount && n < nMax; i++)
        {
            const TChooserVolume *v = &pChooser->Volumes[i];
            const bool bFirst = (int) i == pChooser->nStartup;
            if (!v->bMounted || v->Mount == MountCD || bFirst != (nPass == 0))
            {
                continue;
            }
            unsigned nAt = 0;
            if (v->Mount == MountHDReadOnly)
            {
                nAt = StrAppend (Lines[n], CHOOSER_LINE, nAt, "*");
            }
            StrAppend (Lines[n], CHOOSER_LINE, nAt, v->Path);
            n++;
        }
    }
    return n;
}

unsigned ChooserCdromLines (const TChooser *pChooser, char Lines[][CHOOSER_LINE],
                            unsigned nMax)
{
    unsigned n = 0;
    // No `*`: CDROMInit() opens every one of them read-only whatever the line
    // says (cdrom.cpp:324). The startup volume first, on the same two passes as
    // the disks — `bootdriver` names the driver and not the drive, so with two
    // discs the order is all that is left to say which of them is meant.
    for (int nPass = 0; nPass < 2 && n < nMax; nPass++)
    {
        for (unsigned i = 0; i < pChooser->nCount && n < nMax; i++)
        {
            const TChooserVolume *v = &pChooser->Volumes[i];
            const bool bFirst = (int) i == pChooser->nStartup;
            if (!v->bMounted || v->Mount != MountCD || bFirst != (nPass == 0))
            {
                continue;
            }
            StrAppend (Lines[n], CHOOSER_LINE, 0, v->Path);
            n++;
        }
    }
    return n;
}

int ChooserBootDriver (const TChooser *pChooser)
{
    if (pChooser->nStartup < 0 || pChooser->nStartup >= (int) pChooser->nCount)
    {
        return 0;
    }
    return pChooser->Volumes[pChooser->nStartup].Mount == MountCD
         ? CHOOSER_BOOT_CDROM : 0;
}

unsigned ChooserEngineLines (const TChooser *pChooser, char Lines[][CHOOSER_LINE],
                             unsigned nMax)
{
    unsigned n = 0;
    for (unsigned i = 0; i < pChooser->nCount && n < nMax; i++)
    {
        const TChooserVolume *v = &pChooser->Volumes[i];
        // Only where there was a question. Writing a line for a System that
        // can only run one way stores an answer that the next System on that
        // path would contradict, and the file would then be wrong rather than
        // merely redundant.
        if (v->CPU != CPUUniversal)
        {
            continue;
        }
        unsigned nAt = StrAppend (Lines[n], CHOOSER_LINE, 0, v->Path);
        nAt = StrAppend (Lines[n], CHOOSER_LINE, nAt, " ");
        StrAppend (Lines[n], CHOOSER_LINE, nAt,
                   v->Engine == CPUPowerPC ? "powerpc" : "68k");
        n++;
    }
    return n;
}

int ChooserEngineLinePath (const char *pLine)
{
    int nLast = -1;
    for (int i = 0; pLine[i] != '\0'; i++)
    {
        nLast = pLine[i] == ' ' ? i : nLast;
    }
    return nLast;
}

unsigned ChooserFastStartLines (const TChooser *pChooser, char Lines[][CHOOSER_LINE],
                                unsigned nMax)
{
    unsigned n = 0;
    for (unsigned i = 0; i < pChooser->nCount && n < nMax; i++)
    {
        if (pChooser->Volumes[i].bFastStart)
        {
            StrAppend (Lines[n], CHOOSER_LINE, 0, pChooser->Volumes[i].Path);
            n++;
        }
    }
    return n;
}

TChooserCPU ChooserStartupEngine (const TChooser *pChooser)
{
    if (pChooser->nStartup < 0 || pChooser->nStartup >= (int) pChooser->nCount)
    {
        return pChooser->Built;
    }
    const TChooserVolume *v = &pChooser->Volumes[pChooser->nStartup];
    return v->Engine == CPUPowerPC ? CPUPowerPC : CPU68k;
}

void ChooserDraw (TSurface *pSurface, TChooser *pChooser)
{
    // The window's first page: the tabs, the footer and Start come with it.
    PageBeginTabbed (&s_Page, pSurface, s_Widgets, MAX_WIDGETS, PageTabSystem);
    const TTheme *pTheme = &s_Page.Theme;
    TLayout &Layout = s_Page.Layout;

    // Two lines taken off the bottom, so the list gets everything that is
    // left: which emulator and ROM start the selected volume, and above it what
    // the volume is — its file, its size, whether it is in use.
    //
    // Which emulator starts the selected volume. On the main screen and not
    // behind the settings, for the same reason the information button is: it
    // belongs to the volume one is looking at, and a page reached in two clicks
    // is a page nobody opens at that moment. The ROM beside it changes with it.
    s_EngineItems[0].pText = Str (StrEmulator68k);
    s_EngineItems[1].pText = Str (StrEmulatorPowerpc);
    {
        unsigned nPopup = 0;
        for (const TListItem &Item : s_EngineItems)
        {
            const unsigned nText = GfxTextWidth (pTheme->pBodyFont, Item.pText);
            nPopup = nText > nPopup ? nText : nPopup;
        }
        // Its padding on both sides and the triangle's square at the right.
        nPopup += 2 * pTheme->M.nButtonPadX + pTheme->M.nButtonHeight;

        TRow Band;
        RowBegin (&Band, pTheme,
                  LayoutRowBottom (&Layout, pTheme->M.nButtonHeight, StateFocused));
        Add (WidgetLabel, RowNext (&Band, GfxTextWidth (pTheme->pBodyFont, Str (StrEmulator)),
                                   StateNormal),
             Str (StrEmulator), StateNormal);
        s_nEngine = (int) s_Page.nCount;
        TWidget *pPopup = PageAdd (&s_Page, WidgetPopup, RowNext (&Band, nPopup, StateFocused),
                                   0, StateNormal);
        pPopup->pItems = s_EngineItems;
        pPopup->nItems = 2;
        // Fast start at the right end, the ROM taking what is between: both
        // are about how this volume starts, and the box goes with the volume.
        const unsigned nFast = pTheme->M.nCheckSize + pTheme->M.nGap
                             + GfxTextWidth (pTheme->pBodyFont, Str (StrFastStart));
        TRect Fast = RowLast (&Band, nFast, StateFocused);
        Fast = Rect (Fast.nX,
                     Fast.nY + (int) (pTheme->M.nButtonHeight - pTheme->M.nCheckSize) / 2,
                     Fast.nWidth, pTheme->M.nCheckSize);
        s_nFast = (int) s_Page.nCount;
        Add (WidgetCheckbox, Fast, Str (StrFastStart), StateNormal);
        s_nRom = (int) s_Page.nCount;
        Add (WidgetLabel, RowRest (&Band, StateNormal), s_Rom, StateNormal);
    }
    LayoutRowGapBottom (&Layout);

    s_nDetail = (int) s_Page.nCount;
    Add (WidgetLabel, LayoutRowBottom (&Layout, pTheme->M.nLineHeight, StateNormal),
         s_Detail, StateNormal);
    LayoutSectionGapBottom (&Layout);

    // And the list takes what is left, which is the point of claiming both ends
    // first: it grows with the screen instead of being given a number.

    s_Items[RowAction].pText   = Str (StrNewVolume);
    s_Items[RowAction].pIcon   = 0;
    s_Items[RowAction].nState  = StateNormal;
    s_Items[RowAction].bAction = true;
    for (unsigned i = 0; i < pChooser->nCount && i < CHOOSER_MAX; i++)
    {
        TListItem *pItem = &s_Items[RowOf ((int) i)];
        pItem->pText   = s_Rows[i];
        // The picture is ChooserSync's, which runs at the end of this and again
        // every time the model changes; here only what the layout owns.
        pItem->nState  = StateNormal;
        pItem->bAction = false;
    }
    // How it is mounted: a pop-up in each row, its answers short enough for a
    // table at 640 pixels ("Read-only" where the pop-up under the list used to
    // say "Hard disk, read-only").
    s_MountItems[MountHD].pText         = Str (StrMountHd);
    s_MountItems[MountHDReadOnly].pText = Str (StrReadOnly);
    s_MountItems[MountCD].pText         = Str (StrMountCd);
    unsigned nMountWidth = 0;
    for (const TListItem &Item : s_MountItems)
    {
        const unsigned nText = GfxTextWidth (pTheme->pBodyFont, Item.pText);
        nMountWidth = nText > nMountWidth ? nText : nMountWidth;
    }
    nMountWidth += 2 * pTheme->M.nButtonPadX + pTheme->M.nButtonHeight;
    // The System column as wide as its longest line on this card.
    unsigned nSystemWidth = 0;
    for (unsigned i = 0; i < pChooser->nCount && i < CHOOSER_MAX; i++)
    {
        RowText (pChooser, i);
        const unsigned nText = GfxTextWidth (pTheme->pBodyFont, s_SystemCol[i]);
        nSystemWidth = nText > nSystemWidth ? nText : nSystemWidth;
    }

    s_Columns[ColMounted - 1] = TListColumn ();
    s_Columns[ColMounted - 1].pHeader  = Str (StrMountVerb);
    s_Columns[ColMounted - 1].bLeading = true;
    s_Columns[ColMounted - 1].bSortable = true;
    s_Columns[ColSystem - 1] = TListColumn ();
    s_Columns[ColSystem - 1].pHeader   = Str (StrTabSystem);
    s_Columns[ColSystem - 1].Kind      = ListCellText;
    s_Columns[ColSystem - 1].nWidth    = nSystemWidth;
    s_Columns[ColSystem - 1].bSortable = true;
    s_Columns[ColMountAs - 1] = TListColumn ();
    s_Columns[ColMountAs - 1].pHeader  = Str (StrMountAs);
    s_Columns[ColMountAs - 1].Kind     = ListCellPopup;
    s_Columns[ColMountAs - 1].nWidth   = nMountWidth;
    s_Columns[ColMountAs - 1].pChoices = s_MountItems;
    s_Columns[ColMountAs - 1].nChoices = 3;
    s_Columns[ColMountAs - 1].bSortable = true;
    s_Columns[ColStartup - 1] = TListColumn ();
    s_Columns[ColStartup - 1].pHeader  = Str (StrStartupShort);
    s_Columns[ColStartup - 1].bRadio   = true;
    s_Columns[ColStartup - 1].bSortable = true;

    s_nList = (int) s_Page.nCount;
    TWidget *pList = Add (WidgetList, LayoutRow (&Layout, LayoutRoom (&Layout)
                                                          - 2 * ThemeReach (pTheme,
                                                                            StateFocused),
                                                 StateFocused),
                          0, StateNormal);
    pList->pItems   = s_Items;
    pList->pColumns = s_Columns;
    pList->nColumns = LIST_COLUMNS;
    pList->pNameHeader = Str (StrColumnName);
    pList->nItems   = pChooser->nCount + 1;
    // The startup volume, or the first one — and on a card with no volume at
    // all, the only row there is, which is the one that makes one.
    pList->nChoice  = pChooser->nCount == 0 ? RowAction
                    : RowOf (pChooser->nStartup >= 0 ? pChooser->nStartup : 0);
    // The keyboard starts on the name, where reading starts.
    pList->nCell    = 0;
    // And the row in view: sorted by System, the startup volume can be the
    // last of a dozen, and a page that opened on a selection below its edge
    // described a row nobody could see.
    WidgetListReveal (pList, pTheme);

    ChooserSync (pChooser);
    ChooserRepaint (pSurface);
}

void ChooserRepaint (TSurface *pSurface)
{
    PagePaint (pSurface, &s_Page);
}
