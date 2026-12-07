//
// sound_desktop.cpp — the board's sound device and its chime, on a desktop.
//
// audio_okapia.cpp, the Pi's pump, is compiled unchanged: it pulls the
// Macintosh's samples on the tick and writes them into the device's queue, as
// into Circle's PWM, HDMI or USB device. Here the queue is an SDL audio stream
// on the host's default output, 44.1 kHz 16-bit stereo, and every output the
// preferences name ("jack", "hdmi", "usb") is that one; "off" stays silent,
// decided by audio_okapia.cpp as on the board.
//
// The chime is board_sound_circle.cpp's idea, read from the ROM the startup
// volume will use (rom_chime.cpp), rendered once and queued whole: the stream
// plays it while the boot menu's window is grey.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//

#include "okapia_circle.h"
#include "hal_circle.h"
#include "okapia_card.h"
#include "okapia_host.h"
#include "okapia_firmware.h"
#include "rom_chime.h"

#include <circle/sound/soundbasedevice.h>

#include "sysdeps.h"
#include "prefs.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FROM "okapia-sound"

static const unsigned RATE = 44100;
static const unsigned FRAME_BYTES = 4;          // 16-bit stereo

static SDL_AudioStream  *s_pStream;
static CSoundBaseDevice  s_Device;
static unsigned          s_nQueueFrames = RATE / 10;

// Diagnostic (OKAPIA_SND_STARVE): every request of the device the stream could not
// fully serve while a sound was playing, which is a hole the listener hears.
static volatile Uint64 s_nLastPutNs, s_nFirstPutNs;
static volatile unsigned s_nStarves;
// A short request followed by more sound within 150 ms is a hole inside a sound; one that is not is a sound's end.
static volatile Uint64 s_nPendingStarveNs; static volatile unsigned s_nHoles;
static void SDLCALL StarveProbe (void *pUser, SDL_AudioStream *pStream, int nAdditional, int nTotal)
{
    (void) pUser; (void) pStream;
    static Uint64 s_nLastCbNs;
    const Uint64 nNow = SDL_GetTicksNS ();
    const Uint64 nGapCb = s_nLastCbNs ? nNow - s_nLastCbNs : 0;
    s_nLastCbNs = nNow;
    if (nAdditional > 0 && s_nLastPutNs != 0 && nNow - s_nLastPutNs < 60000000ull)
    {
        s_nStarves++;
        if (s_nPendingStarveNs == 0) s_nPendingStarveNs = nNow;
        fprintf (stderr, "STARVE %u at %.3f s: short %d of %d bytes, %.1f ms since the last put, "
                 "%.1f ms into the sound, %.1f ms since the last request\n",
                 s_nStarves, nNow / 1e9, nAdditional, nTotal, (nNow - s_nLastPutNs) / 1e6,
                 (nNow - s_nFirstPutNs) / 1e6, nGapCb / 1e6);
    }
}

// The stream, once for the life of the process, as the board's device is.
static bool OpenStream (void)
{
    if (s_pStream != 0)
    {
        return true;
    }
    if (!SDL_WasInit (SDL_INIT_AUDIO) && !SDL_InitSubSystem (SDL_INIT_AUDIO))
    {
        HostLog (FROM, HostLogWarning, "No audio: %s", SDL_GetError ());
        return false;
    }
    const SDL_AudioSpec Spec = { SDL_AUDIO_S16, 2, (int) RATE };
    s_pStream = SDL_OpenAudioDeviceStream (SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &Spec, 0, 0);
    if (s_pStream == 0)
    {
        HostLog (FROM, HostLogWarning, "No audio output: %s", SDL_GetError ());
        return false;
    }
    if (getenv ("OKAPIA_SND_STARVE"))
        SDL_SetAudioStreamGetCallback (s_pStream, StarveProbe, 0);
    if (getenv ("OKAPIA_SND_MUTE"))
        SDL_SetAudioStreamGain (s_pStream, 0.0f);
    SDL_ResumeAudioStreamDevice (s_pStream);
    HostLog (FROM, HostLogNotice, "Sound: the host's default output (%s), %u Hz",
             SDL_GetCurrentAudioDriver (), RATE);
    return true;
}

CSoundBaseDevice *BoardSoundClaim (const char *pWhere, unsigned nQueueMsecs)
{
    (void) pWhere;
    if (!OpenStream ())
    {
        return 0;
    }
    s_nQueueFrames = RATE * nQueueMsecs / 1000;
    return &s_Device;
}

int CSoundBaseDevice::Write (const void *pBuffer, size_t nCount)
{
    if (s_pStream == 0 || !SDL_PutAudioStreamData (s_pStream, pBuffer, (int) nCount))
    {
        return -1;
    }
    {   // Diagnostic (OKAPIA_SND_STARVE)
        const Uint64 nNow = SDL_GetTicksNS ();
        if (s_nLastPutNs == 0 || nNow - s_nLastPutNs > 200000000ull)
        {
            s_nFirstPutNs = nNow;
            if (getenv ("OKAPIA_SND_STARVE"))
                fprintf (stderr, "SOUND START at %.3f s, %d bytes queued\n", nNow / 1e9,
                         SDL_GetAudioStreamQueued (s_pStream));
        }
        if (s_nPendingStarveNs != 0)
        {
            if (nNow - s_nPendingStarveNs < 150000000ull)
            {
                s_nHoles++;
                fprintf (stderr, "HOLE %u at %.3f s: sound resumed %.1f ms after the device went short\n", s_nHoles, nNow / 1e9, (nNow - s_nPendingStarveNs) / 1e6);
            }
            s_nPendingStarveNs = 0;
        }
        s_nLastPutNs = nNow;
    }
    return (int) nCount;
}

