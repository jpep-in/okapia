/*
 * prefs_okapia.cpp — preferences, read from the SD card.
 *
 * The format, the keywords and the parser are upstream's: LoadPrefsFromStream()
 * and SavePrefsToStream() do all the work, so upstream preferences copied to
 * Okapia_Prefs are readable here, and the file this writes uses the same
 * format. Three things are ours and nothing else: where the file lives
 * (the root of the card), what the defaults are, and a header comment written
 * into a file we create.
 *
 * This replaces dummy/prefs_dummy.cpp, which looked for the file relative to a
 * current directory the kernel never sets.
 *
 * Copyright (C) 2026  Jonathan Pepin
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sysdeps.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <string>

#include "okapia_circle.h"
#include "okapia_card.h"

#include "prefs.h"
#include "video_sizes_okapia.h"

#define FROM "okapia-prefs"

// FatFs mounts the card as the root of the filesystem, so this is the card's
// top-level directory next to the ROM and the disk images.
static const char PREFS_FILE_NAME[] = "/Okapia_Prefs";
// Written whole beside it, then renamed over it (SavePrefs())
static const char PREFS_NEW_NAME[] = "/Okapia_Prefs.new";

// Only reached when the card carries no preferences file. They name the files
// scripts/make-sd-image.sh puts on the card.
static const char DEFAULT_ROM[]  = "/okapia.rom";
static const char DEFAULT_DISK[] = "/machd76.image";

// Basilisk II declares this for the platforms that accept a --config option.
// There is no command line here, but code shared with those platforms links
// against it.
std::string UserPrefsPath;

/*
 *  Preferences items that exist on this platform only.
 *
 *  Being listed here is what makes a keyword accepted by the parser and written
 *  back by SavePrefsToStream; an item set with PrefsReplace* but never declared
 *  works at runtime and then silently disappears from the file.
 */

