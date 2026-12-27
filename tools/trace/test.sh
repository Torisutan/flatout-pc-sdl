#!/bin/bash
# Runs the races of all recordings with the port, at the same time, and compares them: test.sh FLATOUT GAME [RECORDINGS]
#   FLATOUT     the port
#   GAME        folder with the archives and flatout.exe v1.1, is not written to
#   RECORDINGS  folder with trackN-carC-Fms.bin (reference/traces): track, car and milliseconds per frame, and the folder Savegame with the settings.
#               A file with the end .wheels instead of .bin is compared as well, as far as it goes
# JOBS=N runs at most N at the same time, LIMIT=S gives each S seconds
set -u
HERE=$(cd "$(dirname "$0")" && pwd); BIN=$(realpath "$1"); GAME=$(realpath "$2"); FROM=$(realpath "${3:-$HERE/../../reference/traces}")
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
check() {
	local file=$1 name track time car
	name=$(basename "$file" .bin); IFS=- read -r track car time <<< "$name"; track=${track#track}; car=${car#car}; time=${time%ms}
	mkdir -p "$W/$name"; cp -rL "$FROM/Savegame" "$W/$name/"; chmod -R u+w "$W/$name/Savegame"; ln -s "$GAME"/* "$W/$name/" 2>/dev/null
	{ echo "TRACE_CAR = $car TRACE_TRACK = $track"; cat "$HERE/race.lua"; } > "$W/$name.lua"
	local keys=input.txt; case $track in 19|20|46|47|48|49) keys=stunt.txt;; 22|23|24) keys=derby.txt;; esac
	FO_SCRIPT=$W/$name.lua FO_INPUT=$HERE/$keys FO_FRAMETIME=$time FO_STEPS=$(python3 "$HERE/compare.py" --steps "$file") FO_TRACE=$W/$name.out FO_WHEELS=$W/$name.wheels \
		timeout "${LIMIT:-120}" "$BIN" --data "$W/$name" > "$W/$name.log" 2>&1
	[ -s "$W/$name.out" ] || { echo "$name: no recording"; tail -5 "$W/$name.log"; return 1; }
	echo "$name: $(python3 "$HERE/compare.py" "$file" "$W/$name.out")"
	python3 "$HERE/compare.py" "$file" "$W/$name.out" > /dev/null || return 1
	[ -s "${file%.bin}.wheels" ] || return 0
	local said; said=$(python3 "$HERE/compare.py" --wheels "${file%.bin}.wheels" "$W/$name.wheels") && return 0
	echo "$name: $said"; return 1
}
pids=(); for file in "$FROM"/track*.bin; do
	while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-$(nproc)}" ]; do wait -n; done
	check "$file" & pids+=($!)
done
failed=0; for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
exit $failed