unsigned CSoundBaseDevice::GetQueueSizeFrames (void)
{
    return s_nQueueFrames;
}

// The frames still waiting to be played, *not* the room left: that is what
// Circle's method answers (soundbasedevice.h:157), and audio_okapia.cpp takes
// the room as GetQueueSizeFrames() minus this. Answering the room, as this did
// at first, turned the pump's feedback upside down: an empty queue read as full
// and was left to run dry, a full one was fed again — sound in bursts with holes
// between, like an echo.
unsigned CSoundBaseDevice::GetQueueFramesAvail (void)
{
    const int nQueued = s_pStream != 0 ? SDL_GetAudioStreamQueued (s_pStream) : 0;
    const unsigned nFrames = nQueued > 0 ? (unsigned) nQueued / FRAME_BYTES : 0;
    return nFrames > s_nQueueFrames ? s_nQueueFrames : nFrames;
}

bool CSoundBaseDevice::IsActive (void)
{
    return s_pStream != 0;
}

/*
 *  The chime
 */
// From the 256 KB of the SE and the Macintosh II, the smallest that chime.
static const unsigned ROM_MIN = 256 * 1024, ROM_MAX = 4 * 1024 * 1024;

// The ROM the startup volume asks for: romppc when it starts on the PowerPC
// engine, as the boot menu decides it, rom otherwise (board_sound_circle.cpp,
// ChimeRomPath).
static const char *ChimeRomPath (bool bPowerPCRunning)
{
    // The 68k ROM its System takes: the SE's or the Mac II's before 7.0, when
    // the card has them (FirmwareRom68kFor)
    static char s_ROM68k[64];
    const bool bPowerPC = FirmwareStartupEngine (bPowerPCRunning ? FirmwareEnginePowerPC : FirmwareEngine68k,
                                                 s_ROM68k, sizeof s_ROM68k)
                        == FirmwareEnginePowerPC;
    const char *pROM = bPowerPC ? PrefsFindString ("romppc") : 0;
    if (pROM != 0 && *pROM != '\0')
    {
        return pROM;
    }
    return s_ROM68k[0] != '\0' ? s_ROM68k : PrefsFindString ("rom");
}

static bool ChimeQueue (const char *pROM)
{
    if (pROM == 0 || *pROM == '\0')
    {
        return false;
    }
    FILE *pFile = fopen (CardPath (pROM), "rb");
    if (pFile == 0)
    {
        return false;
    }
    u8 *pRom = (u8 *) malloc (ROM_MAX);
    const size_t nSize = pRom != 0 ? fread (pRom, 1, ROM_MAX, pFile) : 0;
    fclose (pFile);

    bool bQueued = false;
    TRomChime Chime;
    if (nSize >= ROM_MIN && nSize <= ROM_MAX
        && RomChimeFind (pRom, (u32) nSize, &Chime) == RomChimeFound)
    {
        static const unsigned MAX_FRAMES = RATE * 6;
        s16 *pFrames = (s16 *) malloc (MAX_FRAMES * FRAME_BYTES);
        const unsigned nFrames = pFrames != 0
            ? RomChimeRender (pRom, (u32) nSize, &Chime, pFrames, MAX_FRAMES) : 0;
        if (nFrames != 0 && SDL_PutAudioStreamData (s_pStream, pFrames, (int) (nFrames * FRAME_BYTES)))
        {
            HostLog (FROM, HostLogNotice, "Chime: from %s, %u ms", pROM, nFrames * 1000 / RATE);
            bQueued = true;
        }
        free (pFrames);
    }
    free (pRom);
    return bQueued;
}

// The welcome page's Listen (okapia_host.h).
bool HostChimeKnown (const char *pCardPath)
{
    FILE *pFile = pCardPath != 0 ? fopen (CardPath (pCardPath), "rb") : 0;
    if (pFile == 0)
    {
        return false;
    }
    u8 *pRom = (u8 *) malloc (ROM_MAX);
    const size_t nSize = pRom != 0 ? fread (pRom, 1, ROM_MAX, pFile) : 0;
    fclose (pFile);
    TRomChime Chime;
    const bool bKnown = nSize >= ROM_MIN && nSize <= ROM_MAX
                        && RomChimeFind (pRom, (u32) nSize, &Chime) == RomChimeFound;
    free (pRom);
    return bKnown;
}

bool HostChimeListen (const char *pCardPath)
{
    if (!OpenStream ())
    {
        return false;
    }
    SDL_ClearAudioStream (s_pStream);
    return ChimeQueue (pCardPath);
}

void BoardChimePlay (bool bPowerPC)
{
    const char *pWhere = PrefsFindString ("soundoutput");
    if (PrefsFindBool ("nosound") || (pWhere != 0 && strcmp (pWhere, "off") == 0)
        || (pWhere != 0 && strcmp (pWhere, "discard") == 0))
    {
        return;                         // a Macintosh set silent chimes silently
    }
    if (!OpenStream ())
    {
        return;
    }
    const char *pWanted = ChimeRomPath (bPowerPC);
    if (!ChimeQueue (pWanted)
        && !ChimeQueue (PrefsFindString ("romppc"))
        && !ChimeQueue (PrefsFindString ("rom")))
    {
        HostLog (FROM, HostLogNotice, "Chime: no ROM on the card keeps one this reader knows");
    }
}

// Before the Macintosh feeds the same stream: the chime is let finish, up to a
// few seconds, as on the board.
void BoardChimeFinish (void)
{
    for (unsigned i = 0; i < 300 && s_pStream != 0 && SDL_GetAudioStreamQueued (s_pStream) > 0; i++)
    {
        SDL_Delay (10);
    }
}

void BoardChimeStop (void)
{
    if (s_pStream != 0)
    {
        SDL_ClearAudioStream (s_pStream);
    }
}
