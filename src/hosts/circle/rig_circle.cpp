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
 *   reboot           the board restarts, and the rig's TFTP serves the next kernel
 *
 * paths relative to the card's root. It is there only when cmdline.txt says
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
    CLogger::Get ()->Write (FROM, LogNotice, "Rig console: ls <folder>, cat <file>, reboot");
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
        else
        {
            Put (pSerial, "rig-error unknown command\n");
        }
        Put (pSerial, "rig-ready\n");
    }
}
