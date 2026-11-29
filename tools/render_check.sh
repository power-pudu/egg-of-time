#!/bin/sh
# Renderer speed-up check (temporary, removed with the reference renderer): runs the game from build/ with
# EGG_RENDER_CHECK=1 on several save states and settings, each line drawn by the reference and the new renderer and
# compared (video.c, draw_engine_line). Prints one line per case and RENDER CHECK PASS or FAIL.
# Usage: tools/render_check.sh [label]   (needs the save states in build/rom/)
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT/build" || exit 1
LABEL=${1:-run}
OUT="$ROOT/.superpowers/render_check/$LABEL"
mkdir -p "$OUT"
cp eggoftime.ini "$OUT/eggoftime.ini.bak"
trap 'cp "$OUT/eggoftime.ini.bak" eggoftime.ini' EXIT INT TERM

STATES="CT.state CT_gato_millenial_fare.state CT_blackOmen_MegaMutant.state CT_lavos_core.state CT_save_death_peak.state
CT_save_times_end.state CT_bug_futureMetalThing.state"
KEYS="1000:RIGHT:1500,3000:LEFT:1500,5000:UP:1000,6500:DOWN:1000,8000:A:100,9000:A:100,10000:A:100,11000:X:100,12500:B:100,13500:LAYOUT:100,14500:LAYOUT:100,15000:LAYOUT:100,16000:SWAP:100,17000:SWAP:100,18000:LOADSTATE:100,21000:ESC:3500"

settings() {
    cp "$OUT/eggoftime.ini.bak" eggoftime.ini
    case $1 in
    light) sed -i 's/^aspect = .*/aspect = 4x3/; s/^zoomout = .*/zoomout = off/; s/^mods = .*/mods = off/; s/^minimap = .*/minimap = off/; s/^resolution = .*/resolution = 1/' eggoftime.ini ;;
    wide) sed -i 's/^aspect = .*/aspect = 21x9/; s/^zoomout = .*/zoomout = 77/; s/^mods = .*/mods = on/' eggoftime.ini ;;
    esac
}

fail=0
for set in light yours wide; do
    settings $set
    for st in $STATES; do
        log="$OUT/${set}_${st%.state}.log"
        EGG_WINDOWED=1 EGG_MUTE=1 EGG_RENDER_CHECK=1 EGG_LOAD_STATE="rom/$st" EGG_AUTOKEYS="$KEYS" \
            timeout 40 "./Egg of Time.exe" > "$log" 2>&1
        ratio=$(grep -o "new/ref time [0-9.]*" "$log" | awk '{s += $3; n++} END {if (n) printf "%.3f", s / n}')
        lines=$(grep -o 'render check: [0-9]* lines' "$log" | awk '{s += $3} END {print s + 0}')
        bad=$(grep -o '[0-9]* mismatching' "$log" | awk '{s += $1} END {print s + 0}')
        echo "CASE $st $set: lines $lines mismatching $bad new/ref $ratio"
        grep 'render check: engine' "$log" | head -3
        if [ "$lines" -eq 0 ] || [ "$bad" -ne 0 ]; then fail=1; fi
    done
done
if [ $fail -eq 0 ]; then echo "RENDER CHECK PASS"; else echo "RENDER CHECK FAIL"; fi
