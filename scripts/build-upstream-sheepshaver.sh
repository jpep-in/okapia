#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# Build SheepShaver as kanjitalk755 ships it, for the comparisons in
# docs/contributing/benchmarks.md (tools/speedorun/bench.sh, sheepshaver-up):
# the pinned commit of external/macemu (git archive, without the patches
# bootstrap.sh applied to the working tree), built by its own Xcode project
# for arm64, Release. SDL2 and the other libraries come from MACEMU_DEPS
# (default ~/github-repositories/macemu-deps, as build-native-basilisk.sh).
#   usage: build-upstream-sheepshaver.sh <name>
#   result: build/native/<name>/SheepShaver.app, SDL2.framework inside
set -euo pipefail
REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEPS="${MACEMU_DEPS:-$HOME/github-repositories/macemu-deps}"
NAME="${1:?usage: build-upstream-sheepshaver.sh <name>}"
OUT="$REPO_ROOT/build/native/$NAME"
SRC="$OUT/macemu"
[[ ! -e "$OUT" ]] || { echo "$OUT exists: pick a new name" >&2; exit 1; }
[[ -d "$DEPS/Frameworks/SDL2.framework" ]] || { echo "No SDL2.framework in $DEPS/Frameworks (set MACEMU_DEPS)" >&2; exit 1; }
mkdir -p "$SRC"
git -C "$REPO_ROOT/external/macemu" archive HEAD | tar -x -C "$SRC"
git -C "$REPO_ROOT/external/macemu" rev-parse HEAD > "$OUT/upstream-commit"
# The project's own deployment target (10.13) no longer links on current Xcode;
# its SDL2 copy phase looks in /Library/Frameworks, so the framework is copied below.
xcodebuild -project "$SRC/SheepShaver/src/MacOSX/SheepShaver_Xcode8.xcodeproj" -configuration Release \
    ARCHS=arm64 MACOSX_DEPLOYMENT_TARGET=12.0 CODE_SIGNING_ALLOWED=NO \
    SYMROOT="$OUT/xcode" OBJROOT="$OUT/xcode/obj" \
    OTHER_CFLAGS="-I$DEPS/Frameworks/SDL2.framework/Headers -I$DEPS/include -F$DEPS/Frameworks" \
    OTHER_CPLUSPLUSFLAGS="-I$DEPS/Frameworks/SDL2.framework/Headers -I$DEPS/include -F$DEPS/Frameworks" \
    FRAMEWORK_SEARCH_PATHS="$DEPS/Frameworks" LIBRARY_SEARCH_PATHS="$DEPS/lib" \
    LD_RUNPATH_SEARCH_PATHS="@executable_path/../Frameworks" > "$OUT/xcodebuild.log" 2>&1 || rc=$?
if [[ ${rc:-0} != 0 ]] && ! { grep -q '^(1 failure)' "$OUT/xcodebuild.log" &&
                            grep -q 'Copy .*SDL2.framework /Library/Frameworks' "$OUT/xcodebuild.log"; }; then
    echo "xcodebuild failed: $OUT/xcodebuild.log" >&2; tail -20 "$OUT/xcodebuild.log" >&2; exit 1
fi
APP="$(find "$OUT/xcode" -name SheepShaver.app -maxdepth 3 -type d | head -1)"
[[ -n "$APP" && -x "$APP/Contents/MacOS/SheepShaver" ]] || { echo "no SheepShaver.app under $OUT/xcode" >&2; exit 1; }
# the failed copy phase leaves a partial framework behind
mkdir -p "$APP/Contents/Frameworks"
[[ ! -e "$APP/Contents/Frameworks/SDL2.framework" ]] || rm -r "$APP/Contents/Frameworks/SDL2.framework"
cp -R "$DEPS/Frameworks/SDL2.framework" "$APP/Contents/Frameworks/"
codesign --force --deep -s - "$APP"
cp -R "$APP" "$OUT/SheepShaver.app"
echo "$OUT/SheepShaver.app ($(cat "$OUT/upstream-commit"))"
