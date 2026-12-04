/*
 * okapia_screen.cpp — a screen is an array of components and a loop over events.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "okapia_screen.h"

static TScreenReply Reply (TScreenResult Result, int nIndex, unsigned nCell = 0)
{
    TScreenReply r = { Result, nIndex, nCell };
    return r;
}

// Moves a slider to nValue: true when it moved. The page reads the value on
// ScreenChanged, as it reads a field's text.
static bool SliderTo (TScreen *pScreen, int nIndex, unsigned nValue)
{
    TWidget *p = &pScreen->pWidgets[nIndex];
    if (nValue > p->nSpan)
    {
        nValue = p->nSpan;
    }
    if (nValue == p->nValue)
    {
        return false;
    }
    p->nValue = nValue;
    ScreenTouch (pScreen, nIndex);
    return true;
}

// nStep is +1 or -1; wraps, and gives up rather than spinning if nothing at all
// can hold the focus.
static int NextFocus (const TScreen *pScreen, int nFrom, int nStep)
{
    if (pScreen->nCount == 0)
    {
        return -1;
    }
    int i = nFrom;
    for (unsigned n = 0; n < pScreen->nCount; n++)
    {
        i += nStep;
        if (i < 0)
        {
            i = (int) pScreen->nCount - 1;
        }
        else if (i >= (int) pScreen->nCount)
        {
            i = 0;
        }
        if (WidgetFocusable (&pScreen->pWidgets[i]))
        {
            return i;
        }
    }
    return -1;
}

// The one control carrying StateDefault, which Return operates wherever the
// focus happens to be. There is at most one: a screen with two of them would
// draw two rings and mean neither.
static int DefaultWidget (const TScreen *pScreen)
{
    for (unsigned i = 0; i < pScreen->nCount; i++)
    {
        if ((pScreen->pWidgets[i].nState & StateDefault)
            && !(pScreen->pWidgets[i].nState & StateDisabled))
        {
            return (int) i;
        }
    }
    return -1;
}

void ScreenTouch (TScreen *pScreen, int nIndex)
{
    if (nIndex < 0 || pScreen->bDirtyAll)
    {
        return;
    }
    for (unsigned i = 0; i < pScreen->nDirtyCount; i++)
    {
        if (pScreen->nDirty[i] == (unsigned) nIndex)
        {
            return;
        }
    }
    if (pScreen->nDirtyCount == sizeof pScreen->nDirty / sizeof pScreen->nDirty[0])
    {
        pScreen->bDirtyAll = true;      // more than it is worth tracking
        return;
    }
    pScreen->nDirty[pScreen->nDirtyCount++] = (unsigned) nIndex;
}

static void SetFocus (TScreen *pScreen, int nIndex)
{
    for (unsigned i = 0; i < pScreen->nCount; i++)
    {
        if (pScreen->pWidgets[i].nState & StateFocused)
        {
            pScreen->pWidgets[i].nState &= ~(unsigned) (StateFocused | StateCaret);
            ScreenTouch (pScreen, (int) i);
        }
    }
    if (nIndex >= 0)
    {
        // Lit as it arrives: a caret that waits for the next beat leaves the
        // field looking inert for up to half a second after it is clicked.
        pScreen->pWidgets[nIndex].nState |= StateFocused | StateCaret;
        ScreenTouch (pScreen, nIndex);
        pScreen->bCaret = true;
    }
    pScreen->nFocus = nIndex;
}

void ScreenPaintMenu (TSurface *pSurface, TScreen *pScreen, TRect *pDamage)
{
    if (pScreen->nMenu < 0)
    {
        return;
    }
    WidgetDraw (pSurface, pScreen->pTheme, &pScreen->Menu);
    *pDamage = RectUnion (*pDamage, pScreen->Menu.Rect);
}

void ScreenPresent (TSurface *pShadow, TSurface *pOutput, TScreen *pScreen,
                    void (*pRepaint) (TSurface *), bool bPointer, int nX, int nY,
                    unsigned nCursorScale)
{
    TRect Damage = GfxCursorHide (pShadow);

    TRect Painted;
    if (!ScreenPaintDirty (pShadow, pScreen, &Painted))
    {
        pRepaint (pShadow);
        Painted = Rect (0, 0, pShadow->nWidth, pShadow->nHeight);
        ScreenPaintMenu (pShadow, pScreen, &Painted);
    }
    Damage = RectUnion (Damage, Painted);

    if (bPointer)
    {
        const TGfxCursor Shape = ScreenCursorAt (pScreen, nX, nY) == CursorBeam
                                     ? GfxCursorBeam : GfxCursorArrow;
        Damage = RectUnion (Damage, GfxCursorShow (pShadow, nX, nY, nCursorScale, Shape));
    }
    if (Damage.nWidth != 0)
    {
        GfxBlit (pOutput, pShadow, Damage);
    }
}

bool ScreenMenuOpen (const TScreen *pScreen)
{
    return pScreen->nMenu >= 0;
}

bool ScreenPaintDirty (TSurface *pSurface, TScreen *pScreen, TRect *pDamage)
{
    *pDamage = Rect (0, 0, 0, 0);
    if (pScreen->bDirtyAll)
    {
        pScreen->bDirtyAll   = false;
        pScreen->nDirtyCount = 0;
        return false;                   // the caller redraws the lot
    }
    // The widest a control ever draws beyond itself, whatever state it is in.
    // Asking per control would be a pixel tighter and wrong the moment one
    // gains a state between two paints.
    const unsigned nReach = ThemeReach (pScreen->pTheme, StateDefault | StateFocused);
    for (unsigned i = 0; i < pScreen->nDirtyCount; i++)
    {
        const TWidget *p = &pScreen->pWidgets[pScreen->nDirty[i]];
        // Words never wear a ring, and are laid out without the room for one:
        // the new-volume sheet's note runs up to Cancel, and clearing a ring's
        // reach around it took the button's left edge with it.
        const bool bWords = p->Type == WidgetLabel || p->Type == WidgetParagraph;
        const int nOut = bWords ? 0 : (int) nReach;
        const TRect Around = RectInset (p->Rect, -nOut, -nOut);
        GfxFill (pSurface, Around, pScreen->Background);
        WidgetDraw (pSurface, pScreen->pTheme, p);
        *pDamage = RectUnion (*pDamage, Around);
    }
    pScreen->nDirtyCount = 0;
    ScreenPaintMenu (pSurface, pScreen, pDamage);   // in front, by definition
    return true;
}

void ScreenInit (TScreen *pScreen, const TTheme *pTheme, TWidget *pWidgets, unsigned nCount)
{
    pScreen->pWidgets = pWidgets;
    pScreen->nCount   = nCount;
    pScreen->pTheme   = pTheme;
    pScreen->nFocus   = -1;
    pScreen->nPressed = -1;
    pScreen->nX       = 0;
    pScreen->nY       = 0;
    pScreen->bCaret      = true;
    pScreen->nMenu       = -1;
    pScreen->nMenuCell   = 0;
    pScreen->nMenuOpenX  = 0;
    pScreen->nMenuOpenY  = 0;
    pScreen->bMenuHeld   = false;
    WidgetClear (&pScreen->Menu);
    pScreen->Bounds      = Rect (0, 0, 0, 0);
    pScreen->nDragList   = -1;
    pScreen->nDragGrab   = 0;
    pScreen->nDirtyCount = 0;
    pScreen->bDirtyAll   = true;        // nothing has been drawn yet
    pScreen->Background  = ColorWhite;

    // A screen that says where its focus starts is obeyed — an alert wants it on
    // its field, not on whichever control it happened to place first. Failing
    // that, backwards from -1 lands on index 0, so "the first that can hold it"
    // means the first in the array and not the last.
    //
    // Nothing is cleared here. Tidying the array is what SetFocus does from the
    // first Tab onwards; doing it at once would quietly rewrite a screen its
    // author had already drawn and checked, which is not this function's to do.
    for (unsigned i = 0; i < nCount; i++)
    {
        if ((pWidgets[i].nState & StateFocused) && WidgetFocusable (&pWidgets[i]))
        {
            pScreen->nFocus = (int) i;
            pWidgets[i].nState |= StateCaret;
            return;
        }
    }
    SetFocus (pScreen, NextFocus (pScreen, -1, +1));
}

bool ScreenBlinkCaret (TScreen *pScreen)
{
    if (pScreen->nFocus < 0 || pScreen->nMenu >= 0)
    {
        return false;
    }
    TWidget *p = &pScreen->pWidgets[pScreen->nFocus];
    if (p->Type != WidgetField || p->pEdit == 0)
    {
        return false;                   // nothing that carries a caret
    }
    pScreen->bCaret = !pScreen->bCaret;
    if (pScreen->bCaret)
    {
        p->nState |= StateCaret;
    }
    else
    {
        p->nState &= ~(unsigned) StateCaret;
    }
    ScreenTouch (pScreen, pScreen->nFocus);
    return true;
}

TCursorShape ScreenCursorAt (const TScreen *pScreen, int nX, int nY)
{
    // A menu is in front, and nothing under it is being pointed at.
    if (pScreen->nMenu >= 0)
    {
        return RectContains (pScreen->Menu.Rect, nX, nY) ? CursorArrow : CursorArrow;
    }
    const int nHit = WidgetHit (pScreen->pWidgets, pScreen->nCount, nX, nY);
    if (nHit >= 0
        && pScreen->pWidgets[nHit].Type == WidgetField
        && pScreen->pWidgets[nHit].pEdit != 0)
    {
        return CursorBeam;
    }
    return CursorArrow;
}

void ScreenOperate (TScreen *pScreen, int nIndex)
{
    if (nIndex < 0 || nIndex >= (int) pScreen->nCount)
    {
        return;
    }
    TWidget *p = &pScreen->pWidgets[nIndex];
    ScreenTouch (pScreen, nIndex);

    switch (p->Type)
    {
    case WidgetCheckbox:
        p->nState ^= (unsigned) StateChecked;
        break;

    case WidgetRadio:
        // Its group and no other. Clearing every radio on the screen is the
        // obvious version and it is wrong the day a screen has two questions.
        for (unsigned i = 0; i < pScreen->nCount; i++)
        {
            if (pScreen->pWidgets[i].Type == WidgetRadio
                && pScreen->pWidgets[i].nGroup == p->nGroup
                && (pScreen->pWidgets[i].nState & StateChecked))
            {
                pScreen->pWidgets[i].nState &= ~(unsigned) StateChecked;
                ScreenTouch (pScreen, (int) i);
            }
        }
        p->nState |= StateChecked;
        break;

    default:
        // A button, a pop-up, a field: operating it is the caller's business,
        // and it hears about it through ScreenActivated.
        break;
    }
}

// Moves a list's choice by nStep items, stepping over the disabled ones and
// stopping at the ends. No wrapping: a list that jumps from the last volume
// back to the first reads as a glitch, and the Mac's own lists stopped too.
static bool ListMoveIn (TWidget *p, const TTheme *pTheme, int nStep)
{
    if (p->nItems == 0)
    {
        return false;                   // an empty list: the card may have none
    }

    int nWanted = p->nChoice;
    if (nWanted < 0)
    {
        nWanted = nStep > 0 ? -1 : (int) p->nItems;
    }
    for (;;)
    {
        nWanted += nStep > 0 ? 1 : -1;
        if (nWanted < 0 || nWanted >= (int) p->nItems)
        {
            return false;
        }
        if (!(p->pItems[nWanted].nState & StateDisabled))
        {
            break;
        }
    }
    // A page's worth at a time is the same walk repeated, so that it lands on
    // something choosable rather than on whatever happens to be a page away.
    int nLeft = (nStep > 0 ? nStep : -nStep) - 1;
    while (nLeft-- > 0)
    {
        int nTry = nWanted;
        for (;;)
        {
            nTry += nStep > 0 ? 1 : -1;
            if (nTry < 0 || nTry >= (int) p->nItems)
            {
                nTry = -1;
                break;
            }
            if (!(p->pItems[nTry].nState & StateDisabled))
            {
                break;
            }
        }
        if (nTry < 0)
        {
            break;
        }
        nWanted = nTry;
    }

    if (nWanted == p->nChoice)
    {
        return false;
    }
    p->nChoice = nWanted;
    WidgetListReveal (p, pTheme);
    return true;
}

static bool ListMove (TScreen *pScreen, int nList, int nStep)
{
    if (!ListMoveIn (&pScreen->pWidgets[nList], pScreen->pTheme, nStep))
    {
        return false;
    }
    ScreenTouch (pScreen, nList);
    return true;
}

// The thumb inside a list's scroller, from the one place that works it out.
static bool ThumbOf (const TWidget *p, const TTheme *pTheme, TRect *pOut)
{
    const TRect Bar = WidgetListScroller (p, pTheme);
    if (Bar.nWidth == 0)
    {
        return false;
    }
    *pOut = ThemeScrollThumb (pTheme, Bar, p->nTop, WidgetListVisible (p, pTheme),
                              p->nItems);
    return pOut->nHeight != 0;
}

// Puts the top row where a thumb whose top is at nY would put it.
static bool ScrollTo (TScreen *pScreen, int nList, int nY)
{
    TWidget *p = &pScreen->pWidgets[nList];
    TRect Thumb;
    if (!ThumbOf (p, pScreen->pTheme, &Thumb))
    {
        return false;
    }
    const TRect Bar = WidgetListScroller (p, pScreen->pTheme);
    const unsigned nVisible = WidgetListVisible (p, pScreen->pTheme);
    const unsigned nSteps = p->nItems - nVisible;
    const int nTravel = (int) (Bar.nHeight - 2 - Thumb.nHeight);
    if (nTravel <= 0)
    {
        return false;
    }
    int nWanted = ((nY - (Bar.nY + 1)) * (int) nSteps + nTravel / 2) / nTravel;
    if (nWanted < 0)                nWanted = 0;
    if (nWanted > (int) nSteps)     nWanted = (int) nSteps;
    if ((unsigned) nWanted == p->nTop)
    {
        return false;
    }
    p->nTop = (unsigned) nWanted;
    ScreenTouch (pScreen, nList);
    return true;
}

// A click in the scroller: on the thumb it takes hold of it, above or below it
// moves by a page — which is what a Macintosh's scroll bar did, and what keeps
// a click from throwing the reader somewhere they did not aim for.
static TScreenReply ScrollerClick (TScreen *pScreen, int nList, int nX, int nY)
{
    TWidget *p = &pScreen->pWidgets[nList];
    TRect Thumb;
    if (!ThumbOf (p, pScreen->pTheme, &Thumb))
    {
        return Reply (ScreenIdle, -1);
    }
    if (RectContains (Thumb, nX, nY))
    {
        pScreen->nDragList = nList;
        pScreen->nDragGrab = nY - Thumb.nY;
        return Reply (ScreenIdle, -1);
    }

    const unsigned nVisible = WidgetListVisible (p, pScreen->pTheme);
    const unsigned nPage = nVisible > 1 ? nVisible - 1 : 1;
    const unsigned nSteps = p->nItems - nVisible;
    unsigned nWanted;
    if (nY < Thumb.nY)
    {
        nWanted = p->nTop > nPage ? p->nTop - nPage : 0;
    }
    else
    {
        nWanted = p->nTop + nPage > nSteps ? nSteps : p->nTop + nPage;
    }
    if (nWanted == p->nTop)
    {
        return Reply (ScreenIdle, -1);
    }
    p->nTop = nWanted;
    ScreenTouch (pScreen, nList);
    return Reply (ScreenChanged, -1);
}

static bool ListChoose (TScreen *pScreen, int nList, int nItem)
{
    TWidget *p = &pScreen->pWidgets[nList];
    if (nItem < 0 || nItem >= (int) p->nItems
        || (p->pItems[nItem].nState & StateDisabled)
        || p->nChoice == nItem)
    {
        return false;
    }
    p->nChoice = nItem;
    WidgetListReveal (p, pScreen->pTheme);
    ScreenTouch (pScreen, nList);
    return true;
}

static void SetPressed (TScreen *pScreen, int nIndex, bool bPressed)
{
    if (nIndex < 0)
    {
        return;
    }
    ScreenTouch (pScreen, nIndex);
    if (bPressed)
    {
        pScreen->pWidgets[nIndex].nState |= StatePressed;
    }
    else
    {
        pScreen->pWidgets[nIndex].nState &= ~(unsigned) StatePressed;
    }
}

// Everything a field answers to. Kept apart because a focused field takes keys
// that mean something else anywhere on the screen — Left and Right move a caret
// there and nothing at all elsewhere — and burying that in one switch is how a
// screen ends up doing two things for one key.
/*
 *  The pop-up's menu
 *
 *  It opens over the control with the chosen item on top of it, the way one
 *  always has: what is already selected stays under the hand, so choosing it
 *  again costs no movement at all. Clamped to the screen, because a pop-up near
 *  the bottom would otherwise open past it.
 */
