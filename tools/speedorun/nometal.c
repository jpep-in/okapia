/* nometal.c - lets upstream Basilisk II and SheepShaver run with no display.
 *
 * On macOS both ask SDL for a Metal window whenever MTLCreateSystemDefaultDevice
 * gives a device (MetalIsAvailable, BasiliskII/src/MacOSX/utils_macosx.mm), and
 * SDL's dummy video driver, the only one an ssh session can use, refuses Metal
 * windows: the emulator quits after "Reading ROM file..." without a word.
 * Loaded with DYLD_INSERT_LIBRARIES, this answers "no Metal device", so they
 * make a plain window and draw it with the renderer the prefs name
 * (`sdlrender software`). Their own code is run unchanged (tools/speedorun/bench.sh).
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
extern void *MTLCreateSystemDefaultDevice(void);

static void *no_metal_device(void)
{
	return 0;
}

__attribute__((used, section("__DATA,__interpose")))
static const struct { const void *replacement, *replacee; } interpose[] = {
	{ (const void *)no_metal_device, (const void *)MTLCreateSystemDefaultDevice },
};