prefs_desc platform_prefs_items[] = {
	// Ignored: `ether` decides (board_net_circle.cpp). Declared so a desktop
	// Basilisk II's file keeps it, and because every card written before the
	// network existed says "nonet true".
	{"nonet", TYPE_BOOLEAN, false, "ignored: ether decides"},
#ifdef SHEEPSHAVER
	// Basilisk II declares it in its common list; SheepShaver does not, and
	// one card serves both. board_net_circle.cpp reads it.
	{"ether", TYPE_STRING, false, "the Mac's network: eth (cable or USB adapter) or wlan (on-board Wi-Fi)"},
#endif
	// The Wi-Fi network, in the spirit of BlueSCSI's WiFiSSID and WiFiPassword:
	// the value runs to the end of the line, so spaces, # and ; need no quotes.
	{"wifissid", TYPE_STRING, false, "the Wi-Fi network's name, with ether wlan"},
	{"wifipassword", TYPE_STRING, false, "its WPA2 passphrase (8 to 63 characters) or key (64 hex digits); empty for an open network"},
	{"wificountry", TYPE_STRING, false, "two-letter country code for the Wi-Fi's channels, FR, DE, US..."},
	{"timezone", TYPE_INT32, false, "minutes east of UTC, without summer time; zone wins when set"},
	// The boot menu's list (okapia_clock.cpp): a standard offset and a summer
	// time rule. A Mac's clock is local time, and NTP answers in UTC.
	{"zone", TYPE_STRING, false, "time zone: utc, london, paris, athens, newyork, losangeles... (the boot menu's list)"},
	{"ntp", TYPE_STRING, false, "time server asked once the network is up; empty for none"},
	// The network bench (net_bench_circle.cpp): empty, it never runs.
	{"netbench", TYPE_STRING, false, "address of a machine running scripts/netbench.py, then this board's when there is no DHCP; measured once at power-on"},
	{"extfsname", TYPE_STRING, false, "name of the shared folder's volume on the Mac desktop"},
	{"hfsrepair", TYPE_BOOLEAN, false, "scavenge a volume left in use by an interrupted session"},
	{"hfsinventory", TYPE_BOOLEAN, false, "list the HFS volumes found on the card at startup"},
	{"language", TYPE_STRING, false, "the boot firmware's language: a two-letter code, en or fr"},
	// Four states and not a boolean: audio_okapia.cpp used to hard-code the
	// jack, which a Pi 5 does not have and which is the wrong socket on a
	// television. "off" is the value an unreadable one falls back to, because a
	// device claimed and not working is what froze the guest once already.
	{"soundoutput", TYPE_STRING, false, "where sound comes out: off, hdmi, jack or usb (discard: pulled and thrown away, for tests)"},
	// Declared, not endorsed: rsrc_patches.cpp acts on it, but the patched idle
	// loop has never been measured here. Declaring it keeps the parser from
	// rejecting a prefs file brought over from a desktop Basilisk II.
	{"modelidauto", TYPE_BOOLEAN, false, "set modelid and addressing24 from the System installed on the boot volume"},
	{"idlewait", TYPE_BOOLEAN, false, "let the Mac's idle loop sleep"},
	// Option held at power-on opens the boot menu, and a board with no keyboard
	// attached — or somebody who would rather not race a two-second window —
	// has no way to ask for it. This is that way, and it is a preference
	// because it is a habit: whoever changes System every day wants the menu
	// every day, and whoever changes it twice a year does not.
	{"bootmenu", TYPE_BOOLEAN, false, "always open the boot menu, without holding Option"},
	// One line per volume whose System is universal: "<path> 68k" or
	// "<path> powerpc". Only those — a System built for one processor settles
	// the question itself, and a stored answer would one day contradict it.
	// Declared "multiple" for the same reason `disk` is: a card holds several.
	{"engine", TYPE_STRING, true, "which emulator starts a universal System: <path> 68k|powerpc"},
	// One line per volume that starts with fast start (guest_clock.cpp): the
	// boot menu's box on the line under the volume list.
	{"faststart", TYPE_STRING, true, "start this volume with fast start, guest time faster until the Finder: <path>"},
	// One card, two Macintoshes, and they do not take the same ROM: SheepShaver
	// runs a real PowerMac ROM where Basilisk replaces the Toolbox. Falls back
	// to `rom` when absent, so a card written before this keyword existed still
	// starts the engine it was written for.
	{"romppc", TYPE_STRING, false, "the PowerMac ROM, for the PowerPC engine"},
	// The 68k engine's two older ROMs, chosen by the System on the boot volume
	// (kernel.cpp, ChooseRom); without them, the first such ROM on the card.
	{"romse", TYPE_STRING, false, "the SE ROM, for Systems 1.0 to 4.0"},
	{"romii", TYPE_STRING, false, "the Mac II ROM, for Systems 4.1 to 6.x"},
	// Declared here and not only defaulted: an item missing from this table is
	// parsed off the card and dropped, so the line reads correctly, changes
	// nothing, and says nothing about it. That cost one whole measurement.
	{"mousedpi", TYPE_INT32, false, "what the pointing device reports per inch"},
	// The processor the PowerPC Macintosh is told it has (its PVR). Declared in
	// both engines' lists: the firmware reads and saves the 68k's, and an
	// undeclared key would be dropped there and never compared at a restart.
	{"cpuppc", TYPE_INT32, false, "the processor the PowerPC Macintosh reports when cpuppcauto is false: 6049 (604e), 750 (G3) or 7400 (G4)"},
	// Declared in both lists for the same reason. A key of its own, as modelidauto,
	// because every card saved before it holds "cpuppc 7400", the old default.
	{"cpuppcauto", TYPE_BOOLEAN, false, "present the processor the startup System knows best: 604e, G3 or G4"},
	// The PowerPC translator (patches/macemu/0027), experimental. Declared in
	// both engines' lists, as cpuppc: the PowerPC engine copies it onto
	// SheepShaver's own "jit", which the card's 68k "jit" would otherwise set.
	{"jitppc", TYPE_BOOLEAN, false, "translate the PowerPC Macintosh's code (experimental; builds with OKAPIA_JIT_PPC=1)"},
	{"screendepth", TYPE_INT32, false, "the depth the Mac starts in: 8, 16 or 32 bits"},
	{"perfreport", TYPE_BOOLEAN, false, "print engine, video, input and clock counters every 5 s"},
	{"nk2statehash", TYPE_BOOLEAN, false, "log a hash of the state the PowerPC Macintosh's first instruction meets (a test)"},
	{"serial", TYPE_BOOLEAN, false, "send the log's lines to the serial port as well as to the card"},
	{"macmode", TYPE_STRING, true, "custom Macintosh mode: slot WIDTHxHEIGHT"},
	{"machidemode", TYPE_STRING, true, "hide a Macintosh resolution: WIDTHxHEIGHT"},
	{NULL, TYPE_END, false, NULL}	// End of list
};

