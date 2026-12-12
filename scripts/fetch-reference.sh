#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# Clone one reference repository on demand, shallow, into reference/.
# References are read-only study material: never build from them, never modify them.
# Run without arguments to list what is known and what is already local.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REF_DIR="${REPO_ROOT}/reference"

# name | url | sparse-exclude (space-separated top-level directories) | why you would want it
CATALOG='
bmc64|https://github.com/randyrossi/bmc64.git||Full emulator on bare-metal Circle. The closest architectural model: emulation loop, timing, audio, framebuffer, USB, SD config.
M5Tab-Macintosh|https://github.com/amcchord/M5Tab-Macintosh.git||Basilisk II on ESP32-P4. Dirty-tile video and SD flush strategy. READ ONLY: no declared licence, do not copy code.
macemu-jit|https://github.com/rcarmo/macemu-jit.git||68k->AArch64 JIT backend, and a test corpus usable without the JIT.
snow|https://github.com/twvd/snow.git||Macintosh II emulator and possible System 6 engine; compare its machine model and platform boundary with Mini vMac.
minivmac|https://github.com/minivmac/minivmac.git|extras|Compact Macintosh emulator and candidate System 6 engine; study its generated core and platform interface for a Circle port. Cloned without extras/ (ROMs and Apple disk images).
amiberry|https://github.com/BlitterStudio/amiberry.git||Upstream of the ARM/ARM64 JIT backend that macemu-jit imported.
infinite-mac|https://github.com/mihaip/infinite-mac.git|Images|Basilisk II and SheepShaver ported to WebAssembly, plus disk-image provisioning and a system-version catalogue. The other port facing the same constraints as ours (no threads, no SIGSEGV, no fixed mmap, no JIT): see docs/notes/research/infinite-mac.md. Its macemu fork is a submodule, cloned separately. Cloned without Images/ (hundreds of MB).
BlueSCSI-v2|https://github.com/BlueSCSI/BlueSCSI-v2.git||SCSI device emulation from disk images on an RP2040. The durability model Okapia targets, and a Macintosh image sanity check worth copying. GPLv3, same as us.
hfsutils|https://github.com/JotaRandom/hfsutils.git||HFS volume access (libhfs) and repair (hfsck), Robert Leslie 1996-1998, fork maintained by Pablo Lezaeta. GPLv2-or-later, so usable. libhfs scavenges a volume that was not unmounted cleanly, which is exactly the repair Okapia needs.
supermario|https://github.com/elliotnunn/supermario.git||Macintosh ROM sources (the SuperMario dump of 1994-02-09) plus Elliot Nunn'"'"'s buildable patchsets. What the Mac actually does, in StartMgr, HFS, ADB, ShutDownMgr and Color QuickDraw. NO LICENCE DECLARED, Apple code: read it to understand behaviour, never copy a line of it into Okapia.
quickdraw-1984|https://github.com/computerhistory/Historical-Source-Code-Quick-Draw-Repository.git||The original 1-bit QuickDraw (Bill Atkinson), as released by Apple through the Computer History Museum in 2010. The ancestor of supermario QuickDraw/Classic and of every name the Color QuickDraw hooks carry (BitBlt, RgnBlt, DrawSlab, StretchBits): read it for the design, not for what the Quadra ROM runs. Copyright Apple, non-commercial use only: never copy a line of it into Okapia.
executor|https://github.com/autc04/executor.git||Executor (ARDI), a clean-room reimplementation of the Macintosh Toolbox in C++, MIT licensed and so GPLv3-compatible. src/quickdraw/ is where code may legitimately come from when a routine is moved to native ARM.
pom68k|https://github.com/habib256/pom68k.git|scratchpad build-wasm|Hosted low-level 68k Macintosh emulator (Moira core, unpatched ROMs, real chips). Not an engine for us: read docs/BASILISK_ROM_NOTES.md (what the $067C ROM expects), its 80-bit softfloat FPU as an oracle for fpu_ieee, oracle/ (WinUAE differential fuzzing), its in-process AppleTalk. GPLv3; Moira MIT, softfloat GPLv2+. Cloned without scratchpad/ and build-wasm/.
emu68|https://github.com/michalsc/Emu68.git||The 68k to AArch64 JIT built for AArch64 from the start (Michal Schulz, MPL-2.0), bare metal on a Raspberry Pi. Read for how it pins 68k registers in AArch64 registers across blocks, its block cache and its interrupts: see docs/notes/research/emu68.md. Not an engine for us as it stands (big-endian, guest address is host address, doubles for the FPU).
dolphin|https://github.com/dolphin-emu/dolphin.git|Data Externals Languages Tools|GameCube and Wii emulator (GPLv2+): Source/Core/Core/PowerPC/JitArm64/ is a mature PowerPC 750 to AArch64 translator. Read for its register cache, CR and FPRF handling, block linking, invalidation on icbi and fast memory: docs/notes/research/jit-ppc.md, Phase 1. The guest is a Gekko (750 plus paired singles), not a Power Macintosh. Cloned without Data/, Externals/, Languages/ and Tools/.
dingusppc|https://github.com/dingusdev/dingusppc.git||Power Macintosh emulator (GPLv3) with its own PowerPC interpreter and Old and New World machines. A second reading of the FPU and FPSCR semantics of the PowerPC, and of what the Macintosh ROMs and hardware expect, beside kpx_cpu.
pearpc|https://github.com/sebastianbiallas/pearpc.git||PowerPC platform emulator that runs Mac OS, with PowerPC to x86 and, in this fork, AArch64 translators (src/cpu/cpu_jitc_aarch64/, 18,700 lines, 2026). Its older files are GPLv2-or-later, the AArch64 translator GPL-2.0 ONLY (jitc.h:8-10): ideas from it, never code and a flag liveness analysis (ppc_liveness.h). The closest design to ours: a translator built around Mac OS workloads. Read for its register mapping, CR and XER handling, the MMU path and AltiVec.
cemu|https://github.com/cemu-project/Cemu.git|bin dependencies|Wii U emulator (MPL-2.0): src/Cafe/HW/Espresso/Recompiler/ translates PowerPC (Espresso, a 750 descendant) through an intermediate form with a register allocator, to x86-64 and AArch64. Read for the intermediate form and the allocator. Cloned without bin/ and dependencies/.
qemu|https://gitlab.com/qemu-project/qemu.git|roms pc-bios tests docs subprojects|QEMU (GPLv2, some files GPLv2+): TCG, a translator with no interpreter beside it, target/ppc/ for the PowerPC front end and tcg/aarch64/ for the back end. Read for how it finds code that changed (per-page, TB invalidation in accel/tcg/tb-maint.c), its translation-block chaining and its softmmu fast path. Cloned without roms/, pc-bios/, tests/, docs/ and subprojects/.
mame|https://github.com/mamedev/mame.git|3rdparty hash artwork bgfx docs ini keymaps language plugins samples web regtests src/mame src/lib src/tools src/osd src/devices/bus src/devices/machine src/devices/sound src/devices/video src/devices/imagedev|MAME (GPLv2+, most cores BSD-3): src/devices/cpu/powerpc/ppcdrc.cpp, the PowerPC front end of its universal recompiler (src/devices/cpu/drc*.cpp, uml.cpp, the AArch64 back end drcbearm64.cpp). Read for its code validation at block entry and its cache of compiled blocks. Cloned without the drivers and most devices.
xenia|https://github.com/xenia-project/xenia.git|third_party assets docs|Xbox 360 emulator (BSD-3): src/xenia/cpu/ translates the Xenon PowerPC through an HIR with optimisation passes, to x86-64. Read for its passes (constant propagation, dead code, context promotion) and its handling of code that changes. Cloned without third_party/, assets/ and docs/.
box64|https://github.com/ptitSeb/box64.git|tests docs|x86-64 on AArch64 (MIT), a dynamic recompiler built for small ARM boards: src/dynarec/. Read for how it detects self-modifying code (protected pages, hot pages, block hashes), its block cache, and what it does on an A72. Cloned without tests/ and docs/.
fex|https://github.com/FEX-Emu/FEX.git|External unittests docs Data|FEX (MIT): x86 and x86-64 on AArch64 through an IR, with a code cache and self-modifying code detection by page protection. Read for its SMC handling, its block linking and its IR passes. Cloned without External/, unittests/, docs/ and Data/.
'

