#!/bin/sh
# Route shell_restart / bs_shell_restart: "Restart the game" inside the shell keeps the process and the window, runs the edition again and the
# restarted game reads what the options dialog wrote to launcher.json (not the old command line or environment). Opens a small real Vulkan window
# for about 20 s. Works on scratch copies only (`ln -s disc module`, copied ms/).
#
#   METRO_SHELL=<shell binary> METRO_SHELL_CE_LIB=<libmetro_game_ce_kr.so> METRO_SHELL_BS_LIB=<libmetro_game_bs_kr.so> \
#   [METRO_CHECK_MS=<ms with the saves, copied>] METRO_CHECK_DATA=<prepared CE data> METRO_CHECK_BS_DATA=<prepared bs_kr data> scripts/check_shell_restart.sh [ce|bs ...]
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM
[ $# -gt 0 ] || set -- ce bs
for ed in "$@"; do
    case "$ed" in ce) data="$METRO_CHECK_DATA"; lib="$METRO_SHELL_CE_LIB"; full=ce_kr ;; bs) data="$METRO_CHECK_BS_DATA"; lib="$METRO_SHELL_BS_LIB"; full=bs_kr ;; *) echo "unknown edition $ed" >&2; exit 2 ;; esac
    d="$tmp/$ed/data"; cfg="$tmp/$ed/root"; mkdir -p "$d/ms" "$cfg"
    ln -s "$(cd "$data" && pwd -P)/disc" "$d/disc"; ln -s "$(cd "$data" && pwd -P)/module" "$d/module"
    [ -f "$data/disc_lba.txt" ] && cp "$data/disc_lba.txt" "$d/disc_lba.txt"
    src="${METRO_CHECK_MS:-$data/ms}"   # a Memory Stick with the save to start from (the Black Square needs one: no profile screens in the route)
    [ -d "$src/PSP/SAVEDATA" ] && cp -a "$src/." "$d/ms/"
    # the launcher's root launcher.json (a different folder from the edition's --data, as for the Black Square) and the old values it also puts on the command line / environment
    printf '{"buttons": "playstation", "audio_buf": "normal"}\n' > "$cfg/launcher.json"
    log="$tmp/$ed.log"; rc=0
    env EMOTIONALSENSE_METRO_LOG=1 EMOTIONALSENSE_LAUNCHER_BACK=1 EMOTIONALSENSE_METRO_BUTTONS=playstation EMOTIONALSENSE_METRO_SCRIPT="@$root/scripts/routes/shell_restart.script" \
        timeout 120 "$METRO_SHELL" --game "$ed=$lib,$d" --start "$ed" --window 480x272 --config "$cfg" --frames 800 -- --buttons playstation --audio-buf normal --fps 600 >"$log" 2>&1 || rc=$?
    fail() { echo "FAIL [${ed}_shell_restart]: $1" >&2; grep "^shell:\|^run \|^options:\|^exit:\|^restart:\|^buttons:" "$log" >&2; exit 1; }
    [ "$rc" -eq 0 ] || fail "shell exit code $rc"
    [ "$(grep -c '^shell: pid' "$log")" -eq 1 ] || fail "more than one shell process/window"
    [ "$(grep -c '^run ' "$log")" -eq 2 ] || fail "expected 2 runs (the game and its restart)"
    grep '^run ' "$log" | sed -n 1p | grep -q "rc=14 " || fail "run 1 did not end with the restart code 14"
    grep -q '^shell: restart 1 of '"$ed" "$log" || fail "the shell did not report the restart"
    first=$(grep '^options: speed=' "$log" | sed -n 1p); second=$(grep '^options: speed=' "$log" | sed -n 2p)
    echo "$first" | grep -q 'buttons=playstation .*audio_buf=normal' || fail "first run did not start with the launcher's values"
    echo "$second" | grep -q 'buttons=xbox .*tex_filter=lanczos .*audio_buf=high' || fail "the restarted game did not take the dialog's values: $second"
    grep -q '^buttons: style=xbox' "$log" || fail "no buttons: style=xbox in the log"
    for kv in 'buttons": "xbox' 'tex_filter": "lanczos' 'audio_buf": "high'; do grep -q "\"$kv\"" "$cfg/launcher.json" || fail "root launcher.json lacks $kv"; done
    [ ! -f "$d/launcher.json" ] || fail "the dialog wrote into the edition folder"
    grep '^run \|^shell: restart' "$log" | sed 's/ rss .*//'
    echo "PASS [${ed}_shell_restart]: one process, one window, 2 runs of $full, the restarted game read buttons=xbox tex_filter=lanczos audio_buf=high from the root launcher.json"
done
