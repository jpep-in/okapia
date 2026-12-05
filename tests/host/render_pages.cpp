/*
 * render_pages.cpp — draw the settings, the information pane and a confirmation.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "okapia_confirm.h"
#include "okapia_datetime.h"
#include "okapia_info.h"
#include "okapia_journal.h"
#include "okapia_network.h"
#include "okapia_newvolume.h"
#include "okapia_screen.h"
#include "okapia_display.h"
#include "okapia_settings.h"
#include "okapia_strings.h"

void SettingsSample (TSettings *p);
void InfoSample (TInfo *p);
void NetworkSample (TNetwork *p);
void ConfirmSample (TConfirm *p);
void ShutDownSample (TConfirm *p);
void NewVolumeSample (TNewVolume *p);

static bool WritePPM (const char *pPath, const unsigned *pPixels, unsigned w, unsigned h)
{
    FILE *f = fopen (pPath, "wb");
    if (f == 0) return false;
    fprintf (f, "P6\n%u %u\n255\n", w, h);
    for (unsigned i = 0; i < w * h; i++)
    {
        const unsigned c = pPixels[i];
        const unsigned char t[3] = { (unsigned char)(c>>16), (unsigned char)(c>>8),
                                     (unsigned char) c };
        fwrite (t, 1, 3, f);
    }
    fclose (f);
    return true;
}

// The focus settles exactly as the firmware settles it before showing anything,
// so a picture taken here is the picture the machine draws.
static void Settle (TSurface *s, unsigned (*Widgets) (TWidget **))
{
    TTheme T;
    ThemeMake (ThemeScaleFor (s->nWidth, s->nHeight), &T);
    TWidget *pW = 0;
    const unsigned n = Widgets (&pW);
    TScreen Screen;
    ScreenInit (&Screen, &T, pW, n);
}

int main (int argc, char **argv)
{
    const char *pStem = argc > 1 ? argv[1] : "page";
    const unsigned nScale = argc > 2 ? (unsigned) atoi (argv[2]) : 1;
    if (argc > 3)
    {
        StringsSetLanguage (StringsFromCode (argv[3]));
    }
    const unsigned w = 640 * nScale, h = 480 * nScale;
    unsigned *px = (unsigned *) calloc ((size_t) w * h, sizeof (unsigned));
    if (px == 0) return 1;
    TSurface s = { (unsigned char *) px, w, h, w * (unsigned) sizeof (unsigned) };

    char Path[256];
    unsigned nAt;

    TSettings Settings;
    SettingsSample (&Settings);
    SettingsDraw (&s, &Settings);
    Settle (&s, SettingsWidgets);
    SettingsRepaint (&s);
    nAt = StrAppend (Path, sizeof Path, 0, pStem);
    StrAppend (Path, sizeof Path, nAt, "-settings.ppm");
    if (!WritePPM (Path, px, w, h)) return 1;
    printf ("%s\n", Path);

    TNetwork Network;
    NetworkSample (&Network);
    NetworkDraw (&s, &Network);
    Settle (&s, NetworkWidgets);
    NetworkRepaint (&s);
    nAt = StrAppend (Path, sizeof Path, 0, pStem);
    StrAppend (Path, sizeof Path, nAt, "-network.ppm");
    if (!WritePPM (Path, px, w, h)) return 1;
    printf ("%s\n", Path);

    TInfo Info;
    InfoSample (&Info);
    InfoDraw (&s, &Info);
    Settle (&s, InfoWidgets);
    InfoRepaint (&s);
    nAt = StrAppend (Path, sizeof Path, 0, pStem);
    StrAppend (Path, sizeof Path, nAt, "-info.ppm");
    if (!WritePPM (Path, px, w, h)) return 1;
    printf ("%s\n", Path);

    // The Mac's screen on a 1920x1200 monitor, starting in thousands.
    static TDisplaySettings Display = {};
    Display.Output = Display.Preferred = {1920, 1200};
    Display.Start = {1280, 800};
    StrAppend (Display.Monitor, sizeof Display.Monitor, 0, "DELL U2412M");
    Display.nStartBits = 16;
    DisplayDraw (&s, &Display);
    Settle (&s, DisplayWidgets);
    DisplayRepaint (&s);
    nAt = StrAppend (Path, sizeof Path, 0, pStem);
    StrAppend (Path, sizeof Path, nAt, "-display.ppm");
    if (!WritePPM (Path, px, w, h)) return 1;
    printf ("%s\n", Path);

    // The log as the board writes it: the lines of a short boot.
    static TJournal Journal;
    JournalClear (&Journal);
    static const char *const Lines[] =
    {
        "Sep 15 02:36:33.24 okapia-board: ARM clock: 1500 MHz, SoC at 41 C",
        "Sep 15 02:36:33.27 emmc: Found a valid version 3.0x SD card",
        "Sep 15 02:36:33.58 okapia-board: Logging to /okapia.log every few seconds",
        "Sep 15 02:36:33.58 okapia: 256 MB RAM, model 5, CPU 68040, FPU yes, sound on",
        "Sep 15 02:36:34.82 usbdev0-1: Using device/interface int3-1-1",
        "Sep 15 02:36:35.17 okapia-output: Display 1920x1200, 32 bpp, pitch 7680",
        "Sep 15 02:36:38.13 card: Boot volume: /machd76.image",
        "Sep 15 02:36:38.14 okapia: /machd76.image: \"System\" says System 7.6.1, 68k",
        "Sep 15 02:36:39.18 okapia: Macintosh idle: it has finished starting (6400 ms)"
    };
    for (unsigned i = 0; i < 3; i++)
        for (const char *pLine : Lines)
        {
            JournalAppend (&Journal, pLine, (unsigned) strlen (pLine));
            JournalAppend (&Journal, "\n", 1);
        }
    Journal.bSerial = false;
    Journal.bCounters = true;
    JournalDraw (&s, &Journal);
    Settle (&s, JournalWidgets);
    JournalRepaint (&s);
    nAt = StrAppend (Path, sizeof Path, 0, pStem);
    StrAppend (Path, sizeof Path, nAt, "-journal.ppm");
    if (!WritePPM (Path, px, w, h)) return 1;
    printf ("%s\n", Path);

    // One of each level. They are a promise about consequences, and the only
    // way to see whether three marks read as three different promises is to put
    // them side by side.
    static const struct { TConfirmLevel Level; const char *pSuffix; } Levels[] =
    {
        { ConfirmNote,    "-confirm-note.ppm"    },
        { ConfirmCaution, "-confirm.ppm"         },
        { ConfirmStop,    "-confirm-stop.ppm"    }
    };
    for (unsigned i = 0; i < sizeof Levels / sizeof Levels[0]; i++)
    {
        TConfirm Confirm;
        ConfirmSample (&Confirm);
        Confirm.Level = Levels[i].Level;
        // The choices on the caution only, which is the alert that has them;
        // the other two show the plain form.
        if (Confirm.Level != ConfirmCaution)
        {
            Confirm.nChoices = 0;
        }
        // The note is the shut down alert, with its Restart.
        if (Confirm.Level == ConfirmNote)
        {
            ShutDownSample (&Confirm);
        }
        ConfirmDraw (&s, &Confirm);
        Settle (&s, ConfirmWidgets);
        ConfirmRepaint (&s);
        nAt = StrAppend (Path, sizeof Path, 0, pStem);
        StrAppend (Path, sizeof Path, nAt, Levels[i].pSuffix);
        if (!WritePPM (Path, px, w, h)) return 1;
        printf ("%s\n", Path);
    }

    // The date's (i): a note in paragraphs, with one answer.
    {
        TConfirm Help;
        memset (&Help, 0, sizeof Help);
        Help.Level  = ConfirmNote;
        Help.pTitle = Str (StrClockGroup);
        Help.pBody  = Str (StrClockHelp);
        Help.pYes   = Str (StrOk);
        ConfirmDraw (&s, &Help);
        Settle (&s, ConfirmWidgets);
        ConfirmRepaint (&s);
        nAt = StrAppend (Path, sizeof Path, 0, pStem);
        StrAppend (Path, sizeof Path, nAt, "-clock-note.ppm");
        if (!WritePPM (Path, px, w, h)) return 1;
        printf ("%s\n", Path);
    }

    TNewVolume New;
    NewVolumeSample (&New);
    NewVolumeDraw (&s, &New);
    Settle (&s, NewVolumeWidgets);
    NewVolumeRepaint (&s);
    nAt = StrAppend (Path, sizeof Path, 0, pStem);
    StrAppend (Path, sizeof Path, nAt, "-newvolume.ppm");
    if (!WritePPM (Path, px, w, h)) return 1;
    printf ("%s\n", Path);

    free (px);
    return 0;
}
