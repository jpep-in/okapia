#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
#
# check-wraps.sh NM OBJECT...
#
# Each engine is partially linked with --wrap options (src/kernel/Makefile,
# ENGINE_WRAPS). A wrapped call whose __wrap_ function the same half does not
# define stays undefined in it, and the final link binds it to the other
# engine's wrapper: one engine's I/O run through the other's code, with no
# error anywhere. Refuse that link instead.
set -euo pipefail

NM="$1"; shift
status=0
for object in "$@"; do
    wanted="$("${NM}" -u "${object}" | awk '$2 ~ /^__wrap_/ { print $2 }' | sort -u)"
    defined="$("${NM}" --defined-only "${object}" | awk '$3 ~ /^__wrap_/ { print $3 }' | sort -u)"
    missing="$(comm -23 <(printf '%s\n' "${wanted}") <(printf '%s\n' "${defined}") | sed '/^$/d')"
    if [ -n "${missing}" ]; then
        echo "${object} calls wrappers it does not define:" >&2
        echo "${missing}" | sed 's/^/  /' >&2
        status=1
    fi
done
exit "${status}"
