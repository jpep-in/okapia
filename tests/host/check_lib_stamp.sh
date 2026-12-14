#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# check_lib_stamp.sh — scripts/lib-stamp.sh --check, the kernel's refusal to
# link circle-stdlib libraries built from other patches than the tree's.
#
# On 2026-12-13 a kernel linked a FatFs built before patches/circle-stdlib/0003
# and read every file of 1 MB or more as 0 bytes (docs/topics/storage.md,
# Pitfalls). The check runs here over a circle-stdlib made up in a temporary
# folder: only install/.okapia-patches and, for one case, a git revision.
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SCRIPT="${ROOT}/scripts/lib-stamp.sh"
# shellcheck source=/dev/null
. "$SCRIPT"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/check_lib_stamp.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
STDLIB="${WORK}/circle-stdlib"
mkdir -p "${STDLIB}/install"
STAMP="${STDLIB}/install/.okapia-patches"
failures=0

expect ()                   # $1 = 0 or 1, $2 = what
{
    local out rc
    out="$("$SCRIPT" --check "$STDLIB" 2>&1)"; rc=$?
    [ "$rc" -ne 0 ] && rc=1
    if [ "$rc" != "$1" ]; then
        printf 'FAIL: %s (exit %s)\n%s\n' "$2" "$rc" "$out"
        failures=$((failures + 1))
    fi
    LAST="$out"
}

# This tree's stamp, with no git revision readable: what a copy without .git
# writes and checks
okapia_lib_stamp "$ROOT" "$STDLIB" > "$STAMP"
expect 0 "libraries built from this tree's patches pass"

# Revisions recorded where this side cannot read them
sed -E 's/^ (\.|libs\/.*)$/0123456789abcdef0123456789abcdef01234567 \1/' "$STAMP" > "${STAMP}.tmp" && mv "${STAMP}.tmp" "$STAMP"
expect 0 "a revision git cannot read here is taken as recorded"

# The case of 2026-12-13: built before a patch was added
{ echo 3371f7ce4b5b2b3fc0535ae1503b996df9f9c1a5; sed 1d "$STAMP"; } > "${STAMP}.tmp" && mv "${STAMP}.tmp" "$STAMP"
expect 1 "libraries built from other patches are refused"
case "$LAST" in
    *3371f7ce4b5b2b3fc0535ae1503b996df9f9c1a5*"$(sed -n 1p < <(okapia_lib_stamp "$ROOT" "$STDLIB"))"*) ;;
    *) printf 'FAIL: the refusal names both stamps\n%s\n' "$LAST"; failures=$((failures + 1)) ;;
esac

# Another reservation
okapia_lib_stamp "$ROOT" "$STDLIB" | sed 's/^kernel-max-size .*/kernel-max-size 4/' > "$STAMP"
expect 1 "libraries built with another KERNEL_MAX_SIZE are refused"

# One line more or less: an option added or dropped
{ okapia_lib_stamp "$ROOT" "$STDLIB"; echo "option SOMETHING_ELSE"; } > "$STAMP"
expect 1 "a stamp with a line more is refused"
okapia_lib_stamp "$ROOT" "$STDLIB" | sed '$d' > "$STAMP"
expect 1 "a stamp with a line less is refused"

# A revision this side can read, and another one recorded
if git -C "$STDLIB" init -q 2>/dev/null &&
   git -C "$STDLIB" -c user.name=check -c user.email=check@invalid commit -q --allow-empty -m stamp 2>/dev/null; then
    okapia_lib_stamp "$ROOT" "$STDLIB" > "$STAMP"
    expect 0 "a readable revision that matches passes"
    sed -E 's/^[0-9a-f]{40} \.$/0123456789abcdef0123456789abcdef01234567 ./' "$STAMP" > "${STAMP}.tmp" && mv "${STAMP}.tmp" "$STAMP"
    expect 1 "libraries built at another revision are refused"
else
    printf 'FAIL: git cannot make a repository in %s\n' "$STDLIB"; failures=$((failures + 1))
fi

# No stamp at all
rm -f "$STAMP"
expect 1 "libraries with no stamp are refused"

if [ "$failures" -ne 0 ]; then
    printf 'check_lib_stamp: %s failure(s)\n' "$failures"
    exit 1
fi
printf 'check_lib_stamp: OK\n'
