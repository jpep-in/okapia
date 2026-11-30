/*
 * mac_executing_okapia.cpp — is there a 68000 executing right now?
 *
 * mac_encoding_okapia.cpp asks the Macintosh which alphabet it writes in, and
 * input_okapia.cpp tells it the mouse's resolution; both mean running 68k code.
 * ExtFSInit() converts the shared volume's name before the processor has
 * started, so something has to say when it is safe. cpu_do_check_ticks() runs
 * only from inside the interpreter, which makes it the one to say yes
 * (cpu_ticks_okapia.cpp); kernel.cpp says no once Start680x0() has returned.
 *
 * The no is not a formality. A restart from Mac OS runs InitAll() again before
 * the processor, on a RAM block that still holds the last Macintosh, so a flag
 * left set has the converter run a dead System's code there: System 4.0 on the
 * SE ROM, whose first run never asked, hung in ExtFSInit() on its second start.
 * tests/host/check_encoding.cpp keeps it.
 *
 * Kept apart from cpu_ticks_okapia.cpp, which needs Circle, so that the host
 * test links this very file.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

static bool s_bExecuting;

bool MacIsExecuting (void)
{
    return s_bExecuting;
}

void MacStartedExecuting (void)
{
    s_bExecuting = true;
}

void MacStoppedExecuting (void)
{
    s_bExecuting = false;
}
