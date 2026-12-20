#!/usr/bin/env bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# Headless regression run, then a verdict on what the run did to the volume.
#   usage: run-test.sh [seconds] [disk-image]
#
# With no image it tests qemu/sd.img as it stands. Given one — say
# qemu/sd-contents/boot71.img — it builds a throwaway card carrying that image
# as the boot disk, so a second System can be regression-tested without
# disturbing the card you actually use.
#
# OKAPIA_EXTRA_PREFS='jit true' adds those lines (\n separates them) to
# the throwaway card's preferences, creating the file for a standalone image.
#
# OKAPIA_ENGINE=powerpc starts a standalone image on the PowerPC engine: the
# ROM (OKAPIA_PPC_ROM, else qemu/sd-contents/ppc.rom) goes on the card as
# ppc.rom, with its romppc line and the volume's engine line. Add
# OKAPIA_EXTRA_PREFS='jitppc true' for the translator.
#
# The Mac must say it finished starting ("Macintosh idle", logged by both
# engines at the first call of the SynchIdleTime patch): a run that never
# booted proves nothing, and its verdict is INCONCLUSIVE. A System with no
# idle patch is said so, and judged without it.
#
# The run works on a copy of qemu/sd.img — not to look away from corruption, but
# to be able to see it. On the master image damage accumulates across runs and
# nothing is attributable; from a known-good copy, whatever fsck_hfs reports was
# caused by THIS run and this way of ending it. A copy that fails the check is
# kept, not deleted, so it can be examined.
#
# A timed run has nobody to shut the Mac down, so it ends in SIGKILL. Expect the
# volume to be dirty; that is a pulled plug, and Disk First Aid's job. What must
# NOT appear is structural damage — that would mean writes never reached the card.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SECONDS_TO_RUN="${1:-40}"
IMAGE="${2:-}"
KERNEL="${REPO_ROOT}/src/kernel/kernel8.img"
SD="${REPO_ROOT}/qemu/sd.img"

# shellcheck source=/dev/null
. "${REPO_ROOT}/scripts/env.sh"

# shellcheck source=/dev/null
. "${REPO_ROOT}/scripts/target.sh"
# QEMU's raspi3b puts the peripherals at 0x3F000000 and a Pi 4 kernel addresses
# 0xFE000000, so the wrong build does not fail — it goes quiet. Say so instead.
okapia_require_target "$REPO_ROOT" qemu "$(basename "$0")" || exit 1

[ -f "$KERNEL" ] || { echo "No kernel at $KERNEL — build it first." >&2; exit 1; }
[ -f "$SD" ]     || { echo "No SD card at $SD — run make-sd-image.sh." >&2; exit 1; }
# The structural check of an HFS standard volume (fsck_findings below).
make -s -C "${REPO_ROOT}/tests/host" hfs_check >/dev/null 2>&1 \
    || { echo "Cannot build tests/host/hfs_check: make -C tests/host hfs_check says why." >&2; exit 1; }

# hdiutil refuses an extensionless raw image ("image non reconnue"), so the copy
# lives in a temp directory under a name it will accept.
WORK="$(mktemp -d -t okapia)"
CARD="${WORK}/card.img"
LOG="$(mktemp -t okapia-serial)"
CARD_MOUNT="" ; IMAGE_DEV=""

cleanup() {
    [ -n "$IMAGE_DEV" ]  && hdiutil detach "$IMAGE_DEV" -quiet 2>/dev/null || true
    [ -n "$CARD_MOUNT" ] && hdiutil detach "$CARD_MOUNT" -quiet 2>/dev/null || true
}
trap cleanup EXIT

