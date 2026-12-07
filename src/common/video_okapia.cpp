/*
 * video_okapia.cpp — Basilisk's screen, on a Raspberry Pi.
 *
 * The Mac owns a frame buffer in RAM; Okapia owns one fixed frame buffer on the
 * HDMI output and composites between them. The two never have to match: the
 * emulated video card is virtual, so its modes are whatever we declare, and on
 * the Raspberry Pi 5 the output resolution cannot be chosen anyway (§7.2).
 *
 * What is left here is this engine's contract and nothing else: Basilisk hands
 * the platform a monitor_desc and asks it to describe modes. Everything between
 * that contract and the compositor — which modes fit, which converter a depth
 * needs, the palette, the refresh rate, the reporting — is in
 * video_shared_okapia.cpp, because SheepShaver asks the same questions and the
 * two copies had already drifted.
 *
 * Copyright (C) 1997-2008 Christian Bauer et al.
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"
#include "okapia_circle.h"
#include <string.h>

#include "video_shared_okapia.h"

#include "cpu_emulation.h"
#include "rom_patches.h"
#include "main.h"
#include "rom_patches.h"
#include "user_strings.h"
#include "video.h"
#include "video_defs.h"

#define FROM "okapia-video"

// The guest's frame buffer. Allocated from the heap, once for the life of the
// board and at the largest mode offered, so a mode change never allocates and a
// restart never takes a second one.
static uint8 *s_pMacPixels;     // the frame buffer of this start
static uint8 *s_pHeapPixels;    // the 32-bit one, on the heap for the life of the board

// A 24-bit start (main_okapia.cpp) puts the frame buffer in slot E's window,
// inside the 16 MB the Mac addresses, and offers only the modes that fit 1 MB.
static const uint32 MAC24_FRAME_BASE = 0x00E00000;
static const uint32 MAC24_FRAME_MAX  = 0x00100000;
static uint32 s_nMacBufferSize;

// video.h has DepthModeForPixelDepth but no inverse; this is the one we need.
static inline unsigned DepthBits (video_depth depth)
{
    switch (depth)
    {
    case VDEPTH_1BIT:  return 1;
    case VDEPTH_2BIT:  return 2;
    case VDEPTH_4BIT:  return 4;
    case VDEPTH_8BIT:  return 8;
    case VDEPTH_16BIT: return 16;
    case VDEPTH_32BIT: return 32;
    default:           return 8;
    }
}

static inline video_depth DepthOf (unsigned nBits)
{
    switch (nBits)
    {
    case 1:  return VDEPTH_1BIT;
    case 2:  return VDEPTH_2BIT;
    case 4:  return VDEPTH_4BIT;
    case 16: return VDEPTH_16BIT;
    case 32: return VDEPTH_32BIT;
    default: return VDEPTH_8BIT;
    }
}

class Circle_monitor_desc : public monitor_desc
{
public:
    Circle_monitor_desc (const vector<video_mode> &modes, video_depth default_depth,
                         uint32 default_id)
    :   monitor_desc (modes, default_depth, default_id)
    {
    }

    void switch_to_current_mode (void);
    void set_palette (uint8 *pal, int num);
    void set_gamma (uint8 *gamma, int num);
};

static Circle_monitor_desc *s_pMonitor;

/*
 *  Mode list
 *
 *  The sizes are both engines' (video_sizes_okapia.cpp); what is this engine's
 *  is the resolution_id each goes by. Basilisk's driver numbers them from 0x80
 *  and walks to 0xff (video.cpp:862), so they follow in list order. Which
 *  modes survive is shared too: VideoScreenEnumerate applies the same rules.
 */

static const u32 STANDARD_IDS[VIDEO_SCREEN_STANDARD] =
{
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C,
};
// 0x8F was free before the custom slots: the third extra, half the display;
// two thirds of it after them (0x90 to 0x95), so theirs do not move.
static const u32 EXTRA_IDS[VIDEO_SCREEN_EXTRA] = { 0x8D, 0x8E, 0x8F, 0x96 };

// The largest guest frame offered, and therefore the size of the buffer and of
// the shadow, both taken once. 16 MB holds 2560x1440 in millions of colours; a
// 4K display gets its own size in thousands. See VideoScreenEnumerate.
static const u32 FIRST_CUSTOM_ID = 0x90;

