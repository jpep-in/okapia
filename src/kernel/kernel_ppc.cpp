//
// kernel_ppc.cpp — Okapia: bring up the board, then hand it to a PowerMacintosh.
//
// The SheepShaver kernel, and deliberately smaller than the other one. What the
// card is owed before any Macintosh opens it — the inventory, the clock floor,
// the repair and the name of the startup volume — it does exactly as kernel.cpp
// does, through card_okapia.cpp: a card is not less at risk for starting the
// other engine. No shared folder preparation and no restart loop yet.
//
// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
//
#include "kernel_ppc.h"
#include "okapia_input.h"
#include "okapia_circle.h"
#include "okapia_firmware.h"
#include "card_okapia.h"

#include <stdio.h>
#include <stdlib.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "thunks.h"

#define FROM "okapia-ppc"

// src/common/sheepshaver/main_okapia.cpp
extern bool MacMemoryAllocate (uint32 nRAMSize);
extern bool MacROMLoad (const char *pFileName);

// kpx_cpu/sheepshaver_glue.cpp — the PowerPC emulator itself. There is no
// Start680x0() on this engine: the Macintosh is entered by jumping into the
// ROM's nanokernel at a fixed offset, which is what main_unix.cpp:1387 does.
extern void init_emul_ppc (void);
extern void emul_ppc (uint32 nStart);
extern void exit_emul_ppc (void);

// src/common/tick_okapia.cpp
extern void TickInit (void);
extern void TickStart (void);
extern void TickStop (void);

// src/common/input_okapia.cpp
extern void InputInit (void);

// A PowerMacintosh wants more than a Quadra before it will start at all.
static const uint32 MIN_MAC_RAM = 16 * 1024 * 1024;

CKernelPPC::CKernelPPC (void)
{
}

CKernelPPC::~CKernelPPC (void)
{
}

// kpx's flight recorder (patches/macemu/0022): the last 32,768 instructions,
// every register at level 2. Hosted only, when OKAPIA_PPC_FLIGHT is set: the
// ring goes to ppc-flight.log in the folder this run uses, at the first
// illegal instruction (kpx dumps it then itself), at Shut Down and when the
// engine stops. The level is the build's, PPC_FLIGHT_RECORDER through PPCEXTRA
// on the desktop; the kernel's default build records nothing.
#ifdef OKAPIA_HOSTED
extern const char *DesktopRoot (void);     // src/hosts/desktop
#endif
extern bool ppc_jit_running (void);       // patches/macemu/0027
extern bool ppc_flight_start (const char *pDumpPath);
extern bool ppc_flight_dump (void);

static void FlightStart (void)
{
#ifdef OKAPIA_HOSTED
    if (getenv ("OKAPIA_PPC_FLIGHT") == 0)
    {
        return;
    }
    static char s_Path[1024];
    snprintf (s_Path, sizeof s_Path, "%s/ppc-flight.log", DesktopRoot ());
    if (ppc_flight_start (s_Path))
    {
        CLogger::Get ()->Write (FROM, LogNotice, "Flight recorder on, dumps to %s", s_Path);
    }
    else
    {
        CLogger::Get ()->Write (FROM, LogWarning, "OKAPIA_PPC_FLIGHT: this build has no flight recorder");
    }
#endif
}

bool CKernelPPC::Initialize (void)
{
    if (!OkapiaBoard ().Start (FROM))
    {
        return false;
    }
    OkapiaBoard ().StartConsole ();

    if (!OkapiaBoard ().StartCard ())
    {
        CLogger::Get ()->Write (FROM, LogError, "No SD card, or it will not mount");
        return false;
    }

    // The preferences say how much Mac RAM to allocate, so they come first —
    // the one thing allowed before the block.
    int argc = 0;
    char **argv = 0;
    PrefsInit (0, argc, argv);
    // SheepShaver's own "jit" turns kpx's translator on; on this card it says
    // what the 68k engine does, and "jitppc" speaks for this one
    PrefsReplaceBool ("jit", PrefsFindBool ("jitppc"));

    uint32 nRAMSize = (uint32) PrefsFindInt32 ("ramsize");
    if (nRAMSize < MIN_MAC_RAM)
    {
        CLogger::Get ()->Write (FROM, LogError, "ramsize %u is below the %u MB floor",
                                (unsigned) nRAMSize,
                                (unsigned) (MIN_MAC_RAM / (1024 * 1024)));
        return false;
    }

    // Before any driver allocates: Circle serves large blocks by walking
    // forward through free space.
    if (!MacMemoryAllocate (nRAMSize))
    {
        return false;
    }

    if (!OkapiaBoard ().StartUSB ())
    {
        CLogger::Get ()->Write (FROM, LogWarning, "No USB: keyboard and mouse unavailable");
    }
    FwInputWatch ();

    return true;
}

