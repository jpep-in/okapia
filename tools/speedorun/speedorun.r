/* speedorun.r - speedorun's memory partition: a background-only helper.
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "Processes.r"

resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground,
	multiFinderAware, onlyBackground, dontGetFrontClicks, ignoreChildDiedEvents,
	is32BitCompatible, notHighLevelEventAware, onlyLocalHLEvents, notStationeryAware,
	reserved, reserved, reserved, reserved,
	256 * 1024, 128 * 1024
};