void VideoPrefsRead (TVideoScreenConfig *pConfig)
{
	*pConfig = {};
	for (int i = 0; const char *p = PrefsFindString("macmode", i); i++) {
		unsigned slot;
		TVideoSize Size;
		char tail;
		if (sscanf(p, "%u %ux%u %c", &slot, &Size.nWidth, &Size.nHeight, &tail) != 3
		    || slot >= VIDEO_SCREEN_CUSTOM || !VideoCustomSizeValid(Size)
		    || pConfig->Custom[slot].nWidth != 0)
			continue;
		bool bDuplicate = false;
		for (const TVideoSize &Other : pConfig->Custom)
			bDuplicate |= VideoSizeEqual(Other, Size);
		if (!bDuplicate)
			pConfig->Custom[slot] = Size;
	}
	for (int i = 0; const char *p = PrefsFindString("machidemode", i); i++) {
		TVideoSize Size;
		char tail;
		if (sscanf(p, "%ux%u %c", &Size.nWidth, &Size.nHeight, &tail) == 2
		    && Size.nWidth <= 4096 && Size.nHeight <= 2160)
			VideoModeSetHidden(pConfig, Size, true);
	}
}

void VideoPrefsWrite (const TVideoScreenConfig &Config)
{
	while (PrefsFindString("macmode", 0) != nullptr)
		PrefsRemoveItem("macmode", 0);
	while (PrefsFindString("machidemode", 0) != nullptr)
		PrefsRemoveItem("machidemode", 0);

	char Value[32];
	for (unsigned i = 0; i < VIDEO_SCREEN_CUSTOM; i++) {
		const TVideoSize Size = Config.Custom[i];
		if (Size.nWidth == 0)
			continue;
		snprintf(Value, sizeof Value, "%u %ux%u", i, Size.nWidth, Size.nHeight);
		PrefsAddString("macmode", Value);
	}
	for (const TVideoSize &Size : Config.Hidden) {
		if (Size.nWidth == 0)
			continue;
		snprintf(Value, sizeof Value, "%ux%u", Size.nWidth, Size.nHeight);
		PrefsAddString("machidemode", Value);
	}
}

bool PerfReportWanted(void)
{
#ifdef CIRCLE_QEMU
	// QEMU's PL011 has no transmit timing: a character costs a trap, not
	// 87 µs of a stopped Macintosh. The scripts read these lines, and a card
	// built here is copied to boards, so the preference is left alone rather
	// than defaulted differently per build.
	return true;
#else
	return PrefsFindBool("perfreport");
#endif
}

bool SerialLogWanted(void)
{
#ifdef CIRCLE_QEMU
	// As PerfReportWanted() above: nothing to save, and the scripts read it.
	return true;
#else
	return PrefsFindBool("serial");
#endif
}

/*
 *  Defaults, applied before the card is read so that the card overrides them.
 *
 *  Scalars only. An item declared "multiple" — disk, floppy, cdrom — is *added*
 *  to by the parser rather than replaced, so a default set here would survive
 *  alongside the card's own entry and the Mac would see both. Those are handled
 *  after loading instead, in LoadPrefs().
 */