static void MenuClose (TScreen *pScreen);

static void MenuOpenOver (TScreen *pScreen, int nOwner, unsigned nCell, const TRect &rAt,
                          const TListItem *pItems, unsigned nItems, int nChoice)
{
    if (pItems == 0 || nItems == 0 || rAt.nWidth == 0)
    {
        return;
    }
    const unsigned nRow = pScreen->pTheme->M.nMenuRow;
    const unsigned nHeight = nItems * nRow + 2;
    const int nChosen = nChoice < 0 ? 0 : nChoice;

    int nY = rAt.nY - 1 - (int) (nChosen * nRow);
    if (nY + (int) nHeight > pScreen->Bounds.nY + (int) pScreen->Bounds.nHeight)
    {
        nY = pScreen->Bounds.nY + (int) pScreen->Bounds.nHeight - (int) nHeight;
    }
    if (nY < pScreen->Bounds.nY)
    {
        nY = pScreen->Bounds.nY;
    }

    WidgetClear (&pScreen->Menu);
    pScreen->Menu.Type    = WidgetMenu;
    pScreen->Menu.Rect    = Rect (rAt.nX, nY, rAt.nWidth, nHeight);
    pScreen->Menu.pItems  = pItems;
    pScreen->Menu.nItems  = nItems;
    pScreen->Menu.nChoice = nChosen;
    pScreen->nMenu     = nOwner;
    pScreen->nMenuCell = nCell;
    pScreen->nMenuOpenX = pScreen->nX;
    pScreen->nMenuOpenY = pScreen->nY;
    pScreen->bMenuHeld  = true;
}