list() {
    printf 'Reference repositories (cloned on demand)\n\n'
    while IFS='|' read -r name url exclude why; do
        [ -n "${name:-}" ] || continue
        if [ -d "${REF_DIR}/${name}/.git" ]; then status="local"; else status="-"; fi
        printf '  %-18s %-7s %s\n' "$name" "$status" "$why"
    done <<< "$(printf '%s' "$CATALOG" | grep -v '^$')"
    printf '\nUsage: %s <name>\n' "$(basename "$0")"
}

[ $# -eq 1 ] || { list; exit 0; }

want="$1"
entry="$(printf '%s' "$CATALOG" | grep "^${want}|" || true)"
[ -n "$entry" ] || { printf 'Unknown reference: %s\n\n' "$want" >&2; list >&2; exit 1; }

IFS='|' read -r name url exclude why <<< "$entry"
dest="${REF_DIR}/${name}"

if [ -d "${dest}/.git" ]; then
    printf '%s already present at %s\n' "$name" "$dest"
    exit 0
fi

mkdir -p "$REF_DIR"
printf 'Cloning %s\n  %s\n' "$name" "$why"

if [ -n "$exclude" ]; then
    git clone --depth 1 --filter=blob:none --sparse "$url" "$dest"
    # exclude is a space-separated list of top-level directories.
    patterns=('/*')
    for dir in $exclude; do patterns+=("!/${dir}/"); done
    git -C "$dest" sparse-checkout set --no-cone "${patterns[@]}"
else
    git clone --depth 1 "$url" "$dest"
fi

# infinite-mac keeps the interesting half — the emulators themselves — in a
# submodule, and it is a fork of the same upstream as external/macemu, so the
# whole port reads as one diff against the common base. Cloning the site without
# it would leave nothing to study.
if [ "$name" = "infinite-mac" ]; then
    printf 'Cloning its macemu fork (the port itself)\n'
    git clone --depth 50 -b infinite-mac-kanjitalk755 \
        https://github.com/mihaip/macemu "${dest}/macemu"
    git -C "${dest}/macemu" remote add ours "${REPO_ROOT}/external/macemu"
    git -C "${dest}/macemu" fetch --quiet ours --depth 200
    printf 'Common base with ours: %s\n' \
        "$(git -C "${dest}/macemu" merge-base HEAD ours/master)"
fi

printf 'Done: %s (%s)\n' "$dest" "$(du -sh "$dest" | cut -f1)"