void AddPlatformPrefsDefaults(void)
{
	PrefsReplaceString("rom", DEFAULT_ROM);

	// 256 MB is the ceiling this project targets; see docs/project/decisions.md.
	PrefsReplaceInt32("ramsize", 256 * 1024 * 1024);

	// Upstream defaults frameskip to 6, i.e. a 10 Hz screen. The Mac draws its
	// own cursor into its own framebuffer, so a decimated screen reads as a
	// laggy mouse. 0 is Dynamic, which holds the compositor to a fraction of
	// wall time instead of to a fixed rate.
	PrefsReplaceInt32("frameskip", 0);

	// Thousands of colours. A Macintosh opens its screen in what its PRAM
	// remembers, and a new card remembers nothing: Mac OS 8 and 9 then stayed
	// in 256 colours until somebody visited the Monitors control panel.
	PrefsReplaceInt32("screendepth", 16);

	// 5 = Mac IIci, which System 7.x before 7.5 requires: an enabler checks the
	// machine it runs on, and announcing a Quadra 900 (14) stops System 7.1 on
	// an empty Welcome box. Mac OS 8.x wants 14. This follows the System
	// actually installed, which is why it belongs in a file on the card.
	PrefsReplaceInt32("modelid", 5);

	// Which of the two is right depends on the System, not on the ROM, so the
	// boot volume is asked before the emulator starts and "modelid" above is
	// only the answer for a volume that will not say. So is "addressing24":
	// System 6 starts only in 24-bit mode. Set modelidauto false to force the
	// values in this file.
	PrefsReplaceBool("modelidauto", true);

	PrefsReplaceInt32("cpu", 4);		// 68040
	// What upstream SheepShaver reports whenever it emulates (main_unix.cpp);
	// write_prefs writes every declared integer, so without a default every
	// save would write "cpuppc 0". Used only with cpuppcauto false.
	PrefsReplaceInt32("cpuppc", 7400);
	// The processor the startup System knows best (kernel_ppc.cpp).
	PrefsReplaceBool("cpuppcauto", true);
	PrefsReplaceBool("fpu", true);		// a 68040 always has one

#ifdef CIRCLE_QEMU
	// QEMU's raspi3b models no sound output at all. Claiming a sound device the
	// Mac cannot actually hear is worse than silence: it froze the guest once,
	// and the hard stop that followed cost a card.
  #ifdef OKAPIA_FORCE_SOUND
	PrefsReplaceBool("nosound", false);
  #else
	PrefsReplaceBool("nosound", true);
  #endif
#else
	PrefsReplaceBool("nosound", false);
#endif

	// No network unless `ether` names one (board_net_circle.cpp): a device
	// is claimed only when the Macintosh is meant to use it. nonet is not
	// read; false is only what a new card is written with.
	PrefsReplaceBool("nonet", false);

	// The shared folder, as a path on the card. Upstream's Unix default is "/",
	// which here would hand the Finder the ROM and every disk image — including
	// the one it has booted from. A directory of its own is the only sane
	// default; the kernel creates it if the card has none.
	PrefsReplaceString("extfs", "/shared");

	// Upstream calls it "Host" and every port renames it in its own string
	// table — there is no preference for it, which suits a program built per
	// platform and not an appliance configured from its card. 27 characters at
	// most: it ends up in a Pascal string inside the volume record.
	PrefsReplaceString("extfsname", "Okapia");

	// A Mac of this era has no time zone: its clock is local time. Okapia's own
	// clock starts from the build time, which is a UTC instant, so without this
	// the Mac runs an hour or two behind and it looks like a stale build.
	PrefsReplaceInt32("timezone", 0);
	PrefsReplaceString("zone", "");

	// The NTP Pool, run by volunteers for exactly this (clock_circle.cpp). Only
	// asked once the Macintosh has a network: a card with `ether` unset never
	// sends a frame.
	PrefsReplaceString("ntp", "pool.ntp.org");

	// Upstream's keyword for a key-mapping file. The built-in table is generated
	// from Basilisk's own keycodes file at build time and is normally right, so
	// this only matters for a keyboard that reports something unusual — and then
	// it beats a rebuild. Absent from the card means "keep the built-in table".
	PrefsReplaceString("keycodefile", "/BasiliskII.keycodes");

	// What the pointing device reports per inch, as it reaches us. The Macintosh
	// assumes 200 (CrsrDev.a:2045) and scales its own acceleration curve by that
	// number, so a modern mouse at five times the density runs five times too
	// fast through it. Under an emulator the number is not the device's: a Mac
	// trackpad arrives already accelerated by the host and in screen points,
	// which measures nearer a hundred than a thousand.
	// Only the PowerPC engine uses this: the 68k one hands the Mac deltas and
	// the Mac accelerates them itself, dpi included.
	// 200 and not 1000: it is the figure a Macintosh assumes on its own, so a
	// card that says nothing keeps exactly the behaviour it had before this
	// preference existed. A setting that changes the feel of the pointer for
	// people who never asked for it is a bug, however correct its arithmetic.
	PrefsReplaceInt32("mousedpi", 200);

	// An interrupted session leaves the volume's MDB saying "in use" — on real
	// hardware too. Repairing it is what a second bootable System would do;
	// doing it ourselves is why a hard stop costs nothing the scavenge cannot
	// undo. It writes to the volume, so it is a preference and not a
	// hard-coded policy.
	PrefsReplaceBool("hfsrepair", true);
	PrefsReplaceBool("hfsinventory", true);

	// Upstream's own default (prefs_unix.cpp:368), and it earns its keep twice
	// here: the emulation core stops spinning while the Mac has nothing to do,
	// and the first idle is the only trustworthy sign that the boot finished —
	// see idle_wait() in main_okapia.cpp.
	PrefsReplaceBool("idlewait", true);

	// False: the Macintosh is what one came for, and the menu is the detour.
	PrefsReplaceBool("bootmenu", false);

	// False: the serial port is polled, and a report is the Macintosh stopped
	// while it goes out. A benchmark that wants the counters turns it on and
	// knows what it costs. PerfReportWanted() above.
	PrefsReplaceBool("perfreport", false);
	// False: a test of the NanoKernel 2 route's Trampoline stage (kernel_ppc.cpp)
	PrefsReplaceBool("nk2statehash", false);

	// False, for the same reason and at a larger scale: every line of the log
	// goes through the same polled port, about 0.7 s of a boot. The log on the
	// card has them all whatever this says, and the boot menu's Journal page
	// reads it. SerialLogWanted() above.
	PrefsReplaceBool("serial", false);

	// False: the PowerPC translator is experimental (docs/topics/engine-powerpc.md)
	PrefsReplaceBool("jitppc", false);
}