if [ -n "$IMAGE" ]; then
    [ -f "$IMAGE" ] || { echo "No such image: $IMAGE" >&2; exit 1; }
    # A card with no Okapia_Prefs falls back to /machd76.image, so the image
    # under test takes that name on the throwaway card. Renaming here rather
    # than writing preferences keeps the test from changing what it is testing.
    command -v mformat >/dev/null || { echo "mtools missing: brew install mtools" >&2; exit 1; }
    SIZE_MB=$(( ( $(stat -f%z "$IMAGE") / 1048576 ) + 32 ))
    POW=64; while [ "$POW" -lt "$SIZE_MB" ]; do POW=$(( POW * 2 )); done
    dd if=/dev/zero of="$CARD" bs=1m count="$POW" status=none
    mformat -i "$CARD" -F -v OKAPIA ::
    mcopy -i "$CARD" "$IMAGE" ::machd76.image
    mcopy -i "$CARD" "${REPO_ROOT}/qemu/sd-contents/okapia.rom" ::okapia.rom
    printf 'testing %s on a %s MB card\n' "$(basename "$IMAGE")" "$POW"
else
    cp "$SD" "$CARD"
fi
EXTRA_PREFS="${OKAPIA_EXTRA_PREFS:-}"
if [ "${OKAPIA_ENGINE:-68k}" = "powerpc" ]; then
    [ -n "$IMAGE" ] || { echo "OKAPIA_ENGINE=powerpc is for an image: qemu/sd.img says its own engine" >&2; exit 1; }
    PPC_ROM="${OKAPIA_PPC_ROM:-${REPO_ROOT}/qemu/sd-contents/ppc.rom}"
    [ -f "$PPC_ROM" ] || { echo "No PowerPC ROM at $PPC_ROM (OKAPIA_PPC_ROM)" >&2; exit 1; }
    mcopy -i "$CARD" "$PPC_ROM" ::ppc.rom
    EXTRA_PREFS="romppc /ppc.rom\nengine /machd76.image powerpc${EXTRA_PREFS:+\n$EXTRA_PREFS}"
fi
if [ -n "$EXTRA_PREFS" ]; then
    if [ -z "$IMAGE" ]; then
        mcopy -i "$CARD" ::Okapia_Prefs "${WORK}/prefs"
    fi
    printf '\n%b\n' "$EXTRA_PREFS" >> "${WORK}/prefs"
    mcopy -i "$CARD" -o "${WORK}/prefs" ::Okapia_Prefs
    printf 'preferences added to the card: %b\n' "$(printf '%s' "$EXTRA_PREFS" | sed 's/\\n/, /g')"
fi

qemu-system-aarch64 -M raspi3b -kernel "$KERNEL" -serial stdio -display none \
    -drive "file=${CARD},if=sd,format=raw,cache=writethrough" \
    -device usb-kbd -device usb-mouse -semihosting > "$LOG" 2>&1 &
QPID=$!

sleep "$SECONDS_TO_RUN"

# SIGKILL, not SIGTERM: SIGTERM lets QEMU flush its block devices, which is the
# gentle case and proves little. With cache=writethrough there should be nothing
# left to flush, so the harshest possible ending is also the honest test — this
# is the BlueSCSI property we want, a pulled plug that costs no structure.
kill -9 $QPID 2>/dev/null || true
wait $QPID 2>/dev/null || true

tr -d '\r' < "$LOG" > "${LOG}.txt" && mv "${LOG}.txt" "$LOG"
printf '\nserial log: %s (%s lines)\n' "$LOG" "$(wc -l < "$LOG" | tr -d ' ')"
grep -E "okapia-68k: running|okapia-ppc: running|okapia-video:|translator running" "$LOG" | tail -3 || true

# Did the Macintosh ever finish starting?
#
# The duration is deliberately not shortened when it does: killing an idle Mac
# is the gentle case, and this test exists for the harsh one. What matters is
# that a green verdict cannot come from a run that never booted — the byte count
# below already guards one half of that, and this guards the other, because a
# Mac can write its way through a boot it never completes. Both engines log the
# same line; a run without it is INCONCLUSIVE below.
BOOTED=no
if grep -q "Macintosh idle" "$LOG"; then
    BOOTED=yes
    printf 'boot      : the Mac reported itself idle, so it did finish starting\n'