static void MenuOpen (TScreen *pScreen, int nPopup)
{
    const TWidget *p = &pScreen->pWidgets[nPopup];
    MenuOpenOver (pScreen, nPopup, 0, p->Rect, p->pItems, p->nItems, p->nChoice);
}

// A list's pop-up cell: the same menu, over the cell, its answers the column's.
static void MenuOpenCell (TScreen *pScreen, int nList, int nItem, unsigned nColumn)
{
    const TWidget *p = &pScreen->pWidgets[nList];
    const TListColumn *pColumn = &p->pColumns[nColumn - 1];
    MenuOpenOver (pScreen, nList, nColumn,
                  WidgetListCellRect (p, pScreen->pTheme, nItem, nColumn),
                  pColumn->pChoices, pColumn->nChoices, p->pItems[nItem].nCellChoice[nColumn - 1]);
}

// Whether a list's column is a pop-up.
static bool PopupColumn (const TWidget *p, unsigned nColumn)
{
    return nColumn != 0 && nColumn <= p->nColumns
        && p->pColumns[nColumn - 1].Kind == ListCellPopup;
}

// The menu's answer, to what opened it: a pop-up takes it as its choice, a
// list's cell hands it on as the list's nCellPick with the column operated.
static TScreenReply MenuChose (TScreen *pScreen, int nAt)
{
    const int nOwner = pScreen->nMenu;
    const unsigned nCell = pScreen->nMenuCell;
    MenuClose (pScreen);
    if (nCell != 0)
    {
        pScreen->pWidgets[nOwner].nCellPick = nAt;
        ScreenTouch (pScreen, nOwner);
        return Reply (ScreenActivated, nOwner, nCell);
    }
    pScreen->pWidgets[nOwner].nChoice = nAt;
    return Reply (ScreenActivated, nOwner);
}