/*
 *  Lines this build does not understand, carried across a save
 *
 *  A keyword is only alive if some table declares it: LoadPrefsFromStream()
 *  warns and drops the ones it cannot find (prefs.cpp:417-419), and
 *  write_prefs() only ever writes the ones it can (prefs.cpp:448-476). So a
 *  keyword from a desktop Basilisk II, from a later upstream, or — once the
 *  card serves both emulators — from the other one, survives being read and
 *  then vanishes the next time anything writes the file. Nothing says so. The
 *  line is simply gone, and with it whatever the owner meant by it.
 *
 *  Reading them back before the file is truncated and putting them after the
 *  generated content costs one pass and closes the hole for keywords that do
 *  not exist yet — which is the only way to close it, since this build cannot
 *  know them by definition.
 */

static bool KeywordDeclared(const char *pKeyword, const prefs_desc *pList)
{
	// TYPE_END is the terminator, and its name is NULL: test the type, never
	// the name (prefs.cpp:210-217 does the same).
	for (; pList->type != TYPE_END; pList++) {
		if (strcmp(pList->name, pKeyword) == 0)
			return true;
	}
	return false;
}

unsigned PrefsCollectUnknown(const char *pPath, char *pBuffer, size_t nSize,
                             unsigned *pnKept)
{
	*pnKept = 0;
	if (nSize > 0)
		pBuffer[0] = '\0';

	FILE *f = fopen(CardPath(pPath), "r");
	if (f == NULL)
		return 0;

	unsigned nFound = 0;
	size_t   nUsed  = 0;

	// 256 is upstream's own line buffer (prefs.cpp:388). Matching it matters:
	// a longer line comes back from fgets in two pieces, and both readers have
	// to split it in the same place or they disagree on what the keyword is.
	char Line[256];
	while (fgets(Line, sizeof Line, f) != NULL) {
		size_t nLen = strlen(Line);
		while (nLen > 0 && (Line[nLen - 1] == '\n' || Line[nLen - 1] == '\r'))
			Line[--nLen] = '\0';
		if (nLen == 0)
			continue;

		// Comments are ours: SavePrefs() writes the header afresh every time,
		// so keeping them would double it line by line, save after save.
		if (Line[0] == '#' || Line[0] == ';')
			continue;

		char Keyword[64];
		size_t nKey = 0;
		while (nKey < nLen && Line[nKey] != ' ' && Line[nKey] != '\t'
		       && nKey < sizeof Keyword - 1) {
			Keyword[nKey] = Line[nKey];
			nKey++;
		}
		Keyword[nKey] = '\0';
		if (nKey == 0)		// a line that starts with a space has no keyword
			continue;

		if (KeywordDeclared(Keyword, common_prefs_items)
		    || KeywordDeclared(Keyword, platform_prefs_items))
			continue;

		nFound++;
		if (nUsed + nLen + 2 > nSize)	// the line, its newline, the NUL
			continue;
		memcpy(pBuffer + nUsed, Line, nLen);
		nUsed += nLen;
		pBuffer[nUsed++] = '\n';
		pBuffer[nUsed]   = '\0';
		(*pnKept)++;
	}

	fclose(f);
	return nFound;
}

