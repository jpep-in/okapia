#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# Report how far the pinned submodules lag behind upstream. Read-only: fetches,
# never checks out, never commits. The one script that needs the network.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

report() {
    local path="$1"
    # A submodule's .git is a file (gitdir: ...), not a directory
    [ -e "${REPO_ROOT}/${path}/.git" ] || { printf '\n%s\n  not initialised\n' "$path"; return 0; }
    cd "${REPO_ROOT}/${path}"

    local pinned date subject behind tag branch
    pinned="$(git rev-parse HEAD)"
    date="$(git log -1 --format=%cd --date=short)"
    subject="$(git log -1 --format=%s | cut -c1-60)"
    tag="$(git describe --tags --exact-match 2>/dev/null || echo '-')"

    # The branch upstream publishes on (master, main, ...), asked of the remote
    branch="$(git ls-remote --symref origin HEAD 2>/dev/null | sed -n 's|^ref: refs/heads/\(.*\)\tHEAD$|\1|p')"
    [ -n "$branch" ] || { printf '\n%s\n  no default branch upstream (offline?)\n' "$path"; return 0; }
    git fetch --quiet --tags origin "$branch" 2>/dev/null || { printf '\n%s\n  fetch failed\n' "$path"; return 0; }
    behind="$(git rev-list --count "HEAD..origin/${branch}")"

    printf '\n%s\n' "$path"
    printf '  pinned   %s  %s  %s\n' "${pinned:0:12}" "$date" "$tag"
    printf '  subject  %s\n' "$subject"
    if [ "$behind" -eq 0 ]; then
        printf '  status   up to date\n'
    else
        printf '  status   %s commit(s) behind origin/%s\n' "$behind" "$branch"
        git log -8 --format='    %h %cd %s' --date=short "HEAD..origin/${branch}" | cut -c1-100
        if [ "$behind" -gt 8 ]; then
            printf '    ... and %s more\n' "$((behind - 8))"
        fi
    fi
}

# Every submodule .gitmodules declares, in its order
while read -r _ path; do
    (report "$path")
done < <(git -C "$REPO_ROOT" config -f .gitmodules --get-regexp '^submodule\..*\.path$')

cat <<'NOTE'

To move a pin: cd into the submodule, git checkout <tag-or-sha>, then commit the
submodule change in the parent repo. Never `git submodule update --remote` blind.
Validation required before committing a pin change: see docs/contributing/build.md.
NOTE