static void MenuClose (TScreen *pScreen)
{
    pScreen->nMenu = -1;
    // Everything under it has to come back, and only the screen as a whole
    // knows what was there — a menu is the one thing here that overlaps.
    pScreen->bDirtyAll = true;
}

// Answers what the loop should report. A menu takes every event while it is
// open: that is what modal means, and it is the whole reason a pop-up can be
// read without the rest of the screen answering underneath it.
static TScreenReply HandleMenu (TScreen *pScreen, const TEvent *pEvent)
{
    if (pEvent->Type == EventKeyDown)
    {
        switch (pEvent->nKey)
        {
        case OkKeyUp:
        case OkKeyDown:
            return Reply (ListMoveIn (&pScreen->Menu, pScreen->pTheme,
                                      pEvent->nKey == OkKeyDown ? +1 : -1)
                              ? ScreenChanged : ScreenIdle, -1);

        case OkKeyEscape:
            MenuClose (pScreen);
            return Reply (ScreenChanged, -1);

        case OkKeySpace:
        case OkKeyReturn:
            return MenuChose (pScreen, pScreen->Menu.nChoice);

        default:
            return Reply (ScreenIdle, -1);
        }
    }

    if (pEvent->Type == EventMouseMove)
    {
        pScreen->nX = pEvent->nX;
        pScreen->nY = pEvent->nY;
        const int nAt = WidgetListItemAt (&pScreen->Menu, pScreen->pTheme,
                                          pEvent->nX, pEvent->nY);
        if (nAt < 0 || nAt == pScreen->Menu.nChoice
            || (pScreen->Menu.pItems[nAt].nState & StateDisabled))
        {
            return Reply (ScreenIdle, -1);
        }
        pScreen->Menu.nChoice = nAt;
        return Reply (ScreenChanged, -1);
    }

    if (pEvent->Type == EventMouseDown || pEvent->Type == EventMouseUp)
    {
        pScreen->nX = pEvent->nX;
        pScreen->nY = pEvent->nY;
        if (!RectContains (pScreen->Menu.Rect, pEvent->nX, pEvent->nY))
        {
            // Outside is how a menu is dismissed, and a press outside is enough
            // — waiting for the release leaves it standing under the hand.
            if (pEvent->Type == EventMouseDown)
            {
                MenuClose (pScreen);
                return Reply (ScreenChanged, -1);
            }
            // A release outside while the opening click is still being let go
            // is not a dismissal: the hand simply came off the pop-up.
            pScreen->bMenuHeld = false;
            return Reply (ScreenIdle, -1);
        }
        if (pEvent->Type == EventMouseUp)
        {
            // The release that ends the opening click leaves the menu standing,
            // unless the hand actually travelled — which is the difference
            // between clicking a pop-up open and pulling down through it.
            if (pScreen->bMenuHeld)
            {
                pScreen->bMenuHeld = false;
                const int dx = pEvent->nX - pScreen->nMenuOpenX;
                const int dy = pEvent->nY - pScreen->nMenuOpenY;
                const int nSlop = (int) pScreen->pTheme->M.nGap;
                if ((dx < 0 ? -dx : dx) <= nSlop && (dy < 0 ? -dy : dy) <= nSlop)
                {
                    return Reply (ScreenIdle, -1);
                }
            }
            const int nAt = WidgetListItemAt (&pScreen->Menu, pScreen->pTheme,
                                              pEvent->nX, pEvent->nY);
            if (nAt < 0 || (pScreen->Menu.pItems[nAt].nState & StateDisabled))
            {
                return Reply (ScreenIdle, -1);
            }
            return MenuChose (pScreen, nAt);
        }
        return Reply (ScreenIdle, -1);
    }
    return Reply (ScreenIdle, -1);
}

