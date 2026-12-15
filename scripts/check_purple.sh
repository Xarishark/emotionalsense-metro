#!/bin/sh
# Round 48: no purple fringe on the gold rail of the 2B lane above 1x. Plays arcade_2b_play (CE) or bs_arcade_2b_play (BS: METRO_BS=1)
# to frame 920 at --internal-scale 4 and counts the pixels R>150 G<90 B>150 over the rail band (the top fifth of the frame; the
# "MAX" text and the HUD have legitimate purple elsewhere). Fails above 0.
# Usage: METRO_CHECK_DATA=<prepared data dir> [METRO_BS=1] scripts/check_purple.sh
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
data=$(cd "${METRO_CHECK_DATA:?set METRO_CHECK_DATA}" && pwd -P)
case "$data" in *"/psp-files"*) echo "refusing psp-files" >&2; exit 2;; esac
if [ "${METRO_BS:-}" = 1 ]; then ed=bs_kr; route=bs_arcade_2b_play; else ed=ce_kr; route=arcade_2b_play; fi
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/ms" "$tmp/shots"; ln -s "$data/disc" "$tmp/disc"; ln -s "$data/module" "$tmp/module"; cp "$data/disc_lba.txt" "$tmp/" 2>/dev/null || true
[ ! -d "$data/ms" ] || cp -a "$data/ms/." "$tmp/ms/"
env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy EMOTIONALSENSE_METRO_SCRIPT="@$root/scripts/routes/$route.script" \
    EMOTIONALSENSE_METRO_SHOT=920 EMOTIONALSENSE_METRO_SHOT_DIR="$tmp/shots" \
    "${METRO_SHELL:-$data/shell/emotionalsense-metro-shell}" --nowindow --game "g=${METRO_GAME:-$data/game/libmetro_game_$ed.so}$(printf '\037')$tmp" --start g -- \
    --data "$tmp" --renderer vulkan --internal-scale 4 --frames 960 >"$tmp/log" 2>&1 || { tail -5 "$tmp/log" >&2; exit 1; }
n=$(python3 -I - "$tmp/shots/frame_920.ppm" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read(); i = 0; t = []
for _ in range(4):
    while d[i:i+1].isspace(): i += 1
    j = i
    while not d[j:j+1].isspace(): j += 1
    t.append(d[i:j]); i = j
w, h = int(t[1]), int(t[2]); px = d[i+1:]
print(sum(1 for y in range(h // 5) for x in range(w)
          if px[(y*w+x)*3] > 150 and px[(y*w+x)*3+1] < 90 and px[(y*w+x)*3+2] > 150))
PY
)
echo "purple pixels over the rail band at 4x: $n"
[ "$n" -eq 0 ]