elif grep -q "no idle patch" "$LOG"; then
    BOOTED=untimed
    printf 'boot      : this System has no idle patch, so the boot cannot be timed\n'
else
    printf 'boot      : WARNING, the Mac never reported itself idle in %s s\n' "$SECONDS_TO_RUN"
fi

# Which volume the Mac started from, straight from the kernel's own log.
BOOT_VOLUME="$(sed -n 's/.*Boot volume: \///p' "$LOG" | tail -1 | tr -d ' ')"

# --- did the guest write at all? ---
# Without this, a green verdict below could simply mean nothing was exercised.
# The volume and not the whole card: the kernel keeps okapia.log on the card
# too, so a card compared whole always shows writes, Mac or no Mac.
if [ -n "$IMAGE" ]; then
    CHANGED="?"
elif [ -n "$BOOT_VOLUME" ]; then
    CHANGED="$( { cmp -l <(mcopy -n -i "$SD" "::${BOOT_VOLUME}" -) \
                         <(mcopy -n -i "$CARD" "::${BOOT_VOLUME}" -) 2>/dev/null || true; } \
               | wc -l | tr -d ' ')"
else
    CHANGED="$( { cmp -l "$SD" "$CARD" 2>/dev/null || true; } | wc -l | tr -d ' ')"
fi
if [ "$CHANGED" = "?" ]; then
    printf '\nwrites    : not compared (card built for this test)\n'
elif [ "$CHANGED" = "0" ]; then
    printf '\nwrites    : NONE — the guest never wrote, the verdict below proves nothing\n'
else
    printf '\nwrites    : %s bytes changed %s\n' "$CHANGED" \
        "${BOOT_VOLUME:+in $BOOT_VOLUME}"
fi

if [ -n "$BOOT_VOLUME" ]; then
    printf 'volume    : %s (the one the Mac booted)\n' "$BOOT_VOLUME"
else
    printf 'volume    : not named in the log, falling back to the first *.image\n'
fi