static TScreenReply HandleField (TScreen *pScreen, TWidget *p, const TEvent *pEvent)
{
    const bool bExtend = (pEvent->nModifiers & ModShift) != 0;

    // Command and a letter: the four every Macintosh has answered to since
    // 1984, and the reason the bridge translates the key with the Command bit
    // taken out — Circle's map answers nothing at all while it is held.
    if (pEvent->nModifiers & ModCommand)
    {
        const unsigned c = pEvent->nChar >= 'A' && pEvent->nChar <= 'Z'
                               ? pEvent->nChar + 32 : pEvent->nChar;
        switch (c)
        {
        case 'a':   WidgetFieldSelectAll (p);   break;
        case 'c':   WidgetFieldCopy (p);        break;
        case 'x':   WidgetFieldCut (p);         break;
        case 'v':   WidgetFieldPaste (p);       break;
        default:    return Reply (ScreenIdle, -1);
        }
        ScreenTouch (pScreen, pScreen->nFocus);
        return Reply (ScreenChanged, -1);
    }

    bool bMine = true;
    switch (pEvent->nKey)
    {
    case OkKeyBackspace:  WidgetFieldBackspace (p);          break;
    case OkKeyDelete:     WidgetFieldDelete (p);             break;
    case OkKeyLeft:       WidgetFieldCaret (p, -1, bExtend); break;
    case OkKeyRight:      WidgetFieldCaret (p, +1, bExtend); break;
    case OkKeyHome:       WidgetFieldHome (p, bExtend);      break;
    case OkKeyEnd:        WidgetFieldEnd (p, bExtend);       break;
    default:
        // Anything that produced a character. Tab and Return produce none, so
        // they fall through to the screen and keep meaning what they mean
        // everywhere; Control combinations are not text either.
        bMine = pEvent->nChar != 0 && !(pEvent->nModifiers & ModControl);
        if (bMine)
        {
            WidgetFieldInsert (p, pEvent->nChar);
        }
        break;
    }
    if (!bMine)
    {
        return Reply (ScreenIdle, -1);
    }
    ScreenTouch (pScreen, pScreen->nFocus);
    return Reply (ScreenChanged, -1);
}

