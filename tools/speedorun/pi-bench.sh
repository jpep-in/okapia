#!/bin/bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
#
# pi-bench.sh stage <dir> <card>...   on the rig's host: a folder to copy to the root of the Pi's card, from
#                                     bench.sh's cards (~/okapia-bench/speedo/cards/<card>): speedo-<card>.dsk, its
#                                     ROM, Okapia_Prefs.speedo-<card>-jit0 and -jit1 (the card's prefs, the paths
#                                     renamed, the translator off or on, the log on the serial port)
# pi-bench.sh run <rounds> <card>...  Speedometer on the Pi 4 bench rig (docs/contributing/testing-and-debugging.md):
#                                     for each round, card and translator setting, the prefs through rig.sh,
#                                     a reboot, the wait for the console after Shut Down, then the report and
#                                     speedorun's log fetched from the card's shared/ into
#                                     results/<stamp>-<card>/pi-jit<0|1>-<round>.{txt,log}, beside bench.sh's
#                                     results (tools/speedorun/report.py reads both). Okapia_Prefs.86 is
#                                     put back at the end.
# Unlike bench.sh, a run does not start from a fresh copy: each one writes to the same image on the card
# (Speedometer's disk test and its report), as a Pi user's would.
set -u
B="${BENCH:-$HOME/okapia-bench/speedo}"; RIG="${RIG:-$HOME/okapia-bench/pi/rig.sh}"
case "${1:-}" in
stage)
	dir="$2"; shift 2; mkdir -p "$dir"
	for c in "$@"; do
		src="$B/cards/$c"
		cp -c "$src/hd.dsk" "$dir/speedo-$c.dsk"
		rom=okapia.rom; grep -q '^romppc ' "$src/Okapia_Prefs" && rom=ppc.rom
		cp "$src/$rom" "$dir/speedo-$c-$rom"
		for v in 0 1; do
			sed -e "s#/hd\.dsk#/speedo-$c.dsk#g" -e "s#/$rom#/speedo-$c-$rom#" -e '/^jit /d' -e '/^jitppc /d' \
				"$src/Okapia_Prefs" > "$dir/Okapia_Prefs.speedo-$c-jit$v"
			k=jit; [ $rom = ppc.rom ] && k=jitppc
			t=false; [ $v = 1 ] && t=true
			printf '%s\n' "$k $t" "serial true" "hfsrepair true" >> "$dir/Okapia_Prefs.speedo-$c-jit$v"
		done
	done
	ls -l "$dir" ;;
run)
	rounds="$2"; shift 2
	stamp=$(date +%Y%m%d-%H%M%S)
	trap '"$RIG" prefs Okapia_Prefs.86 >/dev/null; echo restored' EXIT
	# what shared/ holds before the first run: a first run that saves nothing
	# must not pass for one that did (it once took 8.1's report for 8.6's)
	mkdir -p "$B/results/$stamp-before"
	"$RIG" fetch shared/speedorun.log "$B/results/$stamp-before/speedorun.log" >/dev/null 2>&1
	prev=$(tr '\r' '\n' < "$B/results/$stamp-before/speedorun.log" 2>/dev/null)
	for ((r = 1; r <= rounds; r++)); do
		for c in "$@"; do
			out="$B/results/$stamp-$c"; mkdir -p "$out"
			order="0 1"; (( r % 2 == 0 )) && order="1 0"
			for v in $order; do
				"$RIG" prefs "Okapia_Prefs.speedo-$c-jit$v" >/dev/null || { echo "$(date +%H:%M:%S) no prefs speedo-$c-jit$v"; exit 1; }
				t0=$(date +%s); "$RIG" reboot >/dev/null
				if ! "$RIG" wait-ready 7200 >/dev/null; then
					echo "$(date +%H:%M:%S) round $r $c jit$v: no clean stop"; "$RIG" reboot >/dev/null
					"$RIG" wait-ready 900 >/dev/null; continue
				fi
				s=$(( $(date +%s) - t0 ))
				mkdir -p "$out/raw"; n="pi-jit$v-$r"
				"$RIG" fetch shared/speedorun.log "$out/raw/$n.log" >/dev/null &&
				"$RIG" fetch "shared/Speedometer Report" "$out/raw/$n.txt" >/dev/null
				tr '\r' '\n' < "$out/raw/$n.log" > "$out/$n.log" 2>/dev/null
				# the copies in shared/ are the last run's: one that saved nothing leaves the previous log
				log=$(cat "$out/$n.log" 2>/dev/null)
				if [ -z "$log" ] || [ "$log" = "$prev" ] || ! grep -q 'shut down' <<< "$log"; then
					echo "$(date +%H:%M:%S) round $r $c jit$v: NO REPORT after $s s"
				else
					tr '\r' '\n' < "$out/raw/$n.txt" > "$out/$n.txt"
					echo "$(date +%H:%M:%S) round $r $c jit$v: $s s"
				fi
				prev="$log"
			done
		done
	done ;;
*) sed -n '/^# pi-bench.sh stage/,/^# (Speedometer/p' "$0"; exit 1 ;;
esac