static void AddMode (void *pContext, const TVideoScreenSize *pSize,
                     unsigned nBits, unsigned nBytesPerRow)
{
    vector<video_mode> *pModes = (vector<video_mode> *) pContext;

    video_mode mode;
    mode.x             = pSize->nWidth;
    mode.y             = pSize->nHeight;
    mode.resolution_id = pSize->nId;
    mode.depth         = DepthOf (nBits);
    mode.bytes_per_row = nBytesPerRow;
    mode.user_data     = 0;
    pModes->push_back (mode);
}

/*
 *  What the core asks of a monitor
 */

void Circle_monitor_desc::switch_to_current_mode (void)
{
    const video_mode &mode = get_current_mode ();

    memset (s_pMacPixels, 0, (size_t) mode.bytes_per_row * mode.y);
    set_mac_frame_base (Host2MacAddr (s_pMacPixels));

    if (!VideoScreenApply (s_pMacPixels, mode.x, mode.y,
                           mode.bytes_per_row, DepthBits (mode.depth)))
    {
        ErrorAlert (GetString (STR_OPEN_WINDOW_ERR));
    }
}

void Circle_monitor_desc::set_palette (uint8 *pal, int num)
{
    if (IsDirectMode (get_current_mode ()))
    {
        return;                 // no palette in 16- or 32-bit modes
    }

    // The core hands it over already gamma-corrected and, when the Mac asks for
    // greyscale, already reduced to greys — as red-green-blue triplets, which
    // is exactly what the shared layer wants.
    VideoScreenPalette (pal, (unsigned) num);
}

void Circle_monitor_desc::set_gamma (uint8 *gamma, int num)
{
    // The core applies gamma to the palette before calling set_palette, so
    // indexed modes are already handled. Direct modes would need a per-pixel
    // table, and it would have to invalidate the screen as well: it changes what
    // is shown without changing a single guest byte.
}

/*
 *  Entry points the core calls
 */

