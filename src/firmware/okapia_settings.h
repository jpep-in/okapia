/*
 * okapia_settings.h — the settings screen.
 *
 * What is here and what is not is the whole design, and the rule is the same
 * one §7.12 states: a setting earns its place when the guest cannot make it
 * itself, when the need appears *after* the card was written, when Okapia's own
 * code really consumes it, and — the point of the firmware — when it can
 * unblock a machine that will not start. Everything else stays in the file,
 * where it has always been editable, and the README documents it.
 *
 * Like the chooser, this knows nothing about a preferences file. It is handed
 * values and answers values; the caller reads and writes. That is what lets the
 * whole screen be driven by synthetic events on a development machine.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef _okapia_settings_h
#define _okapia_settings_h

#include "okapia_widgets.h"
#include "okapia_datetime.h"

// Where the Mac's sound comes out. Four states and not a boolean, because
// audio_okapia.cpp hard-codes the jack — which a Pi 5 does not have, and which
// is the wrong socket on a television. Off is first so that a card whose value
// is missing or unreadable stays silent: a device claimed and not working is
// what froze the guest once already (docs/topics/sound.md).
enum TSoundOutput
{
    SoundOff,
    SoundHDMI,
    SoundJack,
    SoundUSB,
    SoundBuiltIn,                       // a desktop's own output, the host's default
    SoundOutputCount
};

// The name of a shared volume ends up in a Pascal string in the volume record,
// so twenty-seven characters and a terminator is all there is room for.
static const unsigned SETTINGS_NAME = 28;

// The folder on the card that the Mac sees. A path and not a name: it is the
// one setting here that names something outside the Macintosh.
static const unsigned SETTINGS_PATH = 64;

struct TSettingsValues
{
    unsigned nMemoryMB;
    int      nMouseDpi;                 // what the pointing device reports per inch
    unsigned nSound;                    // TSoundOutput
    unsigned nLanguage;                 // TLanguage
    // Open the boot menu at every start, without holding Option and without
    // waiting out the window. A habit rather than a setting of the Macintosh:
    // whoever changes System every day wants it, whoever changes it twice a
    // year does not — and a board with no keyboard has no other way to ask.
    bool     bBootMenu;
    // The 68k engine's experimental translator (preference jit), read at every
    // start of the Macintosh. On this page rather than only in the file because
    // a mode that hangs the Macintosh is exactly what has to be undone without
    // taking the card out.
    bool     bJit;
    // The PowerPC engine's translator (preference jitppc), read when that
    // engine starts; a change at an in-place restart resets the board
    // (FirmwareStartupSame). Here for the same reason as bJit.
    bool     bJitPpc;
    // The processor the PowerPC Macintosh is told it has: 0 for Auto
    // (preference cpuppcauto), else the model in cpuppc (6049 is a 604e). Here because what
    // Apple System Profiler says of a G4 under Mac OS 8 is the first thing
    // anyone checks, and the answer depends on the System chosen.
    int      nCpuPpc;
    bool     bShared;                   // the shared folder is offered at all
    char     SharedPath[SETTINGS_PATH]; // where it is on the card
    char     SharedName[SETTINGS_NAME]; // what the Mac calls it on the desktop
};

struct TSettings
{
    TSettingsValues V;
    // One bit per TSoundOutput, for the outputs this board actually has. Circle
    // builds USB audio for a Pi 4 and a Pi 5 only, so on a Pi 3 the entry has
    // to be there and unusable rather than absent: an option that vanishes
    // between two machines reads as a version difference, and a greyed one says
    // what is true. Zero means "offer them all", so a caller that has not
    // thought about it does not silently offer nothing.
    unsigned nSoundAvailable;
    // One bit per TSoundOutput the list shows at all, enabled or grey. Zero
    // means the board's four. A desktop shows only what it has — Off and its
    // built-in output — since an HDMI socket greyed on a laptop says nothing.
    unsigned nSoundOffered;
    // Whether this image carries the translator at all (OKAPIA_JIT_ARM64). A
    // fact about the image, like the sound outputs about the board: without it
    // the box is there and grey, and its value is kept as the file had it.
    bool bJitAvailable;
    bool bJitPpcAvailable;              // the same for the PowerPC one (OKAPIA_JIT_PPC)
    // A desktop's network, on this page rather than a page of its own: the
    // host's, shared (1), or none (0). The caller turns it into the network's
    // kind; a board leaves bNetworkOffered false and has its Network page.
    bool     bNetworkOffered;
    unsigned nNetwork;
    // What they were when the screen opened. Kept so that the screen can say
    // whether anything asked for a restart, which is not the same question as
    // whether anything changed.
    TSettingsValues Opened;
    // The group "Date & Time", whose values are kept apart: they act on the
    // clock at once and are stored on their own (okapia_datetime.h).
    TDateTime Clock;
};

enum TSettingsAction
{
    SettingsNothing,                    // the model changed; repaint and carry on
    // The model changed in a way that moves things: the language, whose labels
    // are not the same width twice. Lay the page out again rather than repaint
    // a geometry that no longer fits its words.
    SettingsRelayout,
    // The zone or the time server changed: the clock may be told at once.
    SettingsClock,
    SettingsClockHelp,                  // the date's (i): say how the clock is kept
    SettingsCpuHelp                     // the processor's (i): say what the choice changes
};

// Whether what has been changed needs the board to start again — as opposed to
// the Macintosh, which starts again every time Start is pressed and therefore
// needs no ceremony at all.
bool SettingsNeedsRestart (const TSettings *pSettings);

// The nearest memory size this screen can offer. A card naming one it cannot —
// hand-edited, or written by another version — would otherwise be shown as the
// closest match and saved as itself, which is the interface lying about what
// pressing the button will do.
unsigned SettingsMemoryOffered (unsigned nMB);

void SettingsDraw (TSurface *pSurface, TSettings *pSettings);
void SettingsRepaint (TSurface *pSurface);
unsigned SettingsWidgets (TWidget **ppList);

// The frame the last layout drew, so a test can check that nothing strayed
// into its border. Every element spilling out was invisible in the numbers
// until the numbers were asked for.
TRect SettingsDialog (void);

// Whether the last SettingsDraw ran out of room.
bool SettingsOverflowed (void);
void SettingsSync (TSettings *pSettings);
TSettingsAction SettingsOperate (TSettings *pSettings, int nIndex);

#endif
