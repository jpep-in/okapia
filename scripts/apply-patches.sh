#!/usr/bin/env bash
# Apply Okapia's changes to the upstream submodules.
#   usage: apply-patches.sh [--check]
#
# The contributor guide says never to edit external/ by hand. This is how the exceptions
# get in: patches/<submodule>/*.patch, applied to external/<submodule> — macemu,
# circle-stdlib, macemu-jit and embench-iot so far — each minimal, each explaining itself in its own
# header, each a candidate to send upstream.
#
# Idempotent on purpose — bootstrap runs it, and so does anyone who is not sure.
# A patch already applied is reported and skipped, never applied twice. A series
# may stack: a later patch may change the lines an earlier one changed or stands
# beside, so which are in is asked of the series, not of each patch alone (below).
#
# --check applies nothing and answers with its exit status, which is what a
# build rule wants: a kernel compiled against an unpatched tree would fail in
# ways that point nowhere near the cause.
#
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CHECK_ONLY=0
[ "${1:-}" = "--check" ] && CHECK_ONLY=1

missing=0
found=0
SCRATCH="$(mktemp -d)"
trap 'rm -rf "${SCRATCH}"' EXIT
for set in "${REPO_ROOT}"/patches/*/; do
    [ -d "${set}" ] || continue
    submodule="$(basename "${set}")"
    TARGET="${REPO_ROOT}/external/${submodule}"
    if [ ! -d "${TARGET}" ]; then
        echo "  NO SUBMODULE     external/${submodule} for patches/${submodule}" >&2
        exit 1
    fi

    series=()
    for patch in "${set}"*.patch; do
        [ -e "${patch}" ] && series+=("${patch}")
    done
    [ "${#series[@]}" -gt 0 ] || continue
    found=1

    # Already in? git says so by accepting a patch in reverse, which is cheaper and
    # more honest than a marker of our own. Taken off in reverse order, as a stack,
    # from a scratch copy of the files the series touches, where git apply works as
    # patch does (no repository there), nested submodules' files included: the work
    # tree is not touched.
    copy="${SCRATCH}/${submodule}"
    mkdir -p "${copy}"
    while read -r file; do
        if [ -e "${TARGET}/${file}" ]; then
            mkdir -p "${copy}/$(dirname "${file}")"
            cp "${TARGET}/${file}" "${copy}/${file}"
        fi
    done < <(sed -n 's|^diff --git a/\([^ ]*\) b/.*|\1|p' "${series[@]}" | sort -u)
    applied=()
    for (( i = ${#series[@]} - 1; i >= 0; i-- )); do
        if (cd "${copy}" && git apply --reverse "${series[i]}") 2>/dev/null; then
            applied[i]=1
        else
            applied[i]=0
        fi
    done

    for (( i = 0; i < ${#series[@]}; i++ )); do
        patch="${series[i]}"
        name="${submodule}/$(basename "${patch}")"

        if [ "${applied[i]}" -eq 1 ]; then
            [ "${CHECK_ONLY}" -eq 1 ] || echo "  already applied  ${name}"
            continue
        fi

        if [ "${CHECK_ONLY}" -eq 1 ]; then
            echo "  NOT applied      ${name}"
            missing=$((missing + 1))
            continue
        fi

        if ! git -C "${TARGET}" apply --check "${patch}" 2>/dev/null; then
            echo "  REFUSED          ${name}" >&2
            echo "The submodule has moved under this patch. Rebase it against the" >&2
            echo "pinned commit rather than forcing it in." >&2
            exit 1
        fi

        git -C "${TARGET}" apply "${patch}"
        echo "  applied          ${name}"
    done
done

if [ "${found}" -eq 0 ]; then
    echo "No patches to apply."
    exit 0
fi

if [ "${CHECK_ONLY}" -eq 1 ]; then
    if [ "${missing}" -gt 0 ]; then
        echo "${missing} patch(es) missing. Run scripts/apply-patches.sh." >&2
        exit 1
    fi
    echo "All patches are in."
fi
