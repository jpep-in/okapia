#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# What circle-stdlib's libraries are built from, and whether the ones a kernel
# is about to link were built from this tree's.
#   lib-stamp.sh --check <circle-stdlib>   silent when they were; says why and fails when not
# Sourced by build-libs.sh, which builds with these settings and writes the
# stamp into install/.okapia-patches, which travels with the target.
#
# A kernel links whatever libraries Config.mk names, and nothing in the link
# can tell what they were built from. On 2026-12-13 a Pi 4 kernel linked a
# FatFs built before patches/circle-stdlib/0003 against fastseek_circle.cpp
# compiled after it: f_lseek(CREATE_LINKMAP) became a plain seek to 4 GiB - 1,
# every file of 1 MB or more read as 0 bytes from its open, and a writable one
# would have grown to 4 GiB (docs/topics/storage.md, Pitfalls). The libraries
# came from a copy of the tree that had never been through build-libs.sh.

# The hole Circle reserves between the load address and the stacks, in MB. Not a
# hardware limit (memorymap.h); circle-stdlib's default is 4 and Circle's own is
# 2. The check is on _end, bss included, and it is a halt before any log exists
# (sysinit.cpp), so it is set with room to spare: the 68k JIT alone adds 1.6 MB
# of text and 4.9 MB of tables (docs/notes/research/jit-68k.md).
KERNEL_MAX_SIZE_MB=16

# Circle's multi-core support, on every target: the compositor runs on core 1
# (BoardWorker*, hal_circle.cpp; docs/project/architecture.md#multicore). It
# makes CSpinLock a real lock and reserves a stack per core, so it is compiled
# into Circle and newlib alike and goes into the stamp below.
CIRCLE_OPTIONS=(ARM_ALLOW_MULTI_CORE)

# What the libraries were built from: the patches in patches/circle-stdlib and
# the revision of every tree that goes into them. A patch added since — the
# _lseek fix was one, fast seek another — would otherwise be missing from a
# board's libraries without a word, because the source tree says "applied"
# either way; and after a pin moves, Circle's objects, which track no headers,
# would link last version's code against this version's classes.
okapia_lib_stamp ()         # $1 = repository root, $2 = circle-stdlib
{
    local tree
    cat "${1}"/patches/circle-stdlib/*.patch 2>/dev/null | shasum | cut -d' ' -f1
    # The reservation is compiled into newlib and Circle alike.
    printf 'kernel-max-size %s\n' "$KERNEL_MAX_SIZE_MB"
    printf 'option %s\n' "${CIRCLE_OPTIONS[@]}"
    for tree in . libs/circle libs/circle-newlib libs/circle/addon/wlan/hostap; do
        printf '%s %s\n' "$(git -C "${2}/${tree}" rev-parse HEAD 2>/dev/null)" "$tree"
    done
}

# 0 when <circle-stdlib>/install/.okapia-patches is this tree's stamp. A
# revision git cannot read here (a copy of the tree without .git) is taken as
# it was recorded: there is nothing to compare it with, and the patches, the
# reservation and the options are still compared.
okapia_lib_check ()         # $1 = repository root, $2 = circle-stdlib
{
    local recorded="${2}/install/.okapia-patches" diff
    if [ ! -f "$recorded" ]; then
        printf '%s has no stamp: its libraries were not built by scripts/build-libs.sh,\n' "$2" >&2
        printf 'so nothing says what they were built from.\n' >&2
        return 1
    fi
    # The first line that differs, as "recorded<TAB>this tree", or nothing
    diff="$(paste -d '\t' "$recorded" <(okapia_lib_stamp "$1" "$2") | awk -F '\t' '
        { w = $2; if (w ~ /^ / && $1 != "" && substr($1, index($1, " ")) == w) w = $1 }
        w != $1 { print $1 "\t" w; exit }')"
    [ -z "$diff" ] && return 0
    printf '%s was built from other sources or settings than this tree:\n' "$2" >&2
    printf '  install/.okapia-patches: %s\n' "${diff%%$'\t'*}" >&2
    printf '  this tree:               %s\n' "${diff#*$'\t'}" >&2
    return 1
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    set -euo pipefail
    REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
    [ "${1:-}" = --check ] && [ -n "${2:-}" ] || { sed -n '6p' "$0" | sed 's/^# //' >&2; exit 2; }
    okapia_lib_check "$REPO_ROOT" "$2" || {
        printf 'A kernel linked against these libraries is not the code this tree reads.\n' >&2
        printf 'Rebuild them: scripts/build-libs.sh <target>\n' >&2
        exit 1
    }
fi
