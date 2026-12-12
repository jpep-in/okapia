/*
 * rig_circle.cpp — the bench rig's serial console, once the Macintosh has stopped.
 *
 * A board on a bench rig (docs/contributing/testing-and-debugging.md) boots its
 * kernel over the network and logs to its UART; what still took a person was
 * reading the results off the card and pressing the power button again. This
 * console does both from the cable: after a clean stop, the board reads lines
 * on its UART and answers
 *
 *   ls <folder>      the folder's files: "rig-ls <size> <name>", then "rig-ls-end"
 *   cat <file>       the file in hex: "rig-cat-begin <size> <file>", lines of
 *                    "rig-x <hex>", then "rig-cat-end <sum>", the bytes' 32-bit sum
 *   prefs <file>     the card's Okapia_Prefs becomes a copy of <file>, one of the
 *                    card's Okapia_Prefs.*: the next boot starts another System
 *                    ("rig-prefs <size>" or "rig-error ...")
 *   tests <list>     shared/OkapiaBench Tests holds <list>, the tests the next
 *                    run of OkapiaBench makes (tools/okapiabench/picks.c), or
 *                    is removed for "all": "rig-tests <list>" or "rig-error ..."
 *   reboot           the board restarts, and the rig's TFTP serves the next kernel
 *
 * paths relative to the card's root. prefs and tests are the only writes, and
 * they write as SavePrefs() does (prefs_okapia.cpp): the file whole beside the
 * old one, synced, then renamed over it, so a stop at any point leaves the old
 * file or the new one, and LoadPrefs() or OkapiaBench reads either. It is there only when cmdline.txt says
 * okapiarig=1, which the rig's TFTP folder does and an Okapia card does not: on
 * anyone else's board the stop stays the stop.
 *
 * Only after the stop. By then both Macintoshes have closed their disks
 * (main_okapia.cpp's DiskExit), so the card is the console's alone; while one
 * runs, nothing but the engine touches it (AGENTS.md). The serial device is
 * Circle's polled one (hal_circle.h): reading it here takes no interrupt.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hal_circle.h"

#include <circle/devicenameservice.h>
#include <circle/koptions.h>
#include <circle/logger.h>
#include <circle/startup.h>
#include <circle/timer.h>
#include <fatfs/ff.h>

#include <stdio.h>
#include <string.h>

static const char FROM[] = "okapia-rig";

static void Put (CDevice *pSerial, const char *pText)
{
    pSerial->Write (pText, strlen (pText));
}

static void Path (char *pOut, size_t nSize, const char *pArg)
{
    while (*pArg == ' ' || *pArg == '/')
    {
        pArg++;
    }
    snprintf (pOut, nSize, "SD:/%s", pArg);
}

static void List (CDevice *pSerial, const char *pArg)
{
    char Folder[300];
    Path (Folder, sizeof Folder, pArg);
    FATFS_DIR Dir;
    FILINFO Info;
    char Line[320];
    if (f_opendir (&Dir, Folder) == FR_OK)
    {
        while (f_readdir (&Dir, &Info) == FR_OK && Info.fname[0] != '\0')
        {
            snprintf (Line, sizeof Line, "rig-ls %lu %s\n",
                      (unsigned long) Info.fsize, Info.fname);
            Put (pSerial, Line);
        }
        f_closedir (&Dir);
    }
    else
    {
        snprintf (Line, sizeof Line, "rig-error no folder %s\n", Folder);
        Put (pSerial, Line);
    }
    Put (pSerial, "rig-ls-end\n");
}

static void Cat (CDevice *pSerial, const char *pArg)
{
    char File[300];
    Path (File, sizeof File, pArg);
    char Line[320];
    FIL Fil;
    if (f_open (&Fil, File, FA_READ) != FR_OK)
    {
        snprintf (Line, sizeof Line, "rig-error no file %s\n", File);
        Put (pSerial, Line);
        Put (pSerial, "rig-cat-end 0\n");
        return;
    }
    snprintf (Line, sizeof Line, "rig-cat-begin %lu %s\n", (unsigned long) f_size (&Fil), File);
    Put (pSerial, Line);

    static const char Hex[] = "0123456789abcdef";
    unsigned char Buffer[64];
    unsigned nSum = 0;
    UINT nRead;
    while (f_read (&Fil, Buffer, sizeof Buffer, &nRead) == FR_OK && nRead > 0)
    {
        char *p = Line;
        memcpy (p, "rig-x ", 6);
        p += 6;
        for (UINT i = 0; i < nRead; i++)
        {
            nSum += Buffer[i];
            *p++ = Hex[Buffer[i] >> 4];
            *p++ = Hex[Buffer[i] & 15];
        }
        *p++ = '\n';
        pSerial->Write (Line, p - Line);
    }
    f_close (&Fil);
    snprintf (Line, sizeof Line, "rig-cat-end %08x\n", nSum);
    Put (pSerial, Line);
}

static void Prefs (CDevice *pSerial, const char *pArg)
{
    while (*pArg == ' ' || *pArg == '/')
    {
        pArg++;
    }
    char Line[320];
    if (strncmp (pArg, "Okapia_Prefs.", 13) != 0 || strchr (pArg, '/') != 0
        || strcmp (pArg, "Okapia_Prefs.new") == 0)
    {
        Put (pSerial, "rig-error prefs takes one of the card's Okapia_Prefs.*\n");
        return;
    }
    char From[300];
    Path (From, sizeof From, pArg);
    FIL In, Out;
    if (f_open (&In, From, FA_READ) != FR_OK)
    {
        snprintf (Line, sizeof Line, "rig-error no file %s\n", From);
        Put (pSerial, Line);
        return;
    }
    static const char New[] = "SD:/Okapia_Prefs.new", Final[] = "SD:/Okapia_Prefs";
    if (f_open (&Out, New, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        f_close (&In);
        Put (pSerial, "rig-error cannot write Okapia_Prefs.new\n");
        return;
    }
    unsigned char Buffer[512];
    UINT nRead, nWritten;
    bool bOK = true;
    while (bOK && f_read (&In, Buffer, sizeof Buffer, &nRead) == FR_OK && nRead > 0)
    {
        bOK = f_write (&Out, Buffer, nRead, &nWritten) == FR_OK && nWritten == nRead;
    }
    const unsigned long nSize = (unsigned long) f_size (&Out);
    bOK = bOK && nSize == (unsigned long) f_size (&In) && f_sync (&Out) == FR_OK;
    f_close (&In);
    bOK = f_close (&Out) == FR_OK && bOK;
    if (!bOK)
    {
        f_unlink (New);
        Put (pSerial, "rig-error the copy failed; Okapia_Prefs unchanged\n");
        return;
    }
    const FRESULT nGone = f_unlink (Final);
    if ((nGone != FR_OK && nGone != FR_NO_FILE) || f_rename (New, Final) != FR_OK)
    {
        Put (pSerial, "rig-error the rename failed; Okapia_Prefs.new holds the copy\n");
        return;
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Okapia_Prefs is now a copy of %s", pArg);
    snprintf (Line, sizeof Line, "rig-prefs %lu\n", nSize);
    Put (pSerial, Line);
}

// The words of a test list (tools/okapiabench/picks.c): names, "name@8", "name@*",
// "prefix_", "none", "all", apart by commas. OkapiaBench reads 1 KB of it.
static void Tests (CDevice *pSerial, const char *pArg)
{
    while (*pArg == ' ')
    {
        pArg++;
    }
    const size_t nLength = strlen (pArg);
    char Line[320];
    bool bOK = nLength > 0 && nLength < 1024;
    for (const char *p = pArg; bOK && *p != '\0'; p++)
    {
        bOK = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9')
              || strchr ("_@*,-.", *p) != 0;
    }
    if (!bOK)
    {
        Put (pSerial, "rig-error tests takes names, name@bits, name@*, prefix_, none or all, apart by commas\n");
        return;
    }
    static const char New[] = "SD:/shared/OkapiaBench Tests.new", Final[] = "SD:/shared/OkapiaBench Tests";
    if (strcmp (pArg, "all") == 0)
    {
        const FRESULT nGone = f_unlink (Final);
        if (nGone != FR_OK && nGone != FR_NO_FILE)
        {
            Put (pSerial, "rig-error cannot remove shared/OkapiaBench Tests\n");
            return;
        }
    }
    else
    {
        FIL Out;
        UINT nWritten;
        if (f_open (&Out, New, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        {
            Put (pSerial, "rig-error cannot write shared/OkapiaBench Tests.new\n");
            return;
        }
        bOK = f_write (&Out, pArg, (UINT) nLength, &nWritten) == FR_OK && nWritten == nLength
              && f_sync (&Out) == FR_OK;
        bOK = f_close (&Out) == FR_OK && bOK;
        const FRESULT nGone = bOK ? f_unlink (Final) : FR_OK;
        if (!bOK || (nGone != FR_OK && nGone != FR_NO_FILE) || f_rename (New, Final) != FR_OK)
        {
            f_unlink (New);
            Put (pSerial, "rig-error the write failed; the list may be gone, OkapiaBench then runs every test\n");
            return;
        }
    }
    CLogger::Get ()->Write (FROM, LogNotice, "OkapiaBench's next run: %s", pArg);
    snprintf (Line, sizeof Line, "rig-tests %.290s\n", pArg);
    Put (pSerial, Line);
}

void BoardRigConsole (void)
{
    CKernelOptions *pOptions = CKernelOptions::Get ();
    if (pOptions == 0 || pOptions->GetAppOptionDecimal ("okapiarig", 0) != 1)
    {
        return;
    }
    CDevice *pSerial = CDeviceNameService::Get ()->GetDevice ("ttyS1", FALSE);
    if (pSerial == 0)
    {
        CLogger::Get ()->Write (FROM, LogWarning, "okapiarig=1, but no serial device: no console");
        return;
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Rig console: ls <folder>, cat <file>, prefs <file>, tests <list>, reboot");
    BoardLogFlush ();
    Put (pSerial, "rig-ready\n");

    char Command[256];
    unsigned nLength = 0;
    for (;;)
    {
        char c;
        if (pSerial->Read (&c, 1) != 1)
        {
            CTimer::Get ()->MsDelay (1);
            continue;
        }
        if (c != '\n' && c != '\r')
        {
            if (nLength < sizeof Command - 1)
            {
                Command[nLength++] = c;
            }
            continue;
        }
        Command[nLength] = '\0';
        nLength = 0;
        if (Command[0] == '\0')
        {
            continue;
        }
        if (strcmp (Command, "reboot") == 0)
        {
            CLogger::Get ()->Write (FROM, LogNotice, "Rebooting at the rig's request");
            BoardLogFlush ();
            reboot ();
        }
        else if (strncmp (Command, "ls ", 3) == 0 || strcmp (Command, "ls") == 0)
        {
            List (pSerial, Command + 2);
        }
        else if (strncmp (Command, "cat ", 4) == 0)
        {
            Cat (pSerial, Command + 4);
        }
        else if (strncmp (Command, "prefs ", 6) == 0)
        {
            Prefs (pSerial, Command + 6);
        }
        else if (strncmp (Command, "tests ", 6) == 0)
        {
            Tests (pSerial, Command + 6);
        }
        else
        {
            Put (pSerial, "rig-error unknown command\n");
        }
        Put (pSerial, "rig-ready\n");
    }
}
