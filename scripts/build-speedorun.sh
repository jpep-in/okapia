#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# Build speedorun (tools/speedorun) with Retro68 for the 68k and the PowerPC
# and join the two into one fat application, build/speedorun/speedorun.bin
# (MacBinary), its dialog hook, build/speedorun/speedorun-hook.bin (an INIT,
# tools/speedorun/hook.s), and build/speedorun/nometal.dylib, which bench.sh loads into the
# upstream emulators (tools/speedorun/nometal.c). With an image, also copy it into that volume's Startup Items,
# the hook into Extensions and Speedometer beside it at the root (SPEEDOMETER: a MacBinary of
# "Speedometer 4.02"; MACHINE_RECORDS: one of "Machine Records", optional).
#   usage: build-speedorun.sh [image] [-- cflags...]
#   build-speedorun.sh -- -DNO_SHUTDOWN     stay up at the end
# RETRO68 is the directory that holds a toolchain/ with the PowerPC
# (default ~/github-repositories/Retro68-build-ppc), as for build-okapiabench.sh.
set -euo pipefail
REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RETRO68="${RETRO68:-$HOME/github-repositories/Retro68-build-ppc}"
TC="$RETRO68/toolchain"
OUT="$REPO_ROOT/build/speedorun"
IMAGE=""
if [[ $# -gt 0 && "$1" != "--" ]]; then IMAGE="$1"; shift; fi
[[ $# -gt 0 && "$1" == "--" ]] && shift
CFLAGS="$*"
# The dialog hook (tools/speedorun/hook.s): an INIT, "speedorun hook", for
# System Folder:Extensions; 68k code, which the patched traps run on a PowerPC too.
mkdir -p "$OUT/hook"
"$TC/bin/m68k-apple-macos-as" -m68020 -o "$OUT/hook/hook.o" "$REPO_ROOT/tools/speedorun/hook.s"
"$TC/bin/m68k-apple-macos-objcopy" -O binary -j .text "$OUT/hook/hook.o" "$OUT/hook/hook.bin"
python3 -I - "$OUT/hook/hook.bin" > "$OUT/hook/hook.r" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
print('data \'INIT\' (128, "speedorun hook", sysHeap, locked) {')
for i in range(0, len(b), 32):
    print('\t$"' + b[i:i + 32].hex().upper() + '"')
print('};')
PY
"$TC/bin/Rez" "$OUT/hook/hook.r" -t INIT -c SpRn -o "$OUT/speedorun-hook.bin"
for arch in 68k ppc; do
    case $arch in
        68k) tcf="$TC/m68k-apple-macos/cmake/retro68.toolchain.cmake" ;;
        ppc) tcf="$TC/powerpc-apple-macos/cmake/retroppc.toolchain.cmake" ;;
    esac
    [[ -f "$tcf" ]] || { echo "Retro68 for $arch not found: $tcf (set RETRO68)" >&2; exit 1; }
    dir="$OUT/$arch"
    if [[ -f "$dir/.cflags" && "$(cat "$dir/.cflags")" != "$CFLAGS" ]]; then rm -rf "$dir"; fi
    mkdir -p "$dir"
    printf '%s' "$CFLAGS" > "$dir/.cflags"
    cmake -S "$REPO_ROOT/tools/speedorun" -B "$dir" -DCMAKE_TOOLCHAIN_FILE="$tcf" \
          -DCMAKE_C_FLAGS="$CFLAGS" > /dev/null
    cmake --build "$dir" > /dev/null
done
"$TC/bin/Rez" "$REPO_ROOT/tools/speedorun/fat.r" -I"$TC/RIncludes" -I"$REPO_ROOT/tools/speedorun" \
    --copy "$OUT/68k/speedorun.code.bin" --data "$OUT/ppc/speedorun.pef" \
    -t APPL -c SpRn -o "$OUT/speedorun.bin"
echo "$OUT/speedorun.bin${CFLAGS:+ ($CFLAGS)}, $OUT/speedorun-hook.bin"
clang -O2 -dynamiclib -arch arm64 -framework Metal -o "$OUT/nometal.dylib" "$REPO_ROOT/tools/speedorun/nometal.c"
if [[ -n "$IMAGE" ]]; then
    # Never on a card an emulator is using (AGENTS.md, Data safety).
    BINDIR="$TC/bin"
    "$BINDIR/hmount" "$IMAGE" > /dev/null
    trap '"$BINDIR/humount" > /dev/null 2>&1 || true' EXIT
    "$BINDIR/hcopy" -m "$OUT/speedorun.bin" ":System Folder:Startup Items:"
    "$BINDIR/hcopy" -m "$OUT/speedorun-hook.bin" ":System Folder:Extensions:speedorun hook"
    [[ -n "${SPEEDOMETER:-}" ]] && "$BINDIR/hcopy" -m "$SPEEDOMETER" ":"
    [[ -n "${MACHINE_RECORDS:-}" ]] && "$BINDIR/hcopy" -m "$MACHINE_RECORDS" ":"
    echo "copied into $IMAGE"
fi
