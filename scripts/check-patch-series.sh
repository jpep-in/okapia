#!/usr/bin/env bash
# Check that a patch series is clean: no patch removes or rewrites a line that an
# earlier patch of the same series added.
#   usage: check-patch-series.sh [patches/<submodule> ...]    (default: every set)
#
# The rule is in docs/contributing/build.md#patches: a correction goes into the
# patch that wrote the line, an extension goes on lines of its own, so that each
# patch reads as its final state and can be sent upstream as it stands.
#
# How: the files the series touches are taken at the submodule's pin (the commit
# the superproject records, nested submodules followed) into a scratch repository,
# the patches are committed one by one on top, and every line a patch removes is
# blamed on that patch's parent. A line that comes from an earlier patch rather
# than from the pin is a violation; each one is reported with the patch that wrote
# it. Neither external/ nor the work tree is touched, and the submodule need not be
# checked out: its objects are enough (a worktree reads the main checkout's).
#
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

sets=("$@")
if [ "${#sets[@]}" -eq 0 ]; then
    for d in "${REPO_ROOT}"/patches/*/; do
        [ -d "${d}" ] && sets+=("${d%/}")
    done
fi

SCRATCH="$(mktemp -d)"
trap 'rm -rf "${SCRATCH}"' EXIT

# The object store of a submodule: its own checkout when it has one, otherwise the
# superproject's modules/ directory (a worktree, or a submodule not initialised).
module_gitdir() {
    local sub="$1" top
    top="$(git -C "${REPO_ROOT}/external/${sub}" rev-parse --show-toplevel 2>/dev/null || true)"
    if [ -n "${top}" ] && [ "$(cd "${top}" && pwd -P)" = "$(cd "${REPO_ROOT}/external/${sub}" && pwd -P)" ]; then
        git -C "${REPO_ROOT}/external/${sub}" rev-parse --absolute-git-dir
        return
    fi
    local common
    common="$(cd "${REPO_ROOT}" && cd "$(git rev-parse --git-common-dir)" && pwd)"
    echo "${common}/modules/external/${sub}"
}

# Write <path> as it is at <rev> of <gitdir> to <out>; follow a nested submodule
# when <path> lies under one. Answers 1 when the file does not exist at <rev>.
show_at() {
    local gitdir="$1" rev="$2" path="$3" out="$4"
    if git --git-dir="${gitdir}" cat-file -e "${rev}:${path}" 2>/dev/null; then
        git --git-dir="${gitdir}" show "${rev}:${path}" > "${out}"
        case "$(git --git-dir="${gitdir}" ls-tree "${rev}" -- "${path}")" in
            100755*) chmod +x "${out}" ;;
        esac
        return 0
    fi
    local prefix="${path%/*}" entry
    while [ "${prefix}" != "${path}" ] && [ -n "${prefix}" ]; do
        entry="$(git --git-dir="${gitdir}" ls-tree "${rev}" -- "${prefix}" 2>/dev/null || true)"
        if [ "${entry#160000 commit }" != "${entry}" ]; then
            local sha="${entry#160000 commit }"
            sha="${sha%%[[:space:]]*}"
            [ -d "${gitdir}/modules/${prefix}" ] || return 1
            show_at "${gitdir}/modules/${prefix}" "${sha}" "${path#"${prefix}"/}" "${out}"
            return
        fi
        [ "${prefix%/*}" = "${prefix}" ] && break
        prefix="${prefix%/*}"
    done
    return 1
}

violations=0
for set in "${sets[@]}"; do
    if [ ! -d "${set}" ]; then
        echo "  NO SET           ${set}" >&2
        exit 1
    fi
    set="$(cd "${set}" && pwd)"         # git -C below: no relative path survives it
    sub="$(basename "${set}")"
    series=()
    for patch in "${set}"/*.patch; do
        [ -e "${patch}" ] && series+=("${patch}")
    done
    [ "${#series[@]}" -gt 0 ] || continue

    pin="$(git -C "${REPO_ROOT}" ls-tree HEAD "external/${sub}" | awk '$2 == "commit" { print $3 }')"
    if [ -z "${pin}" ]; then
        echo "  NO SUBMODULE     external/${sub} for ${set}" >&2
        exit 1
    fi
    gitdir="$(module_gitdir "${sub}")"
    if ! git --git-dir="${gitdir}" cat-file -e "${pin}^{commit}" 2>/dev/null; then
        echo "  NO OBJECTS       ${pin} of external/${sub} (run scripts/bootstrap.sh)" >&2
        exit 1
    fi

    repo="${SCRATCH}/${sub}"
    mkdir -p "${repo}"
    git -C "${repo}" init -q
    git -C "${repo}" config user.name check-patch-series
    git -C "${repo}" config user.email check-patch-series@localhost
    git -C "${repo}" config core.autocrlf false
    while read -r file; do
        mkdir -p "${repo}/$(dirname "${file}")"
        show_at "${gitdir}" "${pin}" "${file}" "${repo}/${file}" || rm -f "${repo}/${file}"
    done < <(sed -n 's|^diff --git a/\([^ ]*\) b/.*|\1|p' "${series[@]}" | sort -u)
    git -C "${repo}" add -A
    git -C "${repo}" commit -q --allow-empty -m "pin ${pin}"
    base="$(git -C "${repo}" rev-parse HEAD)"

    for patch in "${series[@]}"; do
        if ! git -C "${repo}" apply --index --whitespace=nowarn "${patch}"; then
            echo "  DOES NOT APPLY   ${sub}/$(basename "${patch}") on the patches before it" >&2
            exit 1
        fi
        git -C "${repo}" commit -q --allow-empty -m "$(basename "${patch}" .patch)"
    done

    # Every removed line, blamed on the parent of the patch that removes it.
    for commit in $(git -C "${repo}" rev-list --reverse "${base}..HEAD"); do
        name="$(git -C "${repo}" log -1 --format=%s "${commit}")"
        git -C "${repo}" diff -U0 --no-renames --no-ext-diff "${commit}^" "${commit}" |
        while IFS= read -r line; do
            case "${line}" in
                "--- a/"*) file="${line#--- a/}" ;;
                "--- /dev/null") file="" ;;
                "@@ -"*)
                    [ -n "${file}" ] || continue
                    range="${line#@@ -}"
                    range="${range%% *}"
                    start="${range%,*}"
                    count=1
                    [ "${range}" != "${start}" ] && count="${range#*,}"
                    [ "${count}" -gt 0 ] || continue
                    git -C "${repo}" blame -l -s -L "${start},+${count}" "${commit}^" -- "${file}" |
                    while IFS= read -r blamed; do
                        # A line from the pin blames on the root, a boundary: ^<sha>.
                        case "${blamed}" in "^"*) continue ;; esac
                        sha="${blamed%% *}"
                        rest="${blamed#* }"
                        echo "${name} rewrites $(git -C "${repo}" log -1 --format=%s "${sha}") ${file}:${rest}"
                    done
                    ;;
            esac
        done
    done > "${SCRATCH}/${sub}.violations"

    if [ -s "${SCRATCH}/${sub}.violations" ]; then
        n="$(wc -l < "${SCRATCH}/${sub}.violations" | tr -d ' ')"
        echo "  REWRITES         ${sub}: ${n} line(s) of earlier patches removed or rewritten" >&2
        sed 's/^/    /' "${SCRATCH}/${sub}.violations" >&2
        violations=$((violations + n))
    else
        echo "  clean            ${sub}: ${#series[@]} patch(es)"
    fi
done

if [ "${violations}" -gt 0 ]; then
    echo "A correction goes into the patch that wrote the line; an extension goes on lines" >&2
    echo "of its own (docs/contributing/build.md#patches)." >&2
    exit 1
fi
