/*
 * hal_circle.h — the board, as a desktop plays it.
 *
 * Shadows src/hosts/circle/hal_circle.h (this directory comes first on the include
 * path): the same names, kept to what the shared platform files and kernel.cpp
 * call, with plain types. Defined in board_desktop.cpp. Nothing here is a
 * claim on hardware: the host owns its devices.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
// The real header's guard as well, so that a file of src/hosts/circle that includes
// it by its quoted name (found beside it first) gets this one instead: the
// desktop's okapia_circle.h, force-included, includes this first.
#ifndef _hal_circle_h
#define _hal_circle_h
#define OKAPIA_HAL_CIRCLE_H

#include "okapia_circle.h"
#include <circle/devicenameservice.h>

class COkapiaBoard
{
public:
    bool Start (const char *pName);
    void StartConsole (void);
    bool StartCard (void);
    bool StartUSB (void);
    void SerialLog (bool) {}
};

COkapiaBoard &OkapiaBoard (void);

typedef void TBoardTickHandler (void);
bool BoardFineTick (unsigned nPeriodUsec, TBoardTickHandler *pHandler);
// Fast start (guest_clock.cpp): the tick's period is divided by this while guest time runs faster
void BoardTickSpeed (unsigned nSpeed);
void BoardWatchClock (bool bReport);
void BoardLogFlush (void);
// The board's second processor, for work that need not stop the Macintosh:
// the compositor (video_shared_okapia.cpp). A Pi's core 1 here, a thread on a
// desktop (board_desktop.cpp); the same three calls on both.
//
// BoardWorkerStart: once per power-on, after the board is up; false when there
// is no second processor, and the caller then does the work itself.
// BoardWorkerPost: hands one job over and returns at once; false while the last
// one is still running (or there is no worker), and the job is not taken.
// BoardWorkerWait: returns when no job is running. Before anything the job
// reads is changed or freed, and before the engine stops.
// The job runs with nothing else of the board's: no log, no allocation, no
// device but memory.
typedef void TBoardWorkerJob (void *pParam);
bool BoardWorkerStart (void);
bool BoardWorkerPost (TBoardWorkerJob *pJob, void *pParam);
void BoardWorkerWait (void);

void BoardOutputShows (unsigned nX, unsigned nY, unsigned nWidth, unsigned nHeight,
                       unsigned nScale);
void BoardSerialLog (bool bOn);
void BoardSerialReplay (void);
class CSoundBaseDevice;
CSoundBaseDevice *BoardSoundClaim (const char *pWhere, unsigned nQueueMsecs);
// bPowerPC: the PowerPC engine is the one running (its restart), which a
// universal System with no engine remembered starts again on.
void BoardChimePlay (bool bPowerPC = false);
void BoardChimeFinish (void);
void BoardChimeStop (void);
void BoardPowerOff (void);

#endif
