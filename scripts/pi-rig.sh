#!/bin/bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
#
# On the rig's host: pi/ holds serial-latest.log (the UART logger's), tftp/okapia/ the files the Pi boots from.
# docs/contributing/testing-and-debugging.md (A bench rig for a Pi).
# rig.sh: drive the Pi 4 bench rig from the M4, over the UART the logger already records
#   rig.sh kernel <file>          the TFTP serves tftp/okapia/<file> at the next boot
#   rig.sh send <line>            one line to the Pi (its console answers only once stopped)
#   rig.sh wait-ready [seconds]   wait for the console after a clean stop (default 1800)
#   rig.sh ls <folder>            list a card folder
#   rig.sh fetch <file> <dest>    copy a card file here, checked against the Pi's sum
#   rig.sh results <dest dir>     fetch every shared/OkapiaBench file not already in <dest dir>
#   rig.sh prefs <file>           the card's Okapia_Prefs becomes a copy of <file> (Okapia_Prefs.922, ...)
#   rig.sh tests <list>           OkapiaBench's next runs make only these tests (cpu_interp,qd_rects@8,emb_,
#                                 none), until "tests all"
#   rig.sh reboot                 restart the Pi (it boots whatever the TFTP serves)
P=${OKAPIA_RIG:-$HOME/okapia-bench/pi}
L=$(readlink $P/serial-latest.log)
D=$(ls /dev/cu.usbserial-* | head -1)
C=$P/tftp/okapia/config.txt
line() { printf '%s\n' "$1" > "$D"; }
# answer <since byte>: the log from that offset until the next rig-ready
answer() {
  local from=$1 t=0
  until tail -c +$((from + 1)) "$L" | tr -d '\r' | grep -a -q '^rig-ready'; do sleep 0.2; t=$((t + 1)); [ $t -gt 600 ] && { echo "rig: no answer" >&2; return 1; }; done
  tail -c +$((from + 1)) "$L" | tr -d '\r' | sed -n '/^rig-ready/q;p'
}
case "$1" in
kernel) [ -f "$P/tftp/okapia/$2" ] || { echo "no $2" >&2; exit 1; }
        # the last kernel= line, the [all] section's, which wins on every board
        n=$(grep -n '^kernel=' "$C" | tail -1 | cut -d: -f1)
        sed -i '' "${n}s/^kernel=.*/kernel=$2/" "$C"; sed -n "${n}p" "$C" ;;
send)   shift; line "$*" ;;
wait-ready)
        n=${2:-1800}; from=$(stat -f %z "$L")
        for ((i = 0; i < n; i++)); do
          tail -c +$((from + 1)) "$L" | tr -d '\r' | grep -a -q '^rig-ready' && { echo ready; exit 0; }
          sleep 1
        done; echo "rig: no console after $n s" >&2; exit 1 ;;
ls)     from=$(stat -f %z "$L"); line "ls $2"; answer $from | sed -n 's/^rig-ls \([0-9]*\) /\1 /p' ;;
fetch)  from=$(stat -f %z "$L"); line "cat $2"; a=$(answer $from) || exit 1
        echo "$a" | grep -a '^rig-error' >&2 && exit 1
        echo "$a" | sed -n 's/^rig-x //p' | xxd -r -p > "$3"
        want=$(echo "$a" | sed -n 's/^rig-cat-end //p'); size=$(echo "$a" | sed -n 's/^rig-cat-begin \([0-9]*\) .*/\1/p')
        got=$(od -An -v -tu1 "$3" | tr -s ' ' '\n' | awk 'NF{s+=$1} END{printf "%08x", s % 4294967296}')
        [ "$got" = "$want" ] && [ "$(stat -f %z "$3")" = "$size" ] || { echo "rig: $2: sum $got, the Pi's $want" >&2; exit 1; }
        echo "$3 ($size bytes)" ;;
results)
        mkdir -p "$2"; "$0" ls shared | sed -n 's/^[0-9]* \(OkapiaBench .*\)/\1/p' | while IFS= read -r f; do
          [ -f "$2/$f" ] || "$0" fetch "shared/$f" "$2/$f"; done ;;
prefs)  from=$(stat -f %z "$L"); line "prefs $2"; a=$(answer $from) || exit 1
        echo "$a" | grep -a '^rig-error' >&2 && exit 1
        echo "$a" | grep -a '^rig-prefs' ;;
tests)  from=$(stat -f %z "$L"); line "tests $2"; a=$(answer $from) || exit 1
        echo "$a" | grep -a '^rig-error' >&2 && exit 1
        echo "$a" | grep -a '^rig-tests' ;;
reboot) line reboot; echo "reboot sent; TFTP: $(grep '^kernel=' "$C" | tail -1)" ;;
*)      sed -n '/^# rig.sh:/,/^#   rig.sh reboot/p' "$0"; exit 1 ;;
esac
