/* speedorun.c - runs Speedometer 4 unattended, on any emulator.
 *
 * Put in System Folder:Startup Items beside "Speedometer 4.02" at the root of
 * the startup volume, it launches Speedometer, answers its screens with the
 * keys a person would press, waits for Run All Tests to end, saves the text
 * report as "Speedometer Report" at the root of the volume, copies it and its
 * own log to every other volume (the host's shared folder) and shuts the
 * Macintosh down. The emulator needs no hook of its own: Okapia,
 * Blue, Basilisk II and SheepShaver run it alike (tools/speedorun/bench.sh).
 *
 * Every step waits for Speedometer rather than for a fixed time, so that a slow
 * host and a fast one run the same sequence. A background process gets the
 * processor back only when the foreground one calls WaitNextEvent: a call of
 * ours that comes back later than its sleep plus SLACK_TICKS means Speedometer
 * kept the processor ("busy"). Before each key Speedometer must be the front
 * process (a key posted earlier goes to the Finder) and must have left us the
 * processor for IDLE_TICKS in a row. Run All Tests is over when, after the
 * first busy stretch, DONE_TICKS pass without one: the tests yield between
 * one another only briefly, and the closing animation of the rating is busy
 * too (measured on 7.5.5, PROBE below).
 *
 * Its log, "speedorun.log" at the root of the volume, says when each step was
 * taken (ticks since start). Built by scripts/build-speedorun.sh; -DPROBE
 * launches Speedometer and only logs the busy stretches, for a person or the
 * host to type meanwhile; -DNO_SHUTDOWN leaves the Macintosh running.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <Multiverse.h>
#include <Events.h>
#include <Files.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Processes.h>
#include <TextUtils.h>
#include <string.h>

/* Not in Retro68's Multiverse.h */
#ifndef launchNoFileFlags
#define launchNoFileFlags 0x0800
#endif
#define kRootDir 2L
#if defined(__m68k__)
/* GetFrontProcess and SameProcess through _OSDispatch (A88F), written out:
   Retro68's Multiverse.h has no GetFrontProcess, whose glue in Apple's
   Processes.h is FIVEWORDINLINE(0x70FF, 0x2F00, 0x3F3C, 0x0039, 0xA88F): a
   long -1 after the pointer (without it the trap answers procNotFound).
   Pascal convention: room for the result, the parameters left to right, the
   selector. Pointers in address registers: an operand relative to the stack
   pointer would move with it. */