static TScreenReply HandleKey (TScreen *pScreen, const TEvent *pEvent)
{
    const int nFocused = pScreen->nFocus;
    TWidget *p = nFocused >= 0 ? &pScreen->pWidgets[nFocused] : 0;

    // A field that can be edited answers first, and only says nothing when the
    // key was not one of its own.
    if (p != 0 && p->Type == WidgetField && p->pEdit != 0)
    {
        const TScreenReply Field = HandleField (pScreen, p, pEvent);
        if (Field.Result != ScreenIdle)
        {
            return Field;
        }
    }

    switch (pEvent->nKey)
    {
    case OkKeyTab:
        // Control-Tab turns the page, wherever the keyboard is: the strip of
        // tabs is one control among many, and walking to it to turn a page is
        // a long way round.
        if (pEvent->nModifiers & ModControl)
        {
            for (unsigned i = 0; i < pScreen->nCount; i++)
            {
                TWidget *pTabs = &pScreen->pWidgets[i];
                if (pTabs->Type != WidgetTabs || pTabs->nItems < 2
                    || (pTabs->nState & StateDisabled))
                {
                    continue;
                }
                const int nCount = (int) pTabs->nItems;
                const int nStep = (pEvent->nModifiers & ModShift) ? nCount - 1 : 1;
                pTabs->nChoice = ((pTabs->nChoice < 0 ? 0 : pTabs->nChoice) + nStep) % nCount;
                ScreenTouch (pScreen, (int) i);
                return Reply (ScreenActivated, (int) i);
            }
            return Reply (ScreenIdle, -1);
        }
        {
            const int nStep = (pEvent->nModifiers & ModShift) ? -1 : +1;
            const int nNext = NextFocus (pScreen, pScreen->nFocus, nStep);
            if (nNext < 0 || nNext == pScreen->nFocus)
            {
                return Reply (ScreenIdle, -1);
            }
            SetFocus (pScreen, nNext);
            return Reply (ScreenChanged, -1);
        }

    case OkKeyLeft:
    case OkKeyRight:
        // A slider moves a stop at a time, which is what its ticks are for.
        if (nFocused >= 0 && p->Type == WidgetSlider)
        {
            // To the next stop either way, from a value between two stops as
            // well: a size typed by hand leaves the thumb between ticks.
            const unsigned nBy = p->nStep != 0 ? p->nStep : 1;
            const unsigned nTo = pEvent->nKey == OkKeyRight ? (p->nValue / nBy + 1) * nBy
                               : (p->nValue == 0 ? 0 : (p->nValue - 1) / nBy * nBy);
            return Reply (SliderTo (pScreen, nFocused, nTo) ? ScreenChanged : ScreenIdle, -1);
        }
        // Along a strip of tabs, which turns the page as it goes — Mac OS 8's
        // tab control did the same, and there is nothing to confirm.
        if (nFocused >= 0 && p->Type == WidgetTabs)
        {
            const int nNow = p->nChoice + (pEvent->nKey == OkKeyRight ? +1 : -1);
            if (nNow < 0 || nNow >= (int) p->nItems)
            {
                return Reply (ScreenIdle, -1);
            }
            p->nChoice = nNow;
            ScreenTouch (pScreen, nFocused);
            return Reply (ScreenActivated, nFocused);
        }
        // Across the columns of a list, and nowhere else — a field's caret is
        // handled before this, inside the field. Without it a list of tick
        // boxes would be a thing only a mouse can operate, and the three
        // controls this replaced were reachable by Tab.
        if (nFocused >= 0 && p->Type == WidgetList && p->nColumns != 0
            && !(p->nChoice >= 0 && p->pItems[p->nChoice].bAction))
        {
            // In the order the eye reads the row: the leading columns, the
            // name, the trailing ones. A text column says something and does
            // nothing, so the keyboard passes over it.
            unsigned Order[LIST_COLUMNS + 1], nOrder = 0, nAt = 0;
            for (int bLead = 1; bLead >= 0; bLead--)
            {
                if (!bLead)
                {
                    Order[nOrder++] = 0;
                }
                for (unsigned c = 1; c <= p->nColumns && c <= LIST_COLUMNS; c++)
                {
                    const TListColumn &C = p->pColumns[c - 1];
                    if (C.bLeading == (bLead != 0) && C.Kind != ListCellText)
                    {
                        Order[nOrder++] = c;
                    }
                }
            }
            for (unsigned i = 0; i < nOrder; i++)
            {
                if (Order[i] == p->nCell) nAt = i;
            }
            const unsigned nNext = pEvent->nKey == OkKeyRight
                                 ? (nAt + 1 < nOrder ? nAt + 1 : nAt)
                                 : (nAt > 0 ? nAt - 1 : 0);
            if (nNext == nAt)
            {
                return Reply (ScreenIdle, -1);
            }
            p->nCell = Order[nNext];
            ScreenTouch (pScreen, nFocused);
            return Reply (ScreenChanged, -1);
        }
        return Reply (ScreenIdle, -1);

    case OkKeyUp:
    case OkKeyDown:
    case OkKeyPageUp:
    case OkKeyPageDown:
    case OkKeyHome:
    case OkKeyEnd:
        // Arrows belong to the list, and to a field's caret. Nowhere else do
        // they do anything, on purpose: making them a second focus ring means a
        // screen behaves differently depending on where the focus already is,
        // which is the kind of rule nobody can hold in their head.
        // Home and End take a slider to its ends.
        if (nFocused >= 0 && p->Type == WidgetSlider
            && (pEvent->nKey == OkKeyHome || pEvent->nKey == OkKeyEnd))
        {
            return Reply (SliderTo (pScreen, nFocused, pEvent->nKey == OkKeyHome ? 0 : p->nSpan)
                          ? ScreenChanged : ScreenIdle, -1);
        }
        if (nFocused >= 0 && p->Type == WidgetList)
        {
            const int nPage = (int) WidgetListVisible (p, pScreen->pTheme);
            int nStep;
            switch (pEvent->nKey)
            {
            case OkKeyUp:       nStep = -1; break;
            case OkKeyDown:     nStep = +1; break;
            case OkKeyPageUp:   nStep = -(nPage > 1 ? nPage - 1 : 1); break;
            case OkKeyPageDown: nStep = +(nPage > 1 ? nPage - 1 : 1); break;
            default:            nStep = pEvent->nKey == OkKeyHome
                                      ? -(int) p->nItems : +(int) p->nItems; break;
            }
            return Reply (ListMove (pScreen, nFocused, nStep) ? ScreenChanged : ScreenIdle,
                          -1);
        }
        return Reply (ScreenIdle, -1);

    case OkKeyReturn:
    case OkKeySpace:
        // Return acts on whatever holds the keyboard, and falls back to the
        // default button only when nothing does.
        //
        // That fallback is what a ring around a button promises, and it is
        // exactly right on a page with no navigation — an alert, the
        // information pane — where there is nothing else Return could mean. On
        // a page one walks through it would be a trap: the eye is on the
        // control one has just reached and the key would fire something else
        // at the other end of the page.
        //
        // Space does the same on the focus and never falls back: it is the
        // Macintosh's key for turning over the box under the caret, and a page
        // with no focus has no box.
        if (pScreen->nFocus >= 0)
        {
            // A pop-up opens. The menu then takes Return to choose and Escape
            // to close, so the key means the same thing on the way in and on
            // the way out. Nothing else has an inside: a list is walked with
            // the arrows where it stands.
            if (p != 0 && p->Type == WidgetPopup && p->pItems != 0)
            {
                MenuOpen (pScreen, nFocused);
                return Reply (ScreenChanged, -1);
            }
            // A list's mark, when the keyboard is standing on one. The screen
            // above is told which, and does what it does for a click on it.
            if (p != 0 && p->Type == WidgetList && p->nCell != 0 && p->nChoice >= 0
                && !p->pItems[p->nChoice].bAction)
            {
                const TListItem *pItem = &p->pItems[p->nChoice];
                if (pItem->nCell[p->nCell - 1] & StateDisabled)
                {
                    return Reply (ScreenIdle, -1);
                }
                if (PopupColumn (p, p->nCell))
                {
                    WidgetListReveal (p, pScreen->pTheme);
                    MenuOpenCell (pScreen, nFocused, p->nChoice, p->nCell);
                    return Reply (ScreenChanged, -1);
                }
                ScreenTouch (pScreen, nFocused);
                return Reply (ScreenActivated, nFocused, p->nCell);
            }
            ScreenOperate (pScreen, pScreen->nFocus);
            return Reply (ScreenActivated, pScreen->nFocus);
        }
        if (pEvent->nKey == OkKeySpace)
        {
            return Reply (ScreenIdle, -1);
        }
        {
            const int nDefault = DefaultWidget (pScreen);
            if (nDefault < 0)
            {
                return Reply (ScreenIdle, -1);
            }
            ScreenOperate (pScreen, nDefault);
            return Reply (ScreenActivated, nDefault);
        }

    case OkKeyEscape:
        return Reply (ScreenCancelled, -1);

    default:
        return Reply (ScreenIdle, -1);
    }
}

