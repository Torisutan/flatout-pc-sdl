#!/bin/bash
# Records a race of the original: record.sh GAME PREFIX OUT.bin [INPUT]. The wheels go to OUT.wheels
#   GAME    folder with flatout.exe v1.1, its archives and the dinput8.dll of build.sh; a copy, as the game writes to it
#   PREFIX  Wine prefix. Two recordings at the same time need a GAME, a PREFIX and a DISPLAY_NUMBER each.
# Settings: SCRIPT (race.lua), STEPS (2200), FRAMETIME in ms (40), DISPLAY_NUMBER (77), LIMIT in seconds (60), SHOTS (folder for a picture every 4 s)
set -u
HERE=$(cd "$(dirname "$0")" && pwd); GAME=$1; export WINEPREFIX=$2; OUT=$(realpath -m "$3"); INPUT=$(realpath "${4:-$HERE/input.txt}")
export WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree=;mshtml=;dinput8=n,b' WINEDEBUG=-all ALSA_CONFIG_PATH=$HERE/asound.conf DISPLAY=:${DISPLAY_NUMBER:-77}
export FO_SCRIPT="Z:$(realpath "${SCRIPT:-$HERE/race.lua}")" FO_INPUT="Z:$INPUT" FO_LOG="Z:$OUT.log" FO_TRACE="Z:$OUT" FO_WHEELS="Z:${OUT%.bin}.wheels" FO_STEPS=${STEPS:-2200} FO_FRAMETIME=${FRAMETIME:-40}
unset WAYLAND_DISPLAY
Xvfb "$DISPLAY" -screen 0 1280x1024x24 >/dev/null 2>&1 & X=$!
trap 'kill $X 2>/dev/null' EXIT
sleep 1; cd "$GAME" || exit 1
timeout -k 2 "${LIMIT:-60}" wine flatout.exe >/dev/null 2>&1 & G=$!
if [ -n "${SHOTS:-}" ]; then mkdir -p "$SHOTS"; i=0; while kill -0 $G 2>/dev/null; do sleep 4; i=$((i+1)); import -window root "$SHOTS/$(printf %02d $i).png" 2>/dev/null; done; fi
wait $G; STATUS=$?
wineserver -k; cat "$OUT.log"
grep -q '^done' "$OUT.log" || { echo "no complete recording (exit $STATUS)"; exit 1; }