/*
 *  An interrupted replace of the preferences, finished
 *
 *  SavePrefs() writes Okapia_Prefs.new and syncs it before the old file goes,
 *  so a non-empty .new beside a missing or empty Okapia_Prefs is whole: a stop
 *  between the removal and the rename, or an older Okapia stopped while it
 *  truncated the file in place. It is renamed into place before anything
 *  reads or writes the preferences, so that the next save neither rewrites the
 *  only good copy in place nor misses the lines it keeps unknown. A .new beside
 *  a whole Okapia_Prefs is a save that stopped while writing it: left, and
 *  overwritten by the next one.
 */

static long CardFileBytes(const char *pName)
{
	FILE *f = fopen(CardPath(pName), "r");
	if (f == NULL)
		return -1;
	const long nBytes = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
	fclose(f);
	return nBytes;
}

void CardPrefsRecover(void)
{
	const long nNew = CardFileBytes(PREFS_NEW_NAME);
	if (nNew <= 0 || CardFileBytes(PREFS_FILE_NAME) > 0)
		return;
	static char s_Final[1024];
	snprintf(s_Final, sizeof s_Final, "%s", CardPath(PREFS_FILE_NAME));
	unlink(s_Final);			// an empty one, if any: FatFs will not rename over it
	if (rename(CardPath(PREFS_NEW_NAME), s_Final) != 0) {
		CLogger::Get()->Write(FROM, LogWarning, "Cannot rename %s into place", PREFS_NEW_NAME);
		return;
	}
#ifdef OKAPIA_HOSTED
	CardSync("/");
#endif
	CLogger::Get()->Write(FROM, LogNotice, "%s: an interrupted save finished (%ld bytes)",
			      PREFS_FILE_NAME, nNew);
}

/*
 *  Load preferences from the card
 */

void LoadPrefs(const char *vmdir)
{
	(void) vmdir;			// no VM directory: the card is the VM

	CardPrefsRecover();

	bool bLoaded = false;
	const char *pName = PREFS_FILE_NAME;
	FILE *f = fopen(CardPath(pName), "r");
	if (f == NULL || (fseek(f, 0, SEEK_END) == 0 && ftell(f) == 0)) {
		// A stop between SavePrefs()'s removal of the old file and its rename
		// leaves only the new one, complete; and a card written by an older
		// Okapia, which truncated the file in place, may hold an empty one.
		FILE *pNew = fopen(CardPath(PREFS_NEW_NAME), "r");
		if (pNew != NULL) {
			if (f != NULL)
				fclose(f);
			f = pNew;
			pName = PREFS_NEW_NAME;
		}
	}
	if (f != NULL) {
		rewind(f);
		LoadPrefsFromStream(f);
		fclose(f);
		bLoaded = true;
		CLogger::Get()->Write(FROM, LogNotice, "Read %s", pName);
	} else
		CLogger::Get()->Write(FROM, LogNotice,
				      "No %s on the card, writing one with the defaults",
				      PREFS_FILE_NAME);

	// Multi-valued items, which could not be defaulted before the read.
	if (PrefsFindString("disk") == NULL)
		PrefsAddString("disk", DEFAULT_DISK);

	// No floppy drives. Without an explicit entry, SonyInit() calls
	// SysAddFloppyPrefs(), whose fallback branch adds the Linux /dev/fd0 and
	// /dev/fd1 — phantom drives the Mac then tries, and fails, to mount.
	if (PrefsFindString("floppy") == NULL)
		PrefsAddString("floppy", "");

	if (!bLoaded)
		SavePrefs();
}

/*
 *  Save preferences to the card
 */