TScreenReply ScreenEvent (TScreen *pScreen, const TEvent *pEvent)
{
    if (pScreen->nMenu >= 0)
    {
        return HandleMenu (pScreen, pEvent);
    }

    switch (pEvent->Type)
    {
    case EventKeyDown:
        return HandleKey (pScreen, pEvent);

    case EventMouseMove:
        {
            pScreen->nX = pEvent->nX;
            pScreen->nY = pEvent->nY;
            if (pScreen->nDragList >= 0)
            {
                return Reply (ScrollTo (pScreen, pScreen->nDragList,
                                        pEvent->nY - pScreen->nDragGrab)
                                  ? ScreenChanged : ScreenIdle, -1);
            }
            if (pScreen->nPressed < 0)
            {
                return Reply (ScreenIdle, -1);
            }
            // A slider follows the hand wherever it goes, inside the control or
            // not: a thumb that stopped at the edge of its rectangle would make
            // the ends hard to reach, which is where the largest size is.
            if (pScreen->pWidgets[pScreen->nPressed].Type == WidgetSlider)
            {
                const TWidget *p = &pScreen->pWidgets[pScreen->nPressed];
                return Reply (SliderTo (pScreen, pScreen->nPressed,
                                        WidgetSliderValueAt (p, pScreen->pTheme, pEvent->nX))
                              ? ScreenChanged : ScreenIdle, -1);
            }
            // Dragging inside a field selects, which is the only way anyone
            // has ever selected text with a mouse.
            if (pScreen->pWidgets[pScreen->nPressed].Type == WidgetField
                && pScreen->pWidgets[pScreen->nPressed].pEdit != 0)
            {
                WidgetFieldClick (&pScreen->pWidgets[pScreen->nPressed], pScreen->pTheme,
                                  pEvent->nX, true);
                ScreenTouch (pScreen, pScreen->nPressed);
                return Reply (ScreenChanged, -1);
            }
            // Dragging out of a control it is holding lets go of it visually
            // and takes it back on the way in — TrackControl, and the reason a
            // mistaken click on a Macintosh could always be taken back.
            const bool bInside = RectContains (pScreen->pWidgets[pScreen->nPressed].Rect,
                                               pEvent->nX, pEvent->nY);
            const bool bShown  = (pScreen->pWidgets[pScreen->nPressed].nState
                                  & StatePressed) != 0;
            if (bInside == bShown)
            {
                return Reply (ScreenIdle, -1);
            }
            SetPressed (pScreen, pScreen->nPressed, bInside);
            return Reply (ScreenChanged, -1);
        }

    case EventMouseDown:
        {
            pScreen->nX = pEvent->nX;
            pScreen->nY = pEvent->nY;
            const int nHit = WidgetHit (pScreen->pWidgets, pScreen->nCount,
                                        pEvent->nX, pEvent->nY);
            if (nHit < 0)
            {
                // Clicking nothing means aiming at nothing: the focus leaves.
                // A field that keeps its caret because the click landed on the
                // background is a field one cannot get out of with the mouse,
                // and that is where the hand goes first.
                if (pScreen->nFocus < 0)
                {
                    return Reply (ScreenIdle, -1);
                }
                SetFocus (pScreen, -1);
                return Reply (ScreenChanged, -1);
            }
            // A row gives the focus to its list, not to itself: the focus rests
            // on things the keyboard can then move around in.
            if (WidgetFocusable (&pScreen->pWidgets[nHit]))
            {
                SetFocus (pScreen, nHit);
            }
            // A click inside a list picks the row it landed on, there and then:
            // a list that only answers on release cannot be dragged through,
            // which is how one has always been read. In its scroller it scrolls
            // instead, and picks nothing.
            if (pScreen->pWidgets[nHit].Type == WidgetList)
            {
                const TRect Bar = WidgetListScroller (&pScreen->pWidgets[nHit],
                                                      pScreen->pTheme);
                if (Bar.nWidth != 0 && RectContains (Bar, pEvent->nX, pEvent->nY))
                {
                    ScrollerClick (pScreen, nHit, pEvent->nX, pEvent->nY);
                    pScreen->nPressed = nHit;
                    return Reply (ScreenChanged, -1);
                }
                TWidget *pList = &pScreen->pWidgets[nHit];
                // A heading that sorts answers as a command: the order is the
                // page's to decide, and it keeps the selection on its volume.
                const int nHeading = WidgetListHeaderAt (pList, pScreen->pTheme,
                                                         pEvent->nX, pEvent->nY);
                if (nHeading >= 0)
                {
                    ScreenTouch (pScreen, nHit);
                    pScreen->nPressed = -1;
                    return Reply (ScreenActivated, nHit, LIST_HEADER_CELL | (unsigned) nHeading);
                }
                const int nItem = WidgetListItemAt (pList, pScreen->pTheme,
                                                    pEvent->nX, pEvent->nY);
                ListChoose (pScreen, nHit, nItem);

                // A click on one of the marks operates it, and puts the
                // keyboard on the column it landed in — so a hand that starts
                // on the mouse and carries on with the keys carries on where it
                // was, rather than back at the beginning of the row.
                // An action row has nothing to select: clicking it is asking
                // for it, there and then. Every other row only becomes the
                // selection, because clicking one of those has a second
                // meaning — reading what it says — and a command has none.
                if (nItem >= 0 && pList->pItems[nItem].bAction)
                {
                    pList->nCell = 0;
                    ScreenTouch (pScreen, nHit);
                    pScreen->nPressed = -1;
                    return Reply (ScreenActivated, nHit, 0);
                }

                unsigned nCol = WidgetListColumnAt (pList, pScreen->pTheme, pEvent->nX);
                if (nCol != 0 && pList->pColumns[nCol - 1].Kind == ListCellText)
                {
                    nCol = 0;                   // words: a click there is on the row
                }
                if (nCol != 0 && nItem >= 0)
                {
                    pList->nCell = nCol;
                    ScreenTouch (pScreen, nHit);
                    if (pList->pItems[nItem].nCell[nCol - 1] & StateDisabled)
                    {
                        pScreen->nPressed = -1;
                        return Reply (ScreenChanged, -1);
                    }
                    pScreen->nPressed = -1;
                    if (PopupColumn (pList, nCol))
                    {
                        // Only on the pop-up itself: the gutter around it is
                        // the row's, and clicking there selects it.
                        if (!RectContains (WidgetListCellRect (pList, pScreen->pTheme, nItem, nCol),
                                           pEvent->nX, pEvent->nY))
                        {
                            return Reply (ScreenChanged, -1);
                        }
                        MenuOpenCell (pScreen, nHit, nItem, nCol);
                        return Reply (ScreenChanged, -1);
                    }
                    return Reply (ScreenActivated, nHit, nCol);
                }
                pList->nCell = 0;
            }
            // A tab answers on the press, like a row: there is nothing to take
            // back, and a page that waits for the release feels slow to turn.
            if (pScreen->pWidgets[nHit].Type == WidgetTabs)
            {
                TWidget *pTabs = &pScreen->pWidgets[nHit];
                const int nTab = WidgetTabAt (pTabs, pScreen->pTheme, pEvent->nX, pEvent->nY);
                pScreen->nPressed = -1;
                if (nTab < 0 || nTab == pTabs->nChoice)
                {
                    return Reply (ScreenChanged, -1);
                }
                pTabs->nChoice = nTab;
                ScreenTouch (pScreen, nHit);
                return Reply (ScreenActivated, nHit);
            }
            // A click on a pop-up opens its menu, which then has every event
            // until it is done with.
            if (pScreen->pWidgets[nHit].Type == WidgetPopup
                && pScreen->pWidgets[nHit].pItems != 0)
            {
                MenuOpen (pScreen, nHit);
                pScreen->nPressed = -1;
                return Reply (ScreenChanged, -1);
            }
            // A click on a slider puts the thumb under the hand and holds it
            // there until the button comes up. It answers as a change, never
            // as an activation: nothing is done until the page's button is.
            if (pScreen->pWidgets[nHit].Type == WidgetSlider)
            {
                const TWidget *p = &pScreen->pWidgets[nHit];
                SliderTo (pScreen, nHit, WidgetSliderValueAt (p, pScreen->pTheme, pEvent->nX));
                ScreenTouch (pScreen, nHit);
                pScreen->nPressed = nHit;
                return Reply (ScreenChanged, -1);
            }
            // A click in a field puts the caret where it landed. Without it the
            // only way to reach the middle of a name is to walk there with the
            // arrows, which nobody does.
            if (pScreen->pWidgets[nHit].Type == WidgetField)
            {
                WidgetFieldClick (&pScreen->pWidgets[nHit], pScreen->pTheme, pEvent->nX,
                                  (pEvent->nModifiers & ModShift) != 0);
                ScreenTouch (pScreen, nHit);
            }
            pScreen->nPressed = nHit;
            SetPressed (pScreen, nHit, true);
            return Reply (ScreenChanged, -1);
        }

    case EventMouseUp:
        {
            pScreen->nX = pEvent->nX;
            pScreen->nY = pEvent->nY;
            if (pScreen->nDragList >= 0)
            {
                pScreen->nDragList = -1;
                pScreen->nPressed  = -1;
                return Reply (ScreenIdle, -1);
            }
            const int nPressed = pScreen->nPressed;
            if (nPressed < 0)
            {
                return Reply (ScreenIdle, -1);
            }
            if (pScreen->pWidgets[nPressed].Type == WidgetSlider)
            {
                pScreen->nPressed = -1;
                return Reply (ScreenIdle, -1);
            }
            SetPressed (pScreen, nPressed, false);
            pScreen->nPressed = -1;
            if (!RectContains (pScreen->pWidgets[nPressed].Rect, pEvent->nX, pEvent->nY))
            {
                return Reply (ScreenChanged, -1);       // let go outside: taken back
            }
            ScreenOperate (pScreen, nPressed);
            return Reply (ScreenActivated, nPressed);
        }

    default:
        return Reply (ScreenIdle, -1);
    }
}

void ScreenFocus (TScreen *pScreen, int nIndex)
{
    if (nIndex >= 0 && nIndex < (int) pScreen->nCount
        && WidgetFocusable (&pScreen->pWidgets[nIndex]))
    {
        SetFocus (pScreen, nIndex);
    }
}
