#!/bin/bash
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
#
# bench.sh <card> <rounds> <env>...: Speedometer 4 under several emulators on
# macOS, from a card prepared with scripts/build-speedorun.sh (hd.dsk with
# Speedometer at its root and speedorun in its Startup Items, a ROM, an empty
# shared/, Okapia_Prefs). Each run is a fresh APFS clone of the card, deleted
# afterwards; the environments are alternated (ABAB, then BABA), each run
# started once the other processes' CPU is under CPUMAX %. speedorun copies
# its report and log to shared/ before it shuts the Macintosh down; they are
# kept in RESULTS/<stamp>-<card>/<env>-<round>.{txt,log}, with the
# emulator's own output.
#
# Environments (the binaries are found in BIN, default ~/okapia-bench/speedo/bin):
#   okapia-jit0, okapia-jit1   okapia --headless, the card's engine with its
#                              translator off or on (jit / jitppc in Okapia_Prefs)
#   blue, blue-interp          Blue (PowerPC only), its JIT or its interpreter (--max: headless, it stops
#                              after 500 million instructions unless told otherwise)
#   basilisk-up                Basilisk II as kanjitalk755 ships it (68k only;
#                              UPSTREAM=1 scripts/build-native-basilisk.sh)
#   sheepshaver-up             SheepShaver as kanjitalk755 ships it (PowerPC only;
#                              scripts/build-upstream-sheepshaver.sh), no JIT on arm64
# The card's ROM is okapia.rom (68k) or ppc.rom (PowerPC); Blue brings its own.
# The upstream emulators run with SDL's dummy video driver, nothing on screen: bin/nometal.dylib
# (tools/speedorun/nometal.c, built by scripts/build-speedorun.sh) makes them skip Metal,
# which that driver refuses.
# Okapia's guest clock starts at DATETIME (default a Wednesday noon), never at
# the host's: Mac OS 8.5 and later run scheduled tasks (Find by Content's
# indexing, Software Update's check) at set times, and one that starts during
# the tests takes the processor from them; the cards have those schedulers in
# Extensions (Disabled) as well. The upstream emulators and Blue take the host's
# clock.
set -u
card="$1"; rounds="$2"; shift 2; envs=("$@")
B="${BENCH:-$HOME/okapia-bench/speedo}"; BIN="${BIN:-$B/bin}"
ref="$B/cards/$card"
stamp=$(date +%Y%m%d-%H%M%S); out="${RESULTS:-$B/results}/$stamp-$card"; mkdir -p "$out" "$B/runs"
CPUMAX=${CPUMAX:-50}; WAITMAX=${WAITMAX:-1800}; MAXRUN=${MAXRUN:-3600}
DATETIME=${DATETIME:-2026-12-16 12:00:00}
export DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib SDL_AUDIODRIVER=dummy
ppc=0; grep -q '^romppc ' "$ref/Okapia_Prefs" && ppc=1
( while :; do caffeinate -u -i -t 60; done ) & keeper=$!
trap 'kill $keeper 2>/dev/null; pkill -P $keeper caffeinate 2>/dev/null' EXIT
trap 'exit 1' INT TERM
log() { echo "$(date +%H:%M:%S) $*" | tee -a "$out/bench.log"; }
# %CPU of every process but ours, second sample of top
others() { top -l 2 -s 3 -stats cpu,command | awk '/^%CPU/{n++; next} n==2 && $2 !~ /^(okapia|blue|BasiliskII|SheepShaver|caffeinate|sshd|top|bash|sleep|awk)/ {c+=$1} END{printf "%.0f", c}'; }
calm() { local a; a=$(others); last="$a"; [ "$a" -lt "$CPUMAX" ] && { a=$(others); last="$last,$a"; [ "$a" -lt "$CPUMAX" ]; }; }

CR=$(printf '\r')