bool VideoInit (bool classic)
{
    // The output first: which modes fit is a question about its geometry.
    if (!VideoScreenOpen ())
    {
        return false;
    }
    VideoScreenReadPrefs ();

    TVideoScreenSize Sizes[VIDEO_SCREEN_SIZES_MAX];
    unsigned nWantW, nWantH;
    const unsigned nSizes = VideoScreenSizes (STANDARD_IDS, EXTRA_IDS, FIRST_CUSTOM_ID, Sizes,
                                              &nWantW, &nWantH);

    vector<video_mode> modes;
    if (classic)
    {
        // A compact's own screen, the only one its ROM knows: 512x342 in one bit
        video_mode Mode;
        Mode.x = 512;
        Mode.y = 342;
        Mode.resolution_id = 0x80;
        Mode.depth = VDEPTH_1BIT;
        Mode.bytes_per_row = 64;
        Mode.user_data = 0;
        modes.push_back (Mode);
    }
    // The Mac II's slot E window ends with the declaration ROM (rom_patches.cpp, patch_rom_II):
    // its last 64 KB are left to it.
    const uint32 nFrameMax = !TwentyFourBitAddressing        ? VIDEO_SCREEN_BUFFER
                           : ROMVersion == ROM_VERSION_II    ? MAC24_FRAME_MAX - 0x10000
                                                             : MAC24_FRAME_MAX;
    if (!classic)
    {
        VideoScreenEnumerate (Sizes, nSizes, nFrameMax, AddMode, &modes);
    }
    if (modes.empty ())
    {
        CLogger::Get ()->Write (FROM, LogError, "No Mac mode fits this output");
        return false;
    }

    // Reserve for modes which can fit this output, including ones enabled on
    // a later Mac restart. Both allocations live for the lifetime of Okapia.
    s_nMacBufferSize = VideoScreenBufferBytes ({VideoScreenOutputWidth (),
                                               VideoScreenOutputHeight ()});
    if (!VideoScreenShadow (s_nMacBufferSize))
    {
        return false;
    }

    // Once for the life of the board, like the shadow: a restart from Mac OS
    // comes back through here, in either addressing mode.
    if (classic)
    {
        // Where the SE ROM puts the screen: MemTop - $5900 (ScrnBase)
        s_pMacPixels = RAMBaseHost + RAMSize - 0x5900;
    }
    else if (TwentyFourBitAddressing)
    {
        s_pMacPixels = RAMBaseHost + MAC24_FRAME_BASE;
    }
    else
    {
        if (s_pHeapPixels == 0)
        {
            s_pHeapPixels = (uint8 *) CMemorySystem::HeapAllocate (s_nMacBufferSize, HEAP_ANY);
        }
        s_pMacPixels = s_pHeapPixels;
        if (s_pMacPixels == 0)
        {
            CLogger::Get ()->Write (FROM, LogError, "Cannot allocate the Mac frame buffer");
            return false;
        }
    }

    // The size the preferences ask for at the depth they ask for — thousands
    // unless they say otherwise — or the next depth down that the size fits
    // at; then 640x480 the same way, the size every Macintosh of this era
    // starts in. Opened in 256 colours, Mac OS 8 and 9 stayed there until the
    // Monitors control panel was visited, and a PRAM that says nothing (a new
    // card, or one whose saved display mode was forgotten) said nothing every time.
    // Not below the 32-bit clean ROMs: 32-Bit QuickDraw is in those and in
    // System 7, and a Mac II ROM under System 6 has neither, so a direct
    // depth there is a screen nobody can draw.
    const unsigned nWantBits = ROMVersion == ROM_VERSION_32 ? VideoScreenStartBits () : 8;
    const video_mode *pDefault = nullptr;
    bool bRequested = false;
    for (unsigned nPass = 0; nPass < 2 && pDefault == nullptr; nPass++)
    {
        const unsigned w = nPass == 0 ? nWantW : 640;
        const unsigned h = nPass == 0 ? nWantH : 480;
        for (unsigned nBits = nWantBits; nBits >= 8 && pDefault == nullptr; nBits /= 2)
        {
            for (const video_mode &Mode : modes)
            {
                if (Mode.x == w && Mode.y == h && DepthBits (Mode.depth) == nBits)
                {
                    pDefault = &Mode;
                    bRequested = nPass == 0;
                    break;
                }
            }
        }
    }
    if (pDefault == nullptr)
        pDefault = &modes.front ();
    if (!bRequested && !classic)
    {
        CLogger::Get ()->Write (FROM, LogWarning,
                                "screen asks for %ux%u, which this display cannot "
                                "offer; using a fallback mode", nWantW, nWantH);
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Starting in %ux%u, %u bits (%u asked for)",
                            pDefault->x, pDefault->y, DepthBits (pDefault->depth), nWantBits);

    s_pMonitor = new Circle_monitor_desc (modes, pDefault->depth, pDefault->resolution_id);
    VideoMonitors.push_back (s_pMonitor);
    s_pMonitor->switch_to_current_mode ();
    if (classic)
    {
        // No video driver sets a palette on a compact: bit 0 white, bit 1 black
        static const uint8 Mono[6] = { 0xff, 0xff, 0xff, 0x00, 0x00, 0x00 };
        VideoScreenPalette (Mono, 2);
    }
    return true;
}

void VideoExit (void)
{
    // VideoInit() added a monitor to the list and upstream never takes one out
    // again — it exits the process next and has no reason to. Okapia goes round
    // instead, and a second entry is a second screen: InitAll() reads
    // VideoMonitors[0] (main.cpp:180) and the Mac's video driver opens the
    // monitor from the previous life, so the picture is drawn into a buffer
    // nothing composites. That is exactly what a restart looked like — a grey
    // field under System 7.1, a wallpaper landing half off the screen under 7.6.
    for (unsigned i = 0; i < VideoMonitors.size (); i++)
    {
        if (VideoMonitors[i] == s_pMonitor)
        {
            VideoMonitors.erase (VideoMonitors.begin () + i);
            break;
        }
    }
    delete s_pMonitor;
    s_pMonitor = 0;

    // The frame buffers stay: see VideoInit().
    VideoScreenClose ();
}

/*
 *  Called at the Mac's vertical blank. This is where a frame reaches the screen.
 */

void VideoInterrupt (void)
{
    if (s_pMonitor != 0)
    {
        VideoScreenVBL ();
    }
}

void VideoQuitFullScreen (void)
{
    // Okapia is always full screen; nothing to leave.
}