# The volume's session bits: VOL_KIND (hfs or hfsplus) and VOL_FLAG in hex,
# HFS's drAtrb or the HFS+ header's attributes. The HFS+ header is found as
# hfs_volume_okapia.cpp's PlusVolumeHeader() finds it: behind the wrapper at
# drAlBlSt x 512 + drEmbedExtent.startBlock x drAlBlkSiz, or at 1024 when bare.
read_hex() { { dd if="$1" bs=1 skip="$2" count="$3" 2>/dev/null || true; } | xxd -p; }
volume_flag() {
    local sig base
    VOL_KIND="hfs"
    VOL_FLAG="$(read_hex "$1" 1034 2)"
    sig="$(read_hex "$1" 1024 2)"
    base=""
    if [ "$sig" = "4244" ] && [ "$(read_hex "$1" $((1024 + 0x7C)) 2)" = "482b" ]; then
        base=$(( 16#$(read_hex "$1" $((1024 + 0x1C)) 2) * 512
               + 16#$(read_hex "$1" $((1024 + 0x7E)) 2) * 16#$(read_hex "$1" $((1024 + 0x14)) 4) ))
    elif [ "$sig" = "482b" ]; then
        base=0
    fi
    if [ -n "$base" ] && [ "$(read_hex "$1" $((base + 1024)) 2)" = "482b" ]; then
        VOL_KIND="hfsplus"
        VOL_FLAG="$(read_hex "$1" $((base + 1024 + 4)) 4)"
    fi
}

# What a full check of the volume finds, one line per kind of finding:
# "bad: ...", "minor: ...", or "unchecked: ..." when nothing could check it. A
# full check finds things Mac OS leaves on a healthy volume too, so findings
# are judged against the same check of the volume as it was before the run.
#
# HFS standard goes to tests/host/hfs_check: on macOS 27.2.1 every full
# fsck_hfs of an HFS standard volume ends in a trap (SIGTRAP, status 133)
# before its first line, and until 2026-12-20 this script took the silence for
# "nothing found". HFS+, bare or in its wrapper, still goes to a full
# fsck_hfs -n, numbers in brackets dropped. Not -q: that only reads the clean
# flag ("QUICKCHECK ONLY") and passes a structure it never looked at.
#   $1 = image file
HFS_CHECK="${REPO_ROOT}/tests/host/hfs_check"
fsck_findings() {
    local OUT STATUS DEV
    volume_flag "$1"
    if [ "$VOL_KIND" = "hfs" ]; then
        OUT="$("$HFS_CHECK" "$1" 2>/dev/null)" && STATUS=0 || STATUS=$?
        if [ "$STATUS" -gt 3 ]; then
            echo "unchecked: hfs_check failed (status ${STATUS})"
        else
            printf '%s\n' "$OUT" | sed '/^$/d' | sort -u
        fi
        return 0
    fi
    # Without the explicit raw class hdiutil answers "image non reconnue": a
    # bare volume has no header for it to sniff.
    DEV="$(hdiutil attach -nomount -readonly -imagekey diskimage-class=CRawDiskImage \
        "$1" 2>/dev/null | head -1 | awk '{print $1}')" || DEV=""
    if [ -z "$DEV" ]; then
        echo "unchecked: hdiutil could not attach the image"
        return 0
    fi
    OUT="$(fsck_hfs -n -d "$DEV" 2>&1)" && STATUS=0 || STATUS=$?
    hdiutil detach "$DEV" -quiet 2>/dev/null || true
    if [ "$STATUS" -ge 128 ]; then
        echo "unchecked: fsck_hfs stopped by signal $((STATUS - 128))"
        return 0
    fi
    printf '%s\n' "$OUT" \
        | grep -E '^   |^	invalid MDB' | grep -vE 'Executing fsck_hfs|The volume name is|Verify Status|^ +\(|^ +CBTStat' \
        | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//' -e 's/ (node = [0-9]*)$//' | sort -u \
        | while IFS= read -r LINE; do
              if printf '%s\n' "$LINE" | grep -qE "$MINOR_FINDINGS"; then
                  echo "minor: $LINE"
              else
                  echo "bad: $LINE"
              fi
          done || true
}

# Said, and not counted as damage. The MDB's file and folder counts: fsck_hfs
# calls them a minor repair, libhfs's scavenge does not recount them, and
# nothing is read through them. A freed B-tree node not erased and non-zero
# reserved catalog fields: what Mac OS itself leaves on a healthy volume.
MINOR_FINDINGS='^(Master Directory Block needs minor repair|invalid MDB (drNmRtDirs|drFilCnt|drDirCnt|drNmFls)|Unused node is not erased|Reserved fields in the catalog record have incorrect data)$'
# Never the next catalog ID: a stale drNxtCNID is the next file created with an
# ID already taken, and the scavenge sets it right on a volume left at 0000 or,
# since patches/hfsutils/0001, at 0900.


# The baseline, from the volume before the run: the image given, or the boot
# volume on the master card (read only, through a copy for the latter).
BASELINE=""
baseline_findings() {
    local SRC=""
    if [ -n "$IMAGE" ]; then
        SRC="$IMAGE"
    elif [ -n "$BOOT_VOLUME" ]; then
        SRC="${WORK}/before.img"
        mcopy -n -i "$SD" "::${BOOT_VOLUME}" "$SRC" 2>/dev/null || return 0
    else
        return 0
    fi
    BASELINE="$(fsck_findings "$SRC")"
}
baseline_findings
if [ -n "$BASELINE" ]; then
    printf 'before    : the check finds on the volume as it was: %s\n' "$(printf '%s' "$BASELINE" | paste -sd ';' -)"
fi

# A small helper: report the volume state on the card as it stands.
#   $1 = label
# Sets VOL_FLAG, VOL_INUSE ("yes", "bit11": bit 8 set and bit 11 too, or "no"), VOL_FSCK ("ok" / "minor" / "bad" / "?",
# not checked) and VOL_NEW, what the check finds that it did not find before the run.
inspect_card() {
    VOL_FLAG="?" ; VOL_FSCK="?" ; VOL_INUSE="?" ; VOL_NEW=""

    # A mount point of our own, never /Volumes/OKAPIA: every Okapia card is
    # called OKAPIA, so with a real one plugged in the test card mounts as
    # "OKAPIA 1" and a hard-coded path inspects somebody's actual Macintosh.
    # It did, reporting that card's crashed volume as this run's damage.
    local MNT="${WORK}/card"
    mkdir -p "$MNT"
    CARD_MOUNT="$(hdiutil attach -readonly -nobrowse -mountpoint "$MNT" "$CARD" 2>/dev/null | tail -1 | awk '{print $1}')" || CARD_MOUNT=""
    [ -n "$CARD_MOUNT" ] || { echo "could not read the card back" >&2; return 1; }

    # The volume the kernel actually started from, which it names in the log.
    # Guessing from the card instead would inspect whichever image sorts first
    # — and on a card with two Systems that is a volume the run may never have
    # touched, so a green verdict would mean nothing.
    GUEST_IMAGE=""
    if [ -n "$BOOT_VOLUME" ] && [ -f "${MNT}/${BOOT_VOLUME}" ]; then
        GUEST_IMAGE="${MNT}/${BOOT_VOLUME}"
    else
        # Also the path when the log named a volume the mounted card does not
        # show under that name — 8.3 truncation, a case difference from mcopy.
        # Guessing is worse than naming, but far better than giving up.
        [ -z "$BOOT_VOLUME" ] || echo "warning: ${BOOT_VOLUME} not found on the card, guessing" >&2
        GUEST_IMAGE="$(find "$MNT" -maxdepth 1 -name '*.image' 2>/dev/null | head -1)" || GUEST_IMAGE=""
    fi
    [ -f "$GUEST_IMAGE" ] || { cleanup; CARD_MOUNT=""; echo "no disk image on the card" >&2; return 1; }

    # MDB drAtrb, image offset 1034: bit 8 set (0100) means unmounted cleanly.
    # Bit 11 (0800) means the opposite and is what Mac OS 7.6 and later set on
    # the boot volume while it is mounted, leaving bit 8 alone (TN1150's
    # kHFSBootVolumeInconsistentBit): 0900 is a volume in use, not a clean one.
    # An HFS+ volume keeps the same two bits in its own header, behind the HFS
    # wrapper Mac OS never mounts: that wrapper's drAtrb (8200, locked) says
    # nothing about the session.
    volume_flag "$GUEST_IMAGE"
    VOL_INUSE="yes"
    if [ -n "$VOL_FLAG" ] && (( (16#$VOL_FLAG & 0x0100) != 0 && (16#$VOL_FLAG & 0x0800) == 0 )); then
        VOL_INUSE="no"
    elif [ -n "$VOL_FLAG" ] && (( (16#$VOL_FLAG & 0x0100) != 0 )); then
        VOL_INUSE="bit11"
    fi

    local AFTER
    AFTER="$(fsck_findings "$GUEST_IMAGE")"
    if printf '%s\n' "$AFTER" | grep -q '^unchecked:'; then
        VOL_FSCK="?"
        VOL_NEW="$(printf '%s\n' "$AFTER" | grep '^unchecked:')"
    else
        VOL_NEW="$(comm -13 <(printf '%s\n' "$BASELINE") <(printf '%s\n' "$AFTER") | sed '/^$/d')"
        if [ -z "$VOL_NEW" ]; then
            VOL_FSCK="ok"
        elif [ -z "$(printf '%s\n' "$VOL_NEW" | grep -v '^minor:' || true)" ]; then
            VOL_FSCK="minor"
        else
            VOL_FSCK="bad"
        fi
    fi
    cleanup; IMAGE_DEV="" ; CARD_MOUNT=""
    return 0
}

# --- after the kill: dirty is expected, damage is not ---
# A volume marked in use is what a pulled plug leaves on a real Mac too, and
# fsck_hfs condemns it on that basis alone. So this reading is informational;
# the verdict comes after the recovery below.
inspect_card || exit 1
KILL_INUSE="$VOL_INUSE"
printf '\nafter kill: %s flag %s (%s), the check says %s\n' "$VOL_KIND" "$VOL_FLAG" \
    "$(case "$VOL_INUSE" in (no) echo 'clean' ;; (bit11) echo 'in use by bit 11, as expected' ;; (*) echo 'in use, as expected' ;; esac)" "$VOL_FSCK"
[ -z "$VOL_NEW" ] || printf '            new: %s\n' "$(printf '%s' "$VOL_NEW" | paste -sd ';' -)"

# --- does the guest recover on its own? ---
# HfsRepair is supposed to scavenge the volume before the Mac ever sees it. Boot
# the same card again to make it happen — with a marker asking the kernel to
# stop right after the repair, because otherwise the Mac remounts the volume
# within two seconds and marks it in use again, hiding the very thing being
# measured. This is the one path that writes to someone's disk unasked, so it
# does not get to rely on goodwill.
mcopy -i "$CARD" -o /dev/null ::repair-only 2>/dev/null || \
    { : > "${WORK}/marker"; mcopy -i "$CARD" -o "${WORK}/marker" ::repair-only; }

RECOVER_LOG="$(mktemp -t okapiarecover)"
qemu-system-aarch64 -M raspi3b -kernel "$KERNEL" -serial "file:${RECOVER_LOG}" \
    -display none -drive "file=${CARD},if=sd,format=raw,cache=writethrough" \
    -device usb-kbd -device usb-mouse -semihosting > /dev/null 2>&1 &
RPID=$!
# Until the kernel says it stopped after the repair, which halts the board and
# ends QEMU: the PowerPC engine reaches the repair later than the 68k one (the
# firmware hands over, the 4 MB ROM is read first). 90 s at most.
for _ in $(seq 1 90); do
    grep -q "Repair-only card: stopping here" "$RECOVER_LOG" 2>/dev/null && break
    kill -0 $RPID 2>/dev/null || break
    sleep 1
done
sleep 1
kill -9 $RPID 2>/dev/null || true
wait $RPID 2>/dev/null || true

RESULT=0
PLUS_LEFT="no"
if grep -q "an HFS+ volume, not repaired here" "$RECOVER_LOG" 2>/dev/null; then
    # By design (HfsRepair, hfs_volume_okapia.cpp): libhfs's scavenge knows HFS
    # only, so an HFS+ volume reaches Mac OS still marked in use and Mac OS
    # checks it at mount, as after a pulled plug on a real Mac.
    echo "recovery  : an HFS+ volume, not scavenged by design: Mac OS checks it at mount"
    PLUS_LEFT="yes"
elif grep -q "repaired and marked clean" "$RECOVER_LOG" 2>/dev/null; then
    echo "recovery  : the volume was scavenged and remounted clean"
elif grep -q "repaired, still marked inconsistent" "$RECOVER_LOG" 2>/dev/null; then
    echo "recovery  : the volume was scavenged; bit 11 is left for Mac OS's own check at mount"
elif grep -q "marked in use" "$RECOVER_LOG" 2>/dev/null; then
    echo "recovery  : FAILED — the volume stayed dirty" >&2
    RESULT=1
elif [ "$KILL_INUSE" != "no" ]; then
    echo "recovery  : FAILED — the volume was left in use (flag after the kill) and nothing scavenged it" >&2
    RESULT=1
else
    echo "recovery  : nothing to repair (the guest never dirtied the volume)"
fi
rm -f "$RECOVER_LOG"

# --- the verdict: what the volume looks like once recovery has run ---
# This is the property that matters. A hard kill may leave the volume marked in
# use; what it must never leave is structural damage that survives the repair.
inspect_card || exit 1
printf 'after repair: %s flag %s (%s), the check says %s\n' "$VOL_KIND" "$VOL_FLAG" \
    "$(case "$VOL_INUSE" in (no) echo 'clean' ;; (bit11) echo 'in use by bit 11' ;; (*) echo 'in use' ;; esac)" "$VOL_FSCK"
[ -z "$VOL_NEW" ] || printf '            new: %s\n' "$(printf '%s' "$VOL_NEW" | paste -sd ';' -)"

if [ "$VOL_FSCK" = "bad" ]; then
    echo "VERDICT   : FAILED — the volume is still damaged after repair" >&2
    RESULT=1
elif [ "$VOL_FSCK" = "?" ]; then
    # Nothing looked at the structure: a clean flag alone proves nothing.
    echo "VERDICT   : INCONCLUSIVE — the volume's structure was not checked" >&2
    echo "            ($(printf '%s' "$VOL_NEW" | sed 's/^unchecked: //')). Nothing is proved." >&2
    RESULT=1
elif [ "$VOL_INUSE" = "yes" ] && [ "$PLUS_LEFT" != "yes" ]; then
    # Bit 8 still clear: the repair saw a volume in use and did not scavenge it.
    echo "VERDICT   : FAILED — the volume is still marked in use after the repair" >&2
    RESULT=1
elif [ -z "$BOOT_VOLUME" ]; then
    # The kernel did not name what it started from, so the volume inspected
    # above was chosen by sorting order. It may be one the run never touched,
    # and a clean bill on it says nothing at all. docs/topics/storage.md: anything that
    # judges "did this survive" must name what it judged.
    echo "VERDICT   : INCONCLUSIVE — the log names no boot volume, so the" >&2
    echo "            volume inspected was a guess. Nothing is proved." >&2
    RESULT=1
elif [ "$BOOTED" = "no" ]; then
    # The volume may have been killed halfway through a boot that would never
    # have finished, or before the Mac wrote anything worth judging.
    echo "VERDICT   : INCONCLUSIVE — the Mac never said it finished starting in" >&2
    echo "            ${SECONDS_TO_RUN} s; give it longer. Nothing is proved." >&2
    RESULT=1
elif [ "$RESULT" -eq 0 ]; then
    NOTE=""; [ "$BOOTED" = "untimed" ] && NOTE=" (boot not timed: no idle patch)"
    [ "$VOL_FSCK" = "minor" ] && NOTE="${NOTE} (minor findings only: stale MDB counts, which the scavenge does not recount, or what Mac OS leaves itself)"
    if [ "$PLUS_LEFT" = "yes" ]; then
        # The structure is what is judged: fsck_hfs reads the HFS+ volume
        # through its wrapper and found nothing new.
        echo "VERDICT   : OK — HFS+, no structural damage; left marked in use for Mac OS's own"
        echo "            check at mount${NOTE}"
    elif [ "$VOL_INUSE" = "bit11" ]; then
        # Bit 8 set and bit 11 set: scavenged (patches/hfsutils/0001), bit 11
        # left as it was, so Mac OS 7.6 and later check the volume at mount
        # as well (docs/topics/storage.md).
        echo "VERDICT   : OK — scavenged, no structural damage; bit 11 is left for Mac OS's own"
        echo "            mount check as well${NOTE}"
    else
        echo "VERDICT   : OK — a hard kill costs nothing the repair cannot undo${NOTE}"
    fi
fi

if [ "$RESULT" -eq 0 ]; then
    rm -rf "$WORK"
else
    echo "card kept for inspection: $CARD"
fi
exit "$RESULT"
