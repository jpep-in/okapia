/*
 * okapia_newvolume.cpp — see okapia_newvolume.h.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "okapia_newvolume.h"
#include "okapia_layout.h"
#include "okapia_page.h"
#include "okapia_screen.h"
#include "okapia_strings.h"

#include <string.h>

static const unsigned MAX_WIDGETS = 14;
static TWidget s_Widgets[MAX_WIDGETS];
static TPage   s_Page;

static int s_nName   = -1;
static int s_nSize   = -1;              // the field
static int s_nSlider = -1;
static int s_nCreate = -1;
static int s_nCancel = -1;
static int s_nNote   = -1;

// The note under the buttons, rebuilt in place: a component keeps the pointer
// it was given and is redrawn from it long after the layout has finished.
static char s_Note[64];

// The names under the slider's ticks: each stop's size, in megabytes like the
// field beside it, or in gigabytes when it is a whole number of them ("1 Go"
// reads at a glance where "1024" has to be worked out). Rebuilt with the
// stops, kept here because the slider holds the pointers.
static char        s_StopText[NEWVOLUME_SIZES][12];
static const char *s_StopLabels[NEWVOLUME_SIZES];

// Where the slider was the last time the field was brought in step with it, so
// a change can be told apart: the thumb moved, or the number was typed.
static unsigned s_nSliderShown;

// It interrupts, so it is allowed to be its own shape — and it asks two things,
// so it is the width of a question and not of a page. The height is the two
// rows plus the bands around them and nothing spare: at 204 the checks go red,
// which is the measurement that set it rather than a guess (184 before the
// slider's legend added its 18, ThemeSliderLegend() at 1:1).
static const unsigned SHEET_WIDTH  = 460;
static const unsigned SHEET_HEIGHT = 210;

unsigned NewVolumeWidgets (TWidget **ppList)
{
    *ppList = s_Widgets;
    return s_Page.nCount;
}

bool NewVolumeOverflowed (void)
{
    return s_Page.Layout.bOverflow;
}

TRect NewVolumeDialog (void)
{
    return s_Page.Dialog;
}

unsigned long NewVolumeSizeMB (const TNewVolume *pNew)
{
    unsigned long n = 0;
    const char *p = pNew->SizeText;
    if (*p == '\0')
    {
        return 0;
    }
    for (; *p != '\0'; p++)
    {
        if (*p < '0' || *p > '9' || n > 100000)
        {
            return 0;
        }
        n = n * 10 + (unsigned long) (*p - '0');
    }
    return n;
}

static unsigned long LargestMB (const TNewVolume *pNew)
{
    return pNew->nSizes == 0 ? 0 : pNew->SizeMB[pNew->nSizes - 1];
}

static bool SizeAllowed (const TNewVolume *pNew)
{
    const unsigned long n = NewVolumeSizeMB (pNew);
    return pNew->nSizes != 0 && n >= NEWVOLUME_MIN_MB && n <= LargestMB (pNew);
}

bool NewVolumeReady (const TNewVolume *pNew)
{
    // A size the card can give, and a name to call it. libhfs refuses an empty
    // volume name outright (hfs.c:58), so the button that would produce one is
    // the wrong place to find that out.
    return SizeAllowed (pNew) && pNew->Name[0] != '\0';
}

// "612 MB free on the card"; when nothing fits, the reason there is no choice
// to make; and when the number typed is not one the card can give, what is:
// "Between 1 and 1843 MB". The screen says which rather than greying Create
// and leaving the reason to be guessed at.
static void NoteText (const TNewVolume *pNew)
{
    if (pNew->nSizes == 0)
    {
        StrAppend (s_Note, sizeof s_Note, 0, Str (StrCardFull));
        return;
    }
    unsigned n;
    if (!SizeAllowed (pNew))
    {
        n = StrAppend (s_Note, sizeof s_Note, 0, Str (StrSizeBetween));
        n = StrAppend (s_Note, sizeof s_Note, n, " ");
        n = StrAppendNumber (s_Note, sizeof s_Note, n, NEWVOLUME_MIN_MB);
        n = StrAppend (s_Note, sizeof s_Note, n, " ");
        n = StrAppend (s_Note, sizeof s_Note, n, Str (StrSizeAnd));
        n = StrAppend (s_Note, sizeof s_Note, n, " ");
        n = StrAppendNumber (s_Note, sizeof s_Note, n, LargestMB (pNew));
        n = StrAppend (s_Note, sizeof s_Note, n, " ");
        StrAppend (s_Note, sizeof s_Note, n, Str (StrUnitMb));
        return;
    }
    n = StrAppendNumber (s_Note, sizeof s_Note, 0, pNew->nFreeMB);
    n = StrAppend (s_Note, sizeof s_Note, n, " ");
    n = StrAppend (s_Note, sizeof s_Note, n, Str (StrUnitMb));
    n = StrAppend (s_Note, sizeof s_Note, n, " ");
    StrAppend (s_Note, sizeof s_Note, n, Str (StrFreeOnCard));
}

// The slider's value for a size: on a stop's tick when it is one, between two
// ticks in proportion when it falls between them, at an end beyond them.
static unsigned SliderOf (const TNewVolume *pNew, unsigned long nMB)
{
    if (pNew->nSizes == 0 || nMB <= pNew->SizeMB[0])
    {
        return 0;
    }
    for (unsigned i = 0; i + 1 < pNew->nSizes; i++)
    {
        const unsigned long a = pNew->SizeMB[i], b = pNew->SizeMB[i + 1];
        if (nMB <= b)
        {
            return i * NEWVOLUME_STEP
                 + (unsigned) ((nMB - a) * NEWVOLUME_STEP / (b - a));
        }
    }
    return (pNew->nSizes - 1) * NEWVOLUME_STEP;
}

static void SetSizeText (TNewVolume *pNew, unsigned long nMB)
{
    pNew->SizeText[0] = '\0';
    StrAppendNumber (pNew->SizeText, sizeof pNew->SizeText, 0, nMB);
}

void NewVolumeSync (TNewVolume *pNew)
{
    if (pNew->nSizes > NEWVOLUME_SIZES)
    {
        pNew->nSizes = NEWVOLUME_SIZES;
    }
    NoteText (pNew);

    if (s_nSlider >= 0)
    {
        TWidget *p = &s_Widgets[s_nSlider];
        p->nSpan = pNew->nSizes > 1 ? (pNew->nSizes - 1) * NEWVOLUME_STEP : 0;
        p->nStep = NEWVOLUME_STEP;
        for (unsigned i = 0; i < pNew->nSizes; i++)
        {
            s_StopText[i][0] = '\0';
            const unsigned long nMB = pNew->SizeMB[i];
            if (nMB >= 1024 && nMB % 1024 == 0)
            {
                unsigned n = StrAppendNumber (s_StopText[i], sizeof s_StopText[i], 0, nMB / 1024);
                n = StrAppend (s_StopText[i], sizeof s_StopText[i], n, " ");
                StrAppend (s_StopText[i], sizeof s_StopText[i], n, Str (StrUnitGb));
            }
            else
            {
                StrAppendNumber (s_StopText[i], sizeof s_StopText[i], 0, nMB);
            }
            s_StopLabels[i] = s_StopText[i];
        }
        p->ppStopLabels = s_StopLabels;
        // Nothing fits: neither control has anything to offer, and the note
        // beside the buttons says why.
        WidgetSetState (p, pNew->nSizes == 0 ? StateDisabled : StateNormal);
    }
    if (s_nSize >= 0)
    {
        WidgetSetState (&s_Widgets[s_nSize],
                        pNew->nSizes == 0 ? StateDisabled : StateNormal);
    }
    if (s_nCreate >= 0)
    {
        WidgetSetState (&s_Widgets[s_nCreate],
                        NewVolumeReady (pNew) ? StateDefault
                                              : (StateDefault | StateDisabled));
    }
}

void NewVolumeChanged (TNewVolume *pNew, TScreen *pScreen)
{
    if (s_nSlider < 0 || s_nSize < 0)
    {
        return;
    }
    TWidget *pSlider = &s_Widgets[s_nSlider];
    TWidget *pField  = &s_Widgets[s_nSize];
    if (pSlider->nValue != s_nSliderShown && pNew->nSizes != 0)
    {
        // The thumb moved, and it only stops on ticks: the field takes that
        // stop's size, the caret after it so typing carries on from there.
        unsigned i = (pSlider->nValue + NEWVOLUME_STEP / 2) / NEWVOLUME_STEP;
        i = i >= pNew->nSizes ? pNew->nSizes - 1 : i;
        SetSizeText (pNew, pNew->SizeMB[i]);
        pField->nCaret = pField->nAnchor = (unsigned) strlen (pNew->SizeText);
        ScreenTouch (pScreen, s_nSize);
    }
    else
    {
        // Typed: digits only, and the thumb follows the number.
        unsigned nOut = 0;
        for (unsigned nIn = 0; pNew->SizeText[nIn] != '\0'; nIn++)
        {
            const char c = pNew->SizeText[nIn];
            if (c >= '0' && c <= '9')
            {
                pNew->SizeText[nOut++] = c;
            }
        }
        if (pNew->SizeText[nOut] != '\0')
        {
            pNew->SizeText[nOut] = '\0';
            pField->nCaret  = pField->nCaret  > nOut ? nOut : pField->nCaret;
            pField->nAnchor = pField->nAnchor > nOut ? nOut : pField->nAnchor;
            ScreenTouch (pScreen, s_nSize);
        }
        const unsigned long nMB = NewVolumeSizeMB (pNew);
        if (nMB != 0)
        {
            pSlider->nValue = SliderOf (pNew, nMB);
            ScreenTouch (pScreen, s_nSlider);
        }
    }
    s_nSliderShown = pSlider->nValue;
    NewVolumeSync (pNew);
    ScreenTouch (pScreen, s_nCreate);
    ScreenTouch (pScreen, s_nNote);
}

void NewVolumeDraw (TSurface *pSurface, TNewVolume *pNew)
{
    PageBeginAlert (&s_Page, pSurface, s_Widgets, MAX_WIDGETS, SHEET_WIDTH,
                    SHEET_HEIGHT, Str (StrNewVolumeTitle));
    const TTheme *pTheme = &s_Page.Theme;
    TLayout &Layout = s_Page.Layout;

    PageFooter (&s_Page);
    s_nCreate = PageLast (&s_Page, Str (StrCreate), StateDefault);
    s_nCancel = PageLast (&s_Page, Str (StrCancel), StateNormal);
    // Beside the buttons rather than above them: it is a remark about what
    // pressing Create can and cannot do, which is what the footer note is for.
    s_nNote = PageNote (&s_Page, s_Note, StateDisabled);

    // The wider of the two labels sets both, measured per language rather than
    // chosen: which of "Volume name" and "Size" runs longer is not the same
    // question in English and in French.
    const unsigned nName = GfxTextWidth (pTheme->pBodyFont, Str (StrVolumeName));
    const unsigned nSize = GfxTextWidth (pTheme->pBodyFont, Str (StrSize));
    const unsigned nLabel = nName > nSize ? nName : nSize;

    {
        TRow Band;
        RowBegin (&Band, pTheme, LayoutRow (&Layout, pTheme->M.nFieldHeight,
                                            StateFocused));
        TRect L = RowNext (&Band, nLabel, StateNormal);
        L = Rect (L.nX, L.nY + (int) (pTheme->M.nFieldHeight - pTheme->M.nLineHeight) / 2,
                  L.nWidth, pTheme->M.nLineHeight);
        PageAdd (&s_Page, WidgetLabel, L, Str (StrVolumeName), StateNormal);
        s_nName = (int) s_Page.nCount;
        // The focus starts in the name, which is the one thing here that has to
        // be typed — and it is what keeps Create wearing one ring instead of
        // two, the default one and the focus one saying the same thing.
        TWidget *p = PageAdd (&s_Page, WidgetField, RowRest (&Band, StateFocused),
                              pNew->Name, StateFocused);
        p->pEdit     = pNew->Name;
        p->nEditSize = NEWVOLUME_NAME;
    }
    LayoutRowGap (&Layout);

    // The size: a number to type, its unit, and the slider that sets it to one
    // of the stops. The field is as wide as four digits, which is what 2 GB
    // takes in megabytes.
    {
        TRow Band;
        RowBegin (&Band, pTheme, LayoutRow (&Layout, pTheme->M.nFieldHeight,
                                            StateFocused));
        TRect L = RowNext (&Band, nLabel, StateNormal);
        L = Rect (L.nX, L.nY + (int) (pTheme->M.nFieldHeight - pTheme->M.nLineHeight) / 2,
                  L.nWidth, pTheme->M.nLineHeight);
        PageAdd (&s_Page, WidgetLabel, L, Str (StrSize), StateNormal);
        s_nSize = (int) s_Page.nCount;
        const unsigned nDigits = GfxTextWidth (pTheme->pBodyFont, "00000")
                               + 2 * ThemeFieldInset (pTheme);
        TWidget *p = PageAdd (&s_Page, WidgetField, RowNext (&Band, nDigits, StateFocused),
                              pNew->SizeText, StateNormal);
        p->pEdit     = pNew->SizeText;
        p->nEditSize = NEWVOLUME_SIZE_TEXT;
        TRect U = RowNext (&Band, GfxTextWidth (pTheme->pBodyFont, Str (StrUnitMb)),
                           StateNormal);
        U = Rect (U.nX, U.nY + (int) (pTheme->M.nFieldHeight - pTheme->M.nLineHeight) / 2,
                  U.nWidth, pTheme->M.nLineHeight);
        PageAdd (&s_Page, WidgetLabel, U, Str (StrUnitMb), StateNormal);
        s_nSlider = (int) s_Page.nCount;
        // Taller than the row by its legend, which hangs under the field and
        // the labels beside it; the next row moves down by as much.
        TRect S = RowRest (&Band, StateFocused);
        S.nHeight += ThemeSliderLegend (pTheme);
        TWidget *pSlider = PageAdd (&s_Page, WidgetSlider, S, 0, StateNormal);
        pSlider->nStep  = NEWVOLUME_STEP;
        pSlider->nSpan  = pNew->nSizes > 1 ? (pNew->nSizes - 1) * NEWVOLUME_STEP : 0;
        pSlider->nValue = SliderOf (pNew, NewVolumeSizeMB (pNew));
        s_nSliderShown  = pSlider->nValue;
        LayoutSkip (&Layout, ThemeSliderLegend (pTheme));
    }

    NewVolumeSync (pNew);
    NewVolumeRepaint (pSurface);
}

void NewVolumeRepaint (TSurface *pSurface)
{
    PagePaint (pSurface, &s_Page);
}

TNewVolumeAction NewVolumeOperate (TNewVolume *pNew, int nIndex)
{
    if (nIndex == s_nCancel)
    {
        return NewVolumeCancel;
    }
    if (nIndex == s_nCreate)
    {
        // Tested here as well as greyed: a screen that trusts its own greying
        // is a screen that can be driven past it, and past this one is a card
        // asked for a volume that does not fit.
        if (!NewVolumeReady (pNew))
        {
            NewVolumeSync (pNew);
            return NewVolumeNothing;
        }
        return NewVolumeCreate;
    }
    NewVolumeSync (pNew);
    return NewVolumeNothing;
}
