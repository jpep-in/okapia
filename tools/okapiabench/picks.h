/*
 *  picks.h - the tests a run was asked for: OkapiaBench's list, apart from
 *            the Toolbox so that a host test can build it (tests/host)
 *
 *  Copyright (C) 2026  Jonathan Pepin
 *  SPDX-License-Identifier: MIT
 */
#ifndef OKAPIABENCH_PICKS_H
#define OKAPIABENCH_PICKS_H

void benchSetTests(const char *text, long len);	/* the text of "OkapiaBench Tests" (okapiabench.c) */
int benchTestsListed(void);		/* did a list choose the tests? */
int benchListCount(void);		/* its words, "none" and "all" left out */
const char *benchListWord(int k);
int benchListWants(const char *name, const char *suffix);	/* 1 with no list */
int benchListWantsFamily(const char *prefix);	/* could a test whose name starts with prefix be listed? */
int benchListWantsDepth(int bits);	/* does a word ask for the depth sweep's pass at that depth? */

#endif
