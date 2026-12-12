/*
 *  picks.c - the tests a run was asked for
 *
 *  Copyright (C) 2026  Jonathan Pepin
 *  SPDX-License-Identifier: MIT
 *
 *  The file "OkapiaBench Tests" (okapiabench.c) lists the tests a run makes,
 *  so that a run that answers one question runs only what answers it: a
 *  bench rig writes it (docs/contributing/benchmarks.md). Words apart by
 *  spaces, commas or lines:
 *
 *    name      that test, at the screen's depth
 *    name@8    that test in the depth sweep's pass at 8 bits a pixel
 *    name@*    that test at the screen's depth and in every pass
 *    prefix_   every test of a family, in every pass ("emb_", "qd_")
 *    none      no test: the results are the header and END
 *    all       every test, as with no file
 *
 *  No Toolbox here: tests/host/check_okb_picks.c builds it on the host.
 */

#include <string.h>

#include "picks.h"

#define MAX_PICKS 48
static char picks[MAX_PICKS][24];
static int pickCount = -1;	/* -1: no list, every test */

static int isGap(char c) { return c == ' ' || c == ',' || c == '\t' || c == '\r' || c == '\n'; }

void benchSetTests(const char *text, long len)
{
	long i = 0;
	pickCount = 0;
	while (i < len) {
		char w[24];
		int n = 0;
		while (i < len && isGap(text[i])) i++;
		while (i < len && !isGap(text[i])) { if (n < 24) w[n] = text[i]; n++; i++; }
		if (!n || n > 23) continue;	/* no test has a name that long: a cut word could name another */
		w[n] = 0;
		if (strcmp(w, "all") == 0) { pickCount = -1; return; }
		if (strcmp(w, "none") != 0 && pickCount < MAX_PICKS) strcpy(picks[pickCount++], w);
	}
}

int benchTestsListed(void) { return pickCount >= 0; }
int benchListCount(void) { return pickCount < 0 ? 0 : pickCount; }
const char *benchListWord(int k) { return k >= 0 && k < pickCount ? picks[k] : ""; }

static int picked(const char *p, const char *name, const char *suffix)
{
	unsigned long n = strlen(p);
	const char *at = strchr(p, '@');
	if (p[n - 1] == '_') return strncmp(name, p, n) == 0;
	if (at) {
		unsigned long b = at - p;
		if (strncmp(name, p, b) != 0 || name[b] != 0) return 0;
		return strcmp(at, "@*") == 0 || (suffix[0] == '@' && strcmp(suffix, at) == 0);
	}
	return strcmp(name, p) == 0 && suffix[0] == 0;
}

int benchListWants(const char *name, const char *suffix)
{
	int k;
	if (pickCount < 0) return 1;
	for (k = 0; k < pickCount; k++)
		if (picked(picks[k], name, suffix)) return 1;
	return 0;
}

int benchListWantsFamily(const char *prefix)
{
	int k;
	if (pickCount < 0) return 1;
	for (k = 0; k < pickCount; k++) {	/* one names the start of the other: "qd_" and "qd_rects@8", "cpu_" and "cpu_interp" */
		unsigned long a = strlen(prefix), b = strlen(picks[k]);
		if (strncmp(prefix, picks[k], a < b ? a : b) == 0) return 1;
	}
	return 0;
}

int benchListWantsDepth(int bits)
{
	char at[8];
	int k, i = 7;
	if (pickCount < 0) return 1;
	at[i] = 0;
	do { at[--i] = '0' + bits % 10; bits /= 10; } while (bits && i > 1);
	at[--i] = '@';
	for (k = 0; k < pickCount; k++) {
		const char *p = picks[k], *a = strchr(p, '@');
		unsigned long n = strlen(p);
		if (p[n - 1] == '_' && (strncmp("qd_", p, n) == 0 || strncmp("cqd_", p, n) == 0)) return 1;
		if (a && (strcmp(a, "@*") == 0 || strcmp(a, at + i) == 0)) return 1;
	}
	return 0;
}
