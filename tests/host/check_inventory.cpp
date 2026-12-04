// check_inventory.cpp — every volume on a card reaches the boot menu.
//
// HfsInventory() lists the HFS images at the root of the card, up to the
// caller's ceiling, in the directory's order. With a ceiling of eight, a card
// holding a dozen images (each System's installed disk and its CD) lost the
// ones after the eighth, and which ones depended on the directory. Here a
// temporary folder stands for the card, as the desktop's CardPath() makes it,
// and twelve small volumes are made in it.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sysdeps.h"
#include "hfs_volume_okapia.h"
#include "okapia_chooser.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char s_Card[256];
static int  s_nFailures;

bool CardSync (const char *pPath)
{
    return true;
}

// The desktop's CardPath(): a card path, under the card's folder.
const char *CardPath (const char *pPath)
{
    static char Ring[4][512];
    static unsigned n;
    char *p = Ring[n++ % 4];
    snprintf (p, sizeof Ring[0], "%s%s", s_Card, pPath);
    return p;
}

// hfs_volume_okapia.cpp reads an image's header through these, with the path
// CardPath() already gave it.
size_t Sys_read (void *fh, void *buffer, long long offset, size_t length)
{
    return pread ((int) (long) fh, buffer, length, (off_t) offset);
}
void *Sys_open (const char *pName, bool, bool)
{
    int nFD = open (pName, O_RDONLY);
    return nFD < 0 ? 0 : (void *) (long) nFD;
}
void Sys_close (void *fh) { close ((int) (long) fh); }

static void Expect (bool bOK, const char *pWhat)
{
    printf ("  %s %s\n", bOK ? "ok  " : "FAIL", pWhat);
    if (!bOK)
        s_nFailures++;
}

int main (void)
{
    snprintf (s_Card, sizeof s_Card, "/tmp/okapia-check-inventory-%d", (int) getpid ());
    if (mkdir (s_Card, 0700) != 0)
    {
        printf ("cannot make %s\n", s_Card);
        return 1;
    }

    printf ("a card with twelve volumes\n");
    static const unsigned VOLUMES = 12;
    for (unsigned i = 0; i < VOLUMES; i++)
    {
        char Path[64], Name[28];
        snprintf (Path, sizeof Path, "/Volume %02u.%s", i, i % 2 ? "iso" : "image");
        snprintf (Name, sizeof Name, "Volume %02u", i);
        int nFD = open (CardPath (Path), O_RDWR | O_CREAT | O_TRUNC, 0600);
        const bool bMade = nFD >= 0 && ftruncate (nFD, 1024 * 1024) == 0;
        if (nFD >= 0)
        {
            close (nFD);
        }
        if (!bMade || !HfsFormat (Path, Name))
        {
            Expect (false, "a 1 MB volume made on the card");
        }
    }

    static THfsVolumeInfo Found[CHOOSER_MAX];
    Expect (CHOOSER_MAX >= VOLUMES, "the boot menu's ceiling holds them");
    Expect (HfsInventory (Found, CHOOSER_MAX) == VOLUMES, "and all twelve are listed");
    // The ceiling still holds, and says so in the log rather than overrunning.
    Expect (HfsInventory (Found, 8) == 8, "a lower ceiling stops at itself");

    for (unsigned i = 0; i < VOLUMES; i++)
    {
        char Path[64];
        snprintf (Path, sizeof Path, "/Volume %02u.%s", i, i % 2 ? "iso" : "image");
        unlink (CardPath (Path));
    }
    rmdir (s_Card);

    printf ("\n%s\n", s_nFailures == 0 ? "all passed" : "FAILURES");
    return s_nFailures == 0 ? 0 : 1;
}
