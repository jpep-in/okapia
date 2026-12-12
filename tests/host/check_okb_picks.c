/*
 * check_okb_picks.c — OkapiaBench's list of tests (tools/okapiabench/picks.c)
 *
 * What the words of "OkapiaBench Tests" choose: a test at the screen's depth,
 * in one pass of the depth sweep or in all of them, a family, none, all; and
 * which families and passes OkapiaBench prepares for a list.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>

#include "picks.h"

static int s_nFailed;

static void Expect (int bGot, int bWant, const char *pWhat)
{
    if (bGot != bWant)
    {
        printf ("FAIL %s: %d, expected %d\n", pWhat, bGot, bWant);
        s_nFailed++;
    }
}

static void Set (const char *pText)
{
    benchSetTests (pText, (long) strlen (pText));
}

int main (void)
{
    // No file: every test, every pass
    Expect (benchTestsListed (), 0, "no list");
    Expect (benchListWants ("cpu_interp", ""), 1, "no list: cpu_interp");
    Expect (benchListWants ("qd_rects", "@8"), 1, "no list: qd_rects@8");
    Expect (benchListWantsDepth (16), 1, "no list: pass 16");

    Set ("cpu_interp, qd_rects@8\r\nemb_\ttb_events qd_scroll@*");
    Expect (benchTestsListed (), 1, "list");
    Expect (benchListCount (), 5, "five words");
    Expect (benchListWants ("cpu_interp", ""), 1, "cpu_interp");
    Expect (benchListWants ("cpu_interp", "@8"), 0, "a bare name is not in the sweep");
    Expect (benchListWants ("cpu_sort", ""), 0, "cpu_sort");
    Expect (benchListWants ("cpu_interpx", ""), 0, "a name is whole");
    Expect (benchListWants ("qd_rects", "@8"), 1, "qd_rects@8");
    Expect (benchListWants ("qd_rects", "@16"), 0, "qd_rects@16");
    Expect (benchListWants ("qd_rects", ""), 0, "qd_rects at the screen's depth");
    Expect (benchListWants ("qd_scroll", ""), 1, "qd_scroll@*: the screen's depth");
    Expect (benchListWants ("qd_scroll", "@1"), 1, "qd_scroll@*: pass 1");
    Expect (benchListWants ("emb_nsichneu", ""), 1, "emb_: a family");
    Expect (benchListWants ("emb_aha-mont64", ""), 1, "emb_: a name with a hyphen");
    Expect (benchListWants ("tb_events", ""), 1, "tb_events");
    Expect (benchListWantsFamily ("cpu_"), 1, "family cpu_ for cpu_interp");
    Expect (benchListWantsFamily ("app_"), 0, "family app_");
    Expect (benchListWantsFamily ("qd_"), 1, "family qd_");
    Expect (benchListWantsFamily ("cqd_"), 0, "family cqd_");
    Expect (benchListWantsDepth (8), 1, "pass 8");
    Expect (benchListWantsDepth (16), 1, "pass 16, for qd_scroll@*");

    Set ("qd_rects@8");
    Expect (benchListWantsDepth (8), 1, "only pass 8");
    Expect (benchListWantsDepth (1), 0, "not pass 1");
    Expect (benchListWantsDepth (32), 0, "not pass 32");

    Set ("cqd_");
    Expect (benchListWants ("cqd_rgb", "@32"), 1, "cqd_ in a pass");
    Expect (benchListWants ("qd_rects", ""), 0, "cqd_ is not qd_");
    Expect (benchListWantsDepth (1), 1, "cqd_: every pass");

    Set ("cpu_interp");
    Expect (benchListWantsDepth (8), 0, "a bare name asks for no pass");

    Set ("none");
    Expect (benchTestsListed (), 1, "none: a list");
    Expect (benchListCount (), 0, "none: no word");
    Expect (benchListWants ("cpu_sieve", ""), 0, "none: no test");
    Expect (benchListWantsFamily ("cpu_"), 0, "none: no family");
    Expect (benchListWantsDepth (8), 0, "none: no pass");

    Set ("");
    Expect (benchListWants ("cpu_sieve", ""), 0, "an empty file: no test");

    Set ("cpu_interp,all");
    Expect (benchTestsListed (), 0, "all");
    Expect (benchListWants ("qd_text", "@32"), 1, "all: qd_text@32");

    // A word too long names nothing, not even what it would be cut to
    Set ("cpu_interp_and_a_very_l_and_more cpu_sort");
    Expect (benchListCount (), 1, "a long word is dropped");
    Expect (benchListWants ("cpu_interp_and_a_very_l", ""), 0, "a long word, cut");

    if (s_nFailed != 0)
    {
        printf ("OkapiaBench's list: %d check(s) failed\n", s_nFailed);
        return 1;
    }
    printf ("OkapiaBench's list: OK\n");
    return 0;
}