TOkapiaExit CKernelPPC::Run (bool bSwitched)
{
    // The firmware has its say first, exactly as on the other engine: the card
    // is mounted, the preferences are read and USB is up. It is also what reads
    // the card's answer to "which emulator", and this image carries one — so a
    // startup volume asking for the other one is handed over to it.
    // Skipped on the pass that follows a hand-over: see CKernel::Run.
    FirmwareSetLogFlush (BoardLogFlush);
    const TFirmwareResult Result = bSwitched ? FirmwareBoot
                                             : FirmwareRun (FirmwareEnginePowerPC);
    // The Journal page may have changed it.
    BoardSerialLog (SerialLogWanted ());
    switch (Result)
    {
    case FirmwareHalt:
        CLogger::Get ()->Write (FROM, LogNotice, "Powered off from the firmware");
        return OkapiaHalt;

    case FirmwareReboot:
        return OkapiaReboot;

    case FirmwareBoot:
    default:
        break;
    }

    if (FirmwareWantedEngine () != FirmwareEnginePowerPC)
    {
        return OkapiaSwitchTo68k;
    }

    // Before the ROM and before InitAll, in that order, because ThunksInit()
    // inside InitAll allocates out of this area — and with base left at zero it
    // allocates out of Low Memory instead, silently. Upstream does it at
    // main_unix.cpp:1142, three lines before loading the ROM.
    if (!SheepMem::Init ())
    {
        CLogger::Get ()->Write (FROM, LogError, "SheepMem would not initialise");
        return OkapiaHalt;
    }

    // This engine's own ROM, falling back to the other's keyword: a card holds
    // both Macintoshes now, and they do not take the same ROM — SheepShaver
    // runs a real PowerMac one where Basilisk replaces the Toolbox.
    const char *pROM = PrefsFindString ("romppc");
    if (pROM == 0 || pROM[0] == '\0')
    {
        pROM = PrefsFindString ("rom");
    }
    if (pROM == 0 || !MacROMLoad (pROM))
    {
        return OkapiaHalt;
    }

    // What kernel.cpp does before its own InitAll, in the same order and by the
    // same code: the inventory, the clock raised from it before anything can
    // stamp a date, then the repair — which also names the volume this session
    // is about, and run-test.sh judges the volume that line names.
    CardInventory ();
    CardRefineClock ();
    if (!CardPrepareVolumes ())
    {
        return OkapiaHalt;
    }
    if (CardRepairOnly ())
    {
        return OkapiaHalt;
    }

    // The processor the Macintosh is told it has, before InitAll: PatchROM,
    // the nanokernel's data, Gestalt and the Name Registry all read PVR. The
    // decoder does not, so a 750 still executes vector forms if code asks.
    const int nCpuPpc = (int) PrefsFindInt32 ("cpuppc");
    if (nCpuPpc == 750)
    {
        PVR = 0x00080000;           // upstream's 750 (BeOS/main_beos.cpp)
    }
    else
    {
        if (nCpuPpc != 7400)
        {
            CLogger::Get ()->Write (FROM, LogWarning, "cpuppc %d is neither 750 nor 7400: a 7400", nCpuPpc);
        }
        PVR = 0x000c0000;
    }
    CLogger::Get ()->Write (FROM, LogNotice, "Processor: PowerPC %s (PVR %08X)",
                            nCpuPpc == 750 ? "750" : "7400", (unsigned) PVR);

    CLogger::Get ()->Write (FROM, LogNotice, "Initialising the emulator");
    if (!InitAll (0))
    {
        CLogger::Get ()->Write (FROM, LogError, "InitAll failed");
        return OkapiaHalt;
    }

    CLogger::Get ()->Write (FROM, LogNotice,
                            "Mac RAM at %p (guest 0x%08X), ROM at %p (guest 0x%08X)",
                            RAMBaseHost, (unsigned) RAMBase,
                            ROMBaseHost, (unsigned) ROMBase);
    // Whether the first idle will be logged (platform_bits_okapia.cpp): the
    // boot signal the test scripts wait for
    extern void IdlePatchReport (void);
    IdlePatchReport ();

    InputInit ();
    TickInit ();
    TickStart ();

    CLogger::Get ()->Write (FROM, LogNotice, "Entering PowerPC execution");
    BoardLogFlush ();       // everything up to here, before anything can crash
#ifdef JIT_PPC_ENV
    extern void JitPpcPrepare (void);       // jit_ppc_circle.cpp
    JitPpcPrepare ();       // the translator reads its switches at its start
#endif
    init_emul_ppc ();
    if (PrefsFindBool ("jitppc"))
    {
        if (ppc_jit_running ())
        {
            CLogger::Get ()->Write (FROM, LogNotice, "PowerPC translator running");
#ifdef JIT_PPC_SELFTEST
            extern void JitPpcSelfTest (void);      // jit_ppc_circle.cpp
            JitPpcSelfTest ();      // before the Macintosh's first instruction
#endif
        }
        else
        {
            CLogger::Get ()->Write (FROM, LogWarning, "jitppc: no PowerPC translator in this build, or no memory for it");
        }
    }
    FlightStart ();
    emul_ppc (ROMBase + 0x310000);  // does not return until the Macintosh stops
    TickStop ();
    ppc_flight_dump ();     // before the CPU goes; false and nothing when not recording
    exit_emul_ppc ();

    CLogger::Get ()->Write (FROM, LogNotice, "PowerPC execution ended");
    ExitAll ();

    // Back to the firmware, by way of the board rather than by going round.
    // Reaching here is not a shut down — that goes through QuitEmulator(),
    // which closes the drivers and halts without ever returning — so it is a
    // restart or a stop nobody named, and both want the menu.
    //
    // The other engine loops instead: Basilisk's reset opcode unwinds the
    // interpreter and InitAll() can be paired with ExitAll(). This one cannot
    // yet — SheepShaver has no restart path upstream, it exits the process — so
    // a second InitAll() over a torn-down nanokernel is untested and would fail
    // in a way nobody could read. A reset costs a second and brings the window
    // back, which is what a person restarting wants; halting left them with no
    // way to change System at all.
    return OkapiaReboot;
}