void SavePrefs(void)
{
	// File scope and not a local: 2 KB is more than this kernel's taste for
	// stack frames, and SavePrefs() is called from the firmware too.
	static char s_Unknown[2048];
	CardPrefsRecover();
	unsigned nKept  = 0;
	unsigned nFound = PrefsCollectUnknown(PREFS_FILE_NAME, s_Unknown,
	                                      sizeof s_Unknown, &nKept);

	// Never rewritten in place: opening it for writing empties it on the card
	// at once, and a stop before it is whole would leave every setting at its
	// default. The new file is written beside it, synced, then renamed over it.
	FILE *f = fopen(CardPath(PREFS_NEW_NAME), "w");
	if (f == NULL) {
		CLogger::Get()->Write(FROM, LogWarning, "Cannot write %s", PREFS_FILE_NAME);
		return;
	}

	// SavePrefsToStream() writes every declared keyword, including the ones no
	// driver on this platform reads, and it writes no comments. A file the user
	// is meant to edit deserves both a warning about that and enough examples
	// to change something without opening the README.
	//
	// Only a # or a ; in the *first* column starts a comment (prefs.cpp:400);
	// there is no trailing-comment syntax, so every example below is a whole
	// line of its own.
	fprintf(f,
		"# Okapia preferences. Basilisk II format: one \"keyword value\" per line.\n"
		"# A line whose first character is # or ; is ignored. There are no\n"
		"# trailing comments: everything after the keyword is the value, so an\n"
		"# explanation must go on a line of its own — as below.\n"
		"#\n"
		"# Quick start: copy a line, remove the leading \"# \", edit the value.\n"
		"#\n"
		"# The boot volume, at the root of the card. Repeat the keyword for a\n"
		"# second volume; the Mac starts from the first one that is bootable.\n"
		"# disk /machd76.image\n"
		"# disk /scratch.image\n"
		"#\n"
		"# The Macintosh ROM image.\n"
		"# rom /okapia.rom\n"
		"#\n"
		"# Mac RAM in bytes. 268435456 is 256 MB, 134217728 is 128 MB.\n"
		"# ramsize 268435456\n"
		"#\n"
		"# 5 = Mac IIci, for System 6 to 7.6. 14 = Quadra 900, for Mac OS 8.x.\n"
		"# Read from the System on the boot volume unless modelidauto is false,\n"
		"# in which case the value below is used as it stands. So is\n"
		"# addressing24, true for System 6: it starts only in 24-bit mode, with\n"
		"# 8 MB of RAM at most.\n"
		"# modelid 5\n"
		"# modelidauto true\n"
		"# addressing24 false\n"
		"#\n"
		"# 0 = Dynamic. 1 = every frame, 2 = 30 Hz, 6 = 10 Hz.\n"
		"# frameskip 0\n"
		"#\n"
		"# The screen size the Mac starts in, written as a desktop Basilisk II\n"
		"# writes it; 0 is the display's own width or height. From System 7.5\n"
		"# on, the Mac remembers what its Monitors control panel chose and\n"
		"# switches to it as it starts. The display's own size is offered too.\n"
		"# screen win/1280/720\n"
		"#\n"
		"# The depth it starts in: 8 for 256 colours, 16 for thousands, 32 for\n"
		"# millions. A size too large for that depth takes the next one down.\n"
		"# screendepth 16\n"
		"#\n"
		"# What your pointing device reports per inch. Left alone, a Macintosh\n"
		"# assumes 200 — the resolution of an ADB mouse, which it cannot learn\n"
		"# any other way — so a modern mouse at 1000 or 1600 is accelerated as\n"
		"# if it were five to eight times slower than it is. Saying the truth\n"
		"# here makes its own Mouse control panel behave as it was designed to,\n"
		"# on both engines.\n"
		"# mousedpi 200\n"
		"#\n"
		"# The time zone, from the boot menu's list: utc, london, paris, athens,\n"
		"# moscow, dubai, delhi, bangkok, beijing, tokyo, brisbane, sydney,\n"
		"# noumea, auckland, saopaulo, martinique, newyork, chicago, denver,\n"
		"# losangeles, anchorage, honolulu. Summer time follows on its own. A Mac\n"
		"# has no time zone: its clock is local time, and the network's is UTC.\n"
		"# zone paris\n"
		"#\n"
		"# The time server, asked once the network is up and once a day after\n"
		"# that. Empty for none: the clock then starts from the latest date on\n"
		"# the card, or from the one set in the Date & Time control panel.\n"
		"# ntp pool.ntp.org\n"
		"#\n"
		"# Leave the sound hardware alone.\n"
		"# nosound true\n"
		"#\n"
		"# The network. The Macintosh shares the Pi's hardware (MAC) address and\n"
		"# is a machine of its own on the local network: MacTCP or Open Transport\n"
		"# set to DHCP find the router as any computer would. eth is the Pi's port or\n"
		"# a USB adapter; wlan is the on-board Wi-Fi, which needs the Broadcom\n"
		"# firmware in /firmware on the card and the three lines after it.\n"
		"# ether wlan\n"
		"#\n"
		"# The Wi-Fi network's name and its WPA2 password, written as they are:\n"
		"# everything after the keyword is the value, spaces, # and ; included.\n"
		"# Leave the password empty for an open network. The password is kept\n"
		"# in clear on the card, as on a BlueSCSI; 64 hex digits (the key that\n"
		"# wpa_passphrase prints) work as well. WPA3-only networks cannot be\n"
		"# joined.\n"
		"# wifissid My network\n"
		"# wifipassword my password\n"
		"#\n"
		"# Where the Pi is, as two letters: it decides which channels the Wi-Fi\n"
		"# may use. Without it, US: channels 12 and 13 are not reachable.\n"
		"# wificountry FR\n"
		"#\n"
		"# The shared folder, as a directory on the card. It appears on the Mac's\n"
		"# desktop as a volume. System 7.5 and later need nothing extra; 7.0 and 7.1\n"
		"# need the File System Manager 1.2 extension. Leave it empty for\n"
		"# no shared folder at all.\n"
		"# extfs /shared\n"
		"#\n"
		"# What that volume is called on the Mac's desktop. 27 characters at most.\n"
		"# extfsname Okapia\n"
		"#\n"
		"# Repair a volume an interrupted session left marked in use, and list\n"
		"# the volumes found on the card at startup.\n"
		"# hfsrepair true\n"
		"# hfsinventory true\n"
		"#\n"
		"# Send the log's lines to the serial port as well as to the card (the\n"
		"# card always has them, and the boot menu's Journal page shows them).\n"
		"# The port is polled: every line stops the Macintosh while it goes out.\n"
		"# serial true\n"
		"#\n"
		"# Print the emulator's counters every 5 seconds: opcode rate, screen\n"
		"# refresh cost, mouse, processor clock and temperature. They go to the\n"
		"# log, and to the serial port only when serial is on, which is when\n"
		"# they are not free: the Macintosh stops while each line goes out,\n"
		"# about 1%% of its time.\n"
		"# perfreport true\n"
		"#\n"
		"# Keywords below that Circle has nothing to do (scsi*, jit*, etherconfig,\n"
		"# seriala, serialb, mousewheel*, and the rest) are listed by upstream and\n"
		"# written back unchanged. README.md says which ones and why.\n"
		"\n");
	SavePrefsToStream(f);

	if (nKept > 0) {
		fprintf(f,
			"\n"
			"# Kept untouched: %u line(s) whose keyword this build does not\n"
			"# declare. Another Okapia kernel, or a Basilisk II on a desktop,\n"
			"# may well understand them, so they are written back rather than\n"
			"# dropped. Delete them here if they are yours to delete.\n",
			nKept);
		fputs(s_Unknown, f);
	}
	const bool bWritten = fflush(f) == 0 && !ferror(f) && fsync(fileno(f)) == 0;
	if (fclose(f) != 0 || !bWritten) {
		CLogger::Get()->Write(FROM, LogWarning, "Cannot write %s", PREFS_NEW_NAME);
		return;
	}
#ifdef OKAPIA_HOSTED
	// fsync() on macOS stops at the drive's cache: the host's own policy
	// (sync_desktop.cpp) goes the rest of the way.
	if (!CardSync(PREFS_NEW_NAME)) {
		CLogger::Get()->Write(FROM, LogWarning, "Cannot write %s", PREFS_NEW_NAME);
		return;
	}
#endif
	// rename() replaces the old file on a desktop. FatFs refuses to rename
	// over an existing file, so on the board the old one goes first; a stop
	// in between leaves the new one alone, which LoadPrefs() reads.
	static char s_Final[1024];
	snprintf(s_Final, sizeof s_Final, "%s", CardPath(PREFS_FILE_NAME));
	if (rename(CardPath(PREFS_NEW_NAME), s_Final) != 0
	    && (unlink(s_Final) != 0 || rename(CardPath(PREFS_NEW_NAME), s_Final) != 0)) {
		CLogger::Get()->Write(FROM, LogWarning, "Cannot replace %s", PREFS_FILE_NAME);
		return;
	}
#ifdef OKAPIA_HOSTED
	// The rename is the folder's to keep
	CardSync("/");
#endif

	// Never quietly: a preferences file that loses a line is exactly the kind
	// of failure nobody notices until the setting is needed.
	if (nFound > nKept) {
		CLogger::Get()->Write(FROM, LogWarning,
				      "%s: %u unrecognised line(s) did not fit and were "
				      "dropped; %u kept", PREFS_FILE_NAME,
				      nFound - nKept, nKept);
	} else if (nKept > 0) {
		CLogger::Get()->Write(FROM, LogNotice,
				      "%s: %u unrecognised line(s) written back unchanged",
				      PREFS_FILE_NAME, nKept);
	}
}