# Start environment $1 on run folder $2, in the background; sets pid
start() {
	local e="$1" run="$2"
	case "$e" in
	okapia-jit0|okapia-jit1)
		local v=false; [ "$e" = okapia-jit1 ] && v=true
		local k=jit; [ $ppc = 1 ] && k=jitppc
		sed -i '' "/^$k /d" "$run/Okapia_Prefs"; echo "$k $v" >> "$run/Okapia_Prefs"
		"$BIN/okapia" --headless --quiet --seconds "$MAXRUN" --datetime "$DATETIME" "$run" > "$run.out" 2>&1 & pid=$! ;;
	blue|blue-interp)
		local o=(); [ "$e" = blue-interp ] && o=(--interp)
		(cd "$run" && exec "$BIN/blue" boot --headless --realtime --no-fast-start --ram 256 --disk hd.dsk \
			--share shared --no-net --no-printer --no-modem --seconds "$MAXRUN" --max 1000000000000000 ${o[@]+"${o[@]}"}) > "$run.out" 2>&1 & pid=$! ;;
	basilisk-up)
		printf '%s\n' "disk $run/hd.dsk" "extfs $run/shared" "rom $run/okapia.rom" "ramsize 268435456" \
			"modelid 14" "cpu 4" "fpu true" "screen win/800/600" "nosound true" "nocdrom true" \
			"nogui true" "jit false" "sdlrender software" > "$run/basilisk_prefs"
		SDL_VIDEODRIVER=dummy DYLD_INSERT_LIBRARIES="$BIN/nometal.dylib" "$BIN/BasiliskII" --config "$run/basilisk_prefs" > "$run.out" 2>&1 & pid=$! ;;
	sheepshaver-up)
		# 128 MB: with 256 it dies at every boot of 8.6 on arm64 (pc 0xffffffff), with 128 it does not
		printf '%s\n' "disk $run/hd.dsk" "extfs $run/shared" "rom $run/ppc.rom" "ramsize 134217728" \
			"screen win/800/600" "nosound true" "nocdrom true" "nogui true" "jit false" \
			"ignoresegv true" "idlewait true" "sdlrender software" > "$run/sheepshaver_prefs"
		SDL_VIDEODRIVER=dummy DYLD_INSERT_LIBRARIES="$BIN/nometal.dylib" "$BIN/SheepShaver.app/Contents/MacOS/SheepShaver" --config "$run/sheepshaver_prefs" \
			> "$run.out" 2>&1 & pid=$! ;;
	*) echo "unknown environment $e" >&2; exit 1 ;;
	esac
}

log "card $card (PowerPC $ppc), rounds $rounds, environments ${envs[*]}, CPUMAX $CPUMAX %, MAXRUN $MAXRUN s, Okapia's clock $DATETIME"
for ((r = 1; r <= rounds; r++)); do
	order=("${envs[@]}"); (( r % 2 == 0 )) && order=($(printf '%s\n' "${envs[@]}" | tail -r))
	for e in "${order[@]}"; do
		t=0; while ! calm && (( t < WAITMAX )); do sleep 10; t=$((t + 16)); done
		run="$B/runs/$stamp-$card-$e-$r"; cp -c -R "$ref" "$run"
		log "round $r $e: others ${last} % CPU after ~${t}s wait"
		t0=$(date +%s); start "$e" "$run"
		# speedorun writes its log to shared/ last, just before it shuts down.
		# Blue stops at Speedometer's question (speedorun.c) and keeps the
		# processor busy all the same: its end is the log's last line on the
		# disk image, looked for every 30 s after 3 minutes (0.6 s of one core)
		n=0
		while kill -0 $pid 2>/dev/null; do
			grep -q 'shut down' "$run/shared/speedorun.log" 2>/dev/null && break
			(( $(date +%s) - t0 > MAXRUN + 60 )) && break
			sleep 10; n=$((n + 1))
			if [[ $e == blue* ]] && (( n >= 18 && n % 3 == 0 )); then
				LC_ALL=C grep -a -q -E "${CR}[0-9]+ shut down${CR}" "$run/hd.dsk" && { sleep 5; break; }
			fi
		done
		for i in 1 2 3 4 5 6; do kill -0 $pid 2>/dev/null || break; sleep 5; done
		kill $pid 2>/dev/null; sleep 2; kill -9 $pid 2>/dev/null; wait $pid 2>/dev/null
		s=$(( $(date +%s) - t0 ))
		cp "$run.out" "$out/$e-$r.out" 2>/dev/null
		if [ ! -f "$run/shared/speedorun.log" ] && [ $ppc = 1 ]; then
			# not written back (Blue, no completed Shut Down): from the disk, read-only
			mkdir -p "$run/mnt"
			if hdiutil attach -readonly -nobrowse -mountpoint "$run/mnt" \
				-imagekey diskimage-class=CRawDiskImage "$run/hd.dsk" > /dev/null 2>&1; then
				cp "$run/mnt/speedorun.log" "$run/mnt/Speedometer Report" "$run/shared/" 2>/dev/null
				hdiutil detach "$run/mnt" > /dev/null 2>&1
			fi
		fi
		[ -f "$run/shared/speedorun.log" ] && tr '\r' '\n' < "$run/shared/speedorun.log" > "$out/$e-$r.log"
		if [ -f "$run/shared/Speedometer Report" ]; then
			tr '\r' '\n' < "$run/shared/Speedometer Report" > "$out/$e-$r.txt"
			log "round $r $e: $s s"
		else
			log "round $r $e: NO REPORT after $s s (kept: $run)"; continue
		fi
		if mount | grep -qF "$run/mnt"; then log "round $r $e: $run/mnt still attached, kept"; continue; fi
		[ -d "$run/mnt" ] && rmdir "$run/mnt"
		rm -r "$run" "$run.out"
	done
done
log "done"