static OSErr frontProcess(ProcessSerialNumber *psn)
{
	OSErr err;
	__asm__ volatile(
		"subq.l #2,%%sp\n\t"
		"move.l %1,-(%%sp)\n\t"
		"moveq #-1,%%d0\n\t"
		"move.l %%d0,-(%%sp)\n\t"
		"move.w #0x39,-(%%sp)\n\t"
		".short 0xA88F\n\t"
		"move.w (%%sp)+,%0"
		: "=d"(err) : "a"(psn) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
	return err;
}

static OSErr sameProcess(ProcessSerialNumber *a, ProcessSerialNumber *b, Boolean *same)
{
	OSErr err;
	__asm__ volatile(
		"subq.l #2,%%sp\n\t"
		"move.l %1,-(%%sp)\n\t"
		"move.l %2,-(%%sp)\n\t"
		"move.l %3,-(%%sp)\n\t"
		"move.w #0x3D,-(%%sp)\n\t"
		".short 0xA88F\n\t"
		"move.w (%%sp)+,%0"
		: "=d"(err) : "a"(a), "a"(b), "a"(same) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
	return err;
}
#else
pascal OSErr GetFrontProcess(ProcessSerialNumber *psn);
#define frontProcess GetFrontProcess
#define sameProcess SameProcess
#endif

/* Our WaitNextEvent calls ask for no event at all (mask 0): with everyEvent
   they took the keys we posted before Speedometer could see them. */
#define SLEEP_TICKS 6
#define SLACK_TICKS 12
#ifndef IDLE_TICKS
#define IDLE_TICKS (4 * 60)				/* between two keys */
#endif
#ifndef DONE_TICKS
#define DONE_TICKS (30 * 60)			/* quiet after the tests: they are over */
#endif
#ifndef ESCAPE_TICKS
#define ESCAPE_TICKS (45L * 60)			/* time for Speedometer to start up, at worst */
#endif
#ifndef RUN_TICKS
#define RUN_TICKS (8L * 60)			/* busy this long within RUN_WINDOW: the tests run */
#endif
#ifndef RUN_WINDOW
#define RUN_WINDOW (30L * 60)
#endif
#ifndef LIMIT_TICKS
#define LIMIT_TICKS (3L * 3600 * 60)	/* give up after three hours */
#endif

/* Virtual key codes of a US keyboard */
enum { kReturn = 0x24, kEscape = 0x35, kA = 0x00, kT = 0x11 };

static short g_vRef;
static long g_start;
static short g_log;

static void say(const char *s)
{
	char line[96];
	long n;
	long t = TickCount() - g_start;
	int i = 0, k;
	char digits[12];
	if (!g_log) return;
	k = 0;
	do { digits[k++] = '0' + t % 10; t /= 10; } while (t && k < 11);
	while (k) line[i++] = digits[--k];
	line[i++] = ' ';
	while (*s && i < 94) line[i++] = *s++;
	line[i++] = '\r';
	n = i;
	FSWrite(g_log, &n, line);
	FlushVol(NULL, g_vRef);
}

static void openLog(void)
{
	FSSpec spec;
	FSMakeFSSpec(g_vRef, kRootDir, (ConstStringPtr)"\pspeedorun.log", &spec);
	FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript);
	if (FSpOpenDF(&spec, fsRdWrPerm, &g_log) != noErr) g_log = 0;
	else SetEOF(g_log, 0);
}

#if defined(__m68k__)
/* Retro68's 68k glue has no PPostEvent: _PPostEvent (A12F) takes the event
   code in A0 and the message in D0, returns the error in D0 and the queue
   element in A0. (The other way round, the queue got events of type 0x351B,
   which nobody reads.) */
static OSErr postEvent(short code, long msg, EvQElPtr *q)
{
	register long a0 __asm__("a0") = code;
	register long d0 __asm__("d0") = msg;
	__asm__ volatile(".short 0xA12F" : "+d"(d0), "+a"(a0) : : "d1", "a1", "cc", "memory");
	*q = (EvQElPtr)a0;
	return (OSErr)d0;
}
#else
#define postEvent PPostEvent
#endif

/* A key down and up, as the keyboard would post them */
static void key(short code, char c, short modifiers)
{
	EvQElPtr q;
	long msg = ((long)code << 8) | (unsigned char)c;
	/* PPostEvent fills the modifiers from the keyboard and the button as
	   they are (btnState set: the button is up); ours are added to them */
	if (postEvent(keyDown, msg, &q) == noErr) q->evtQModifiers |= modifiers;
	if (postEvent(keyUp, msg, &q) == noErr) q->evtQModifiers |= modifiers;
}

static void type(const char *s)
{
	while (*s) { key(0, *s, 0); s++; }
}

/* Wait until the foreground has left us the processor for `ticks` in a row;
   with `afterBusy`, only once a busy stretch has been seen. Returns 0 at
   LIMIT_TICKS since start. */
static int waitQuiet(long ticks, int afterBusy)
{
	EventRecord e;
	long quiet = 0;
	int busy = !afterBusy;
	while (!busy || quiet < ticks) {
		long before = TickCount(), gap;
		WaitNextEvent(0, &e, SLEEP_TICKS, NULL);
		gap = TickCount() - before;
		if (gap <= SLEEP_TICKS + SLACK_TICKS) quiet += gap;
		else { quiet = 0; busy = 1; }
		if (TickCount() - g_start > LIMIT_TICKS) return 0;
	}
	return 1;
}

static void sayHex(const char *what, unsigned long a, unsigned long b)
{
	static const char hex[] = "0123456789ABCDEF";
	char line[64];
	int i = 0, k;
	while (*what && i < 30) line[i++] = *what++;
	line[i++] = ' ';
	for (k = 28; k >= 0; k -= 4) line[i++] = hex[(a >> k) & 15];
	line[i++] = '.';
	for (k = 28; k >= 0; k -= 4) line[i++] = hex[(b >> k) & 15];
	line[i] = 0;
	say(line);
}

/* Wait for the tests to run: Speedometer keeps the processor RUN_TICKS in all
   within `ticks`. Opening a dialog keeps it far less, but not nothing: 2 s
   on 8.1 under an interpreter, which a threshold of 2 s took for the tests.
   Returns 0 if not. */
static int waitRunning(long ticks)
{
	EventRecord e;
	long end = TickCount() + ticks, busy = 0;
	while (TickCount() < end) {
		long before = TickCount(), took;
		WaitNextEvent(0, &e, SLEEP_TICKS, NULL);
		took = TickCount() - before;
		if (took > SLEEP_TICKS + SLACK_TICKS) busy += took - SLEEP_TICKS;
		if (busy >= RUN_TICKS) return 1;
	}
	return 0;
}

/* Wait until the process is in front. Returns 0 after `ticks`. */
static int waitFront(ProcessSerialNumber *psn, long ticks)
{
	EventRecord e;
	long end = TickCount() + ticks;
	while (TickCount() < end) {
		ProcessSerialNumber f;
		Boolean same = false;
		if (frontProcess(&f) == noErr && sameProcess(&f, psn, &same) == noErr && same) return 1;
		WaitNextEvent(0, &e, SLEEP_TICKS, NULL);
	}
	{
		ProcessSerialNumber f;
		OSErr err = frontProcess(&f);
		sayHex("front", f.highLongOfPSN, f.lowLongOfPSN);
		sayHex("launched", psn->highLongOfPSN, psn->lowLongOfPSN);
		sayHex("err", (unsigned long)err, 0);
	}
	return 0;
}

#define waitIdle(ticks) waitQuiet((ticks), 0)

/* Copy a file at the root of the startup volume to the root of every other
   volume that takes it: the host's shared folder (extfs) is the one the
   bench script reads, on emulators whose disk images it cannot open. */
static void copyOut(ConstStringPtr name)
{
	static char buf[16384];
	FSSpec src;
	HParamBlockRec pb;
	short in, i, bootVol;
	long size;
	memset(&pb, 0, sizeof pb);
	pb.volumeParam.ioVRefNum = g_vRef;
	if (PBHGetVInfoSync(&pb) != noErr) return;
	bootVol = pb.volumeParam.ioVRefNum;
	if (FSMakeFSSpec(g_vRef, kRootDir, name, &src) != noErr || FSpOpenDF(&src, fsRdPerm, &in) != noErr) return;
	GetEOF(in, &size);
	if (size > (long)sizeof buf) size = sizeof buf;
	SetFPos(in, fsFromStart, 0);
	FSRead(in, &size, buf);
	FSClose(in);
	for (i = 1; ; i++) {
		FSSpec dst;
		short out;
		long n = size;
		memset(&pb, 0, sizeof pb);
		pb.volumeParam.ioVolIndex = i;
		if (PBHGetVInfoSync(&pb) != noErr) break;
		if (pb.volumeParam.ioVRefNum == bootVol) continue;
		FSMakeFSSpec(pb.volumeParam.ioVRefNum, kRootDir, name, &dst);
		FSpDelete(&dst);
		if (FSpCreate(&dst, 'ttxt', 'TEXT', smSystemScript) != noErr) continue;
		if (FSpOpenDF(&dst, fsRdWrPerm, &out) != noErr) continue;
		FSWrite(out, &n, buf);
		FSClose(out);
		FlushVol(NULL, pb.volumeParam.ioVRefNum);
	}
}

static OSErr launch(ProcessSerialNumber *psn)
{
	FSSpec app;
	LaunchParamBlockRec p;
	OSErr err = FSMakeFSSpec(g_vRef, kRootDir, (ConstStringPtr)"\pSpeedometer 4.02", &app);
	if (err) return err;
	memset(&p, 0, sizeof p);
	p.launchBlockID = extendedBlock;
	p.launchEPBLength = extendedBlockLen;
	p.launchControlFlags = launchContinue | launchNoFileFlags;
	p.launchAppSpec = &app;
	err = LaunchApplication(&p);
	*psn = p.launchProcessSN;
	return err;
}

#ifdef PROBE
/* Launch only, then log every stretch in which the foreground kept the
   processor longer than SLACK_TICKS, for PROBE_TICKS: what the foreground
   does with the processor while the host types. */
static void probe(void)
{
	EventRecord e;
	char line[40];
	long end = TickCount() + PROBE_TICKS;
	while (TickCount() < end) {
		long before = TickCount(), gap;
		WaitNextEvent(0, &e, SLEEP_TICKS, NULL);
		gap = TickCount() - before - SLEEP_TICKS;
		if (gap > SLACK_TICKS) {
			int i = 0, k = 0;
			char d[12];
			memcpy(line, "busy ", 5); i = 5;
			do { d[k++] = '0' + gap % 10; gap /= 10; } while (gap && k < 11);
			while (k) line[i++] = d[--k];
			line[i] = 0;
			say(line);
		}
	}
}
#endif

static ProcessSerialNumber g_speedo;

/* One key once Speedometer is in front and waiting */
static void step(const char *what, short code, char c, short modifiers)
{
	if (!waitFront(&g_speedo, 60 * 60)) say("not in front");
	waitIdle(IDLE_TICKS);
	key(code, c, modifiers);
	say(what);
}

int main(void)
{
	OSErr err;
	g_start = TickCount();
	g_vRef = LMGetBootDrive();				/* the startup volume (or its System Folder's working directory) */
	openLog();
	say("start");
	{
		/* A card that runs more than once (a Pi's, where every round boots
		   the same image) still holds the last round's report: saving over
		   it asks "Replace existing...?", whose default button is Cancel,
		   and the report: return below would leave the save dialog open. */
		FSSpec old;
		if (FSMakeFSSpec(g_vRef, kRootDir, (ConstStringPtr)"\pSpeedometer Report", &old) == noErr &&
		    FSpDelete(&old) == noErr)
			say("last report removed");
	}
	waitIdle(10 * 60);						/* the Finder and the other startup items */
	err = launch(&g_speedo);
	if (err) { say("Speedometer 4.02 not found at the root"); return 1; }
	say("launched");
#ifdef PROBE
	probe();
	say("probe done");
	if (g_log) FSClose(g_log);
	return 0;
#endif
	/* The splash screen and the shareware notice each take a key, but only
	   once Speedometer waits for one: earlier keys are lost (it is in front
	   at once and still initialising). Escape closes both and does nothing
	   to the windows behind them, so it is repeated for ESCAPE_TICKS. */
	if (!waitFront(&g_speedo, 60 * 60)) say("not in front");
	{
		long end = TickCount() + ESCAPE_TICKS;
		while (TickCount() < end) {
			key(kEscape, 0x1B, 0);
			waitIdle(60);
		}
		say("splash and notice: escapes");
	}
	step("run all: cmd-a", kA, 'a', cmdKey);	/* Tests > Run All Tests */
	step("are you sure: return", kReturn, '\r', 0);
	{
		/* Then Speedometer asks which drive to test, but only on some
		   Systems (7.5.5 does, 8.6 does not): Return, the startup volume,
		   only while no test runs. A Return too many would close the alert
		   that ends the tests. */
		int tries;
		for (tries = 0; tries < 3 && !waitRunning(RUN_WINDOW); tries++)
			step("drive: return", kReturn, '\r', 0);
		if (tries == 3) say("no test started");
		else say("tests running");
	}
	if (!waitQuiet(DONE_TICKS, 1)) say("timeout");
	else say("tests done");
	step("done: return", kReturn, '\r', 0);	/* "The tests are done!" */
	step("report: cmd-t", kT, 't', cmdKey);		/* File > Save Text Report... */
	step("comment: return", kReturn, '\r', 0);	/* the system comment, as Speedometer wrote it */
	waitIdle(IDLE_TICKS);
	type("Speedometer Report");				/* over the name proposed, selected */
	step("report: return", kReturn, '\r', 0);
	waitIdle(IDLE_TICKS);
	copyOut((ConstStringPtr)"\pSpeedometer Report");
	/* Speedometer is left open: quitting it asks whether to save the
	   Machine Record, and Yes leads to a file dialog with no default
	   button. Okapia, Basilisk II and SheepShaver power off at Shut Down
	   whatever runs; under Blue the Shut Down stops at that question, and
	   bench.sh reads the report from the disk image. */
	say("shut down");
	if (g_log) FSClose(g_log);
	g_log = 0;
	copyOut((ConstStringPtr)"\pspeedorun.log");
	FlushVol(NULL, g_vRef);
#ifndef NO_SHUTDOWN
	ShutDwnPower();
#endif
	return 0;
}
