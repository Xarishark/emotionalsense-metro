#!/bin/sh
# Scripted regression battery for EmotionalSense-Metro (CE-KR / ULKS-46190).
#
# Always runs on a temporary scratch copy of the prepared data directory
# (`ln -s disc module`, copied `disc_lba.txt`, fresh/copied `ms/`).
# Refuses to run against `psp-files/` or the default user data folder
# (`~/.local/share/emotionalsense-metro`).
#
# Usage:
#   METRO_CHECK_DATA=/path/to/launcher_data scripts/check_scripts.sh [route ...]
#
# Optional env vars:
#   METRO_GAME         path to emotionalsense-metro binary (default: <data>/game/emotionalsense-metro)
#   METRO_CHECK_BS_DATA  prepared bs_kr directory (<data>/editions/bs_kr): enables the bs_* routes
#                      (METRO_BS_GAME: its binary, default <dir>/game/emotionalsense-metro). With it set and no route
#                      given the two run after the CE routes.
#   METRO_RENDERER     null (default, fast headless) | vulkan | software
#   METRO_SEASON2_DIR  read-only folder containing DATA.TPA for season2_smoke
#                      (default: <repo>/psp-files/save_data/ce-season2/ULKS46190DAT(CE Season2))

set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
routes_dir="$root/scripts/routes"
export EMOTIONALSENSE_METRO_CONFIRM=circle   # the routes press CIRCLE to confirm (a route that tests the swap passes --confirm cross)

data="${METRO_CHECK_DATA:-}"
if [ -z "$data" ]; then
    echo "error: set METRO_CHECK_DATA to a prepared data directory (outside psp-files/ and ~/.local/share/emotionalsense-metro)" >&2
    exit 2
fi

abs_data=$(cd "$data" 2>/dev/null && pwd -P || true)
if [ -z "$abs_data" ]; then
    echo "error: data directory does not exist: $data" >&2
    exit 2
fi

default_user_data=$(mkdir -p "${HOME}/.local/share" && cd "${HOME}/.local/share" && printf '%s/emotionalsense-metro' "$(pwd -P)")
case "$abs_data" in
    *"/psp-files"*|*"/EmotionalSense-Metro-data"*|*"/recompdata"*|"$default_user_data"|"$default_user_data/"*)
        echo "error: refusing to run against protected path: $abs_data" >&2
        exit 2
        ;;
esac

# Linux plays through the shell, so the prepared game is a library (libmetro_game_<edition>.so, run by `shell --nowindow`: the game opens its own
# window, as the executable did); an executable (Windows, an old build) still works.
shell="${METRO_SHELL:-$abs_data/shell/emotionalsense-metro-shell}"
pick_game() { for f in "$1/game/emotionalsense-metro" "$1/game/libmetro_game_$2.so"; do [ -x "$f" ] && { echo "$f"; return; }; done; echo "$1/game/emotionalsense-metro"; }
game="${METRO_GAME:-$(pick_game "$abs_data" ce_kr)}"
renderer="${METRO_RENDERER:-null}"
s2_src="${METRO_SEASON2_DIR:-$root/psp-files/save_data/ce-season2/ULKS46190DAT(CE Season2)}"

if [ ! -x "$game" ]; then
    echo "error: executable not found or not executable: $game" >&2
    exit 1
fi
if [ ! -d "$abs_data/disc" ] || [ ! -f "$abs_data/module/eboot.elf" ]; then
    echo "error: incomplete prepared data in $abs_data (missing disc/ or module/eboot.elf)" >&2
    exit 1
fi

bs_data="${METRO_CHECK_BS_DATA:-}"
bs_abs=""
if [ -n "$bs_data" ]; then
    bs_abs=$(cd "$bs_data" 2>/dev/null && pwd -P || true)
    case "$bs_abs" in
        ""|*"/psp-files"*|*"/EmotionalSense-Metro-data"*|*"/recompdata"*|"$default_user_data"|"$default_user_data/"*)
            echo "error: bad METRO_CHECK_BS_DATA: $bs_data" >&2
            exit 2
            ;;
    esac
    bs_game="${METRO_BS_GAME:-$(pick_game "$bs_abs" bs_kr)}"
    if [ ! -x "$bs_game" ] || [ ! -d "$bs_abs/disc" ] || [ ! -f "$bs_abs/module/eboot.elf" ]; then
        echo "error: incomplete bs_kr data or binary in $bs_abs" >&2
        exit 1
    fi
fi

tmp=$(mktemp -d)
# a library becomes a one-line launcher script, so `env VAR=... "$game" --data ...` below reads the same as it did with the executable
wrap() {
    case "$1" in
        *.so) w="$tmp/run_$(basename "$1" .so)"
              printf '#!/bin/sh\nexec "%s" --nowindow --game "g=%s\037%s" --start g -- "$@"\n' "$shell" "$1" "$(dirname "$(dirname "$1")")" > "$w"
              chmod +x "$w"; echo "$w" ;;
        *) echo "$1" ;;
    esac
}
game=$(wrap "$game")
[ -z "${bs_game:-}" ] || bs_game=$(wrap "$bs_game")
trap 'rm -rf "$tmp"' EXIT INT TERM

mk_scratch() {
    dir="$1"
    mkdir -p "$dir/ms"
    ln -s "$abs_data/disc" "$dir/disc"
    ln -s "$abs_data/module" "$dir/module"
    if [ -f "$abs_data/disc_lba.txt" ]; then
        cp "$abs_data/disc_lba.txt" "$dir/disc_lba.txt"
    fi
}

check_log_health() {
    name="$1"
    log="$2"
    if ! grep -q "summary:.*bad_mem=0 dispatch_misses=0" "$log"; then
        echo "FAIL [$name]: missing clean summary (bad_mem=0 dispatch_misses=0)" >&2
        tail -n 25 "$log" >&2
        return 1
    fi
    if grep -qi "(unimplemented)" "$log"; then
        echo "FAIL [$name]: found (unimplemented) HLE call(s)" >&2
        grep -i "(unimplemented)" "$log" | head -n 10 >&2
        return 1
    fi
    return 0
}

# the routes are timed from the song's start: no title card hold
export EMOTIONALSENSE_METRO_CARD_MS=0

run_route() {
    name="$1"
    script_file="$routes_dir/$name.script"
    frames="$2"
    scratch="$3"
    extra_trace="$4"
    log="$tmp/$name.log"
    script_file="$routes_dir/${5:-$name}.script"
    case "${5:-}" in /*) script_file="$5" ;; esac

    if [ ! -f "$script_file" ]; then
        echo "error: missing route script $script_file" >&2
        return 1
    fi

    echo "=== route: $name (frames=$frames, renderer=$renderer) ==="
    if [ -n "$extra_trace" ]; then
        env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
            EMOTIONALSENSE_METRO_LOG=1 EMOTIONALSENSE_METRO_TRACE_SCENE=1 \
            EMOTIONALSENSE_METRO_SCRIPT="@$script_file" \
            PSPRECOMP_TRACE_IO=1 \
            "$game" --data "$scratch" --renderer "$renderer" --frames "$frames" $opt_args >"$log" 2>&1
    else
        env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
            EMOTIONALSENSE_METRO_LOG=1 EMOTIONALSENSE_METRO_TRACE_SCENE=1 \
            EMOTIONALSENSE_METRO_SCRIPT="@$script_file" \
            "$game" --data "$scratch" --renderer "$renderer" --frames "$frames" $opt_args >"$log" 2>&1
    fi
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "FAIL [$name]: non-zero exit code $rc" >&2
        tail -n 25 "$log" >&2
        return 1
    fi
    check_log_health "$name" "$log"
    grep "summary:" "$log" | tail -n 1
    return 0
}

if [ "$#" -gt 0 ]; then
    routes="$*"
else
    routes="boot_title unlock_off arcade_2b_play speed_pause season2_smoke respect_original respect_respect respect_fever buttons_xbox buttons_auto hfps_120 ce_gameover_pace ce_pause_eq_pace tex_upscale exit_dialog options_dialog options_restart"
    [ -n "$bs_data" ] && routes="$routes link_nobs link_off link_4b_mx link_4b_hd link_5b_mx link_5b_rd link_6b_mx link_6b_hd link_fx_hd link_season2 bs_boot_title bs_arcade_2b_play bs_speed_pause bs_shared_ms bs_exit_dialog bs_option_cancel bs_options_dialog bs_audio_offset bs_supersonic bs_buttons_xbox bs_buttons_footer bs_buttons_cross bs_analog_intro bs_key_match bs_green_notes bs_opening_hit bs_sos_full bs_sos_full_free bs_bga_end bs_fever bs_link_disc"
fi

# Keep the SD.BIN produced by boot_title so subsequent routes test save reload
# without ever touching the user's real save directory.
opt_args=""
saved_ms="$tmp/saved_ms"
mkdir -p "$saved_ms"

for r in $routes; do
    case "$r" in
        boot_title)
            sc="$tmp/sc_boot_title"
            mk_scratch "$sc"
            run_route boot_title 950 "$sc" ""
            log="$tmp/boot_title.log"
            grep -q "\[TIME CHECK:Title\]" "$log" || {
                echo "FAIL [boot_title]: did not reach [TIME CHECK:Title]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            grep -q "unlock: applied" "$log" || {
                echo "FAIL [boot_title]: unlock_all (default on) did not apply" >&2
                exit 1
            }
            if [ -d "$sc/ms/PSP/SAVEDATA" ]; then
                cp -a "$sc/ms/." "$saved_ms/"
            fi
            echo "PASS [boot_title]: reached Title, unlocked content and created SD.BIN"
            ;;
        unlock_off)
            sc="$tmp/sc_unlock_off"
            mk_scratch "$sc"
            opt_args="--unlock-all off"
            run_route unlock_off 950 "$sc" "" boot_title
            opt_args=""
            log="$tmp/unlock_off.log"
            grep -q "options: .*unlock_all=off" "$log" || {
                echo "FAIL [unlock_off]: host did not report unlock_all=off" >&2
                exit 1
            }
            grep -q "\[TIME CHECK:Title\]" "$log" || {
                echo "FAIL [unlock_off]: did not reach [TIME CHECK:Title]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            if grep -q "^unlock:" "$log"; then
                echo "FAIL [unlock_off]: unlock hook ran when unlock_all=off" >&2
                exit 1
            fi
            echo "PASS [unlock_off]: reached Title with original progression (unlock_all=off)"
            ;;
        arcade_2b_play)
            sc="$tmp/sc_arcade_2b_play"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            run_route arcade_2b_play 1300 "$sc" ""
            log="$tmp/arcade_2b_play.log"
            grep -q "\[TIME CHECK:FreeSelectMusic\]" "$log" || {
                echo "FAIL [arcade_2b_play]: did not reach [TIME CHECK:FreeSelectMusic]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            grep -q "\[TIME CHECK:MainGame - Start\]" "$log" || {
                echo "FAIL [arcade_2b_play]: did not reach [TIME CHECK:MainGame - Start]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            echo "PASS [arcade_2b_play]: reached Arcade 2B gameplay and pause"
            ;;
        speed_pause)
            # the pause slider in Respect: R R R, L = +0.1 x3, -0.1 (the game alone moves it one index, 0.5x to 1.0x, per press)
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            opt_args="--speed respect"; run_route speed_pause 1700 "$sc" ""; opt_args=""
            LOG="$tmp/speed_pause.log"
            grep "^speed: \(song start\|pause\)" "$LOG" | tail -n 5 | sed 's/.*AV \([0-9]*\)\.\([0-9]\).*/\1\2/' | awk 'NR>1{printf "%d ", $1-p} {p=$1}' | grep -q '^1 1 1 -1 $' || { echo "FAIL [speed_pause]: the pause slider did not step +0.1 +0.1 +0.1 -0.1 from the song's AV" >&2; grep "^speed:" "$LOG" >&2; exit 1; }
            echo "PASS [speed_pause]: pause slider in steps of 0.1 (R R R L = +0.1 +0.1 +0.1 -0.1)"
            ;;
        season2_smoke)
            if [ ! -f "$s2_src/DATA.TPA" ]; then
                echo "FAIL [season2_smoke]: missing Season 2 DATA.TPA in $s2_src" >&2
                exit 1
            fi
            sc="$tmp/sc_season2_smoke"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            mkdir -p "$sc/ms/PSP/SAVEDATA/ULKS46190DAT"
            cp -a "$s2_src/." "$sc/ms/PSP/SAVEDATA/ULKS46190DAT/"
            run_route season2_smoke 750 "$sc" "trace_io"
            log="$tmp/season2_smoke.log"
            grep -q 'io: open "ms0:psp/savedata/ulks46190dat/data.tpa".*: ok' "$log" || {
                echo "FAIL [season2_smoke]: did not open ULKS46190DAT/DATA.TPA via ms0:" >&2
                grep -i "ulks46190dat" "$log" | head -n 10 >&2
                exit 1
            }
            grep -q "DATA_ALL_PACK : data.tpa" "$log" || {
                echo "FAIL [season2_smoke]: missing DATA_ALL_PACK : data.tpa" >&2
                exit 1
            }
            grep -q "\[TIME CHECK:FreeSelectMusic\]" "$log" || {
                echo "FAIL [season2_smoke]: did not reach [TIME CHECK:FreeSelectMusic]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            echo "PASS [season2_smoke]: loaded ULKS46190DAT/DATA.TPA and reached Music Select"
            ;;
        respect_original|respect_respect)
            mode="${r#respect_}"
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            opt_args="--speed $mode --fever $mode --score $mode"
            run_route "$r" 1300 "$sc" "" arcade_2b_play
            opt_args=""
            log="$tmp/$r.log"
            grep -q "options: speed=$mode fever=$mode score=$mode" "$log" || {
                echo "FAIL [$r]: host did not report options $mode" >&2
                exit 1
            }
            grep -q "\[TIME CHECK:MainGame - Start\]" "$log" || {
                echo "FAIL [$r]: did not reach [TIME CHECK:MainGame - Start]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            if [ "$mode" = respect ]; then
                grep -q "speed: song start AV" "$log" || {
                    echo "FAIL [$r]: Auto Velocity did not apply at song start" >&2
                    exit 1
                }
            else
                if grep -q "^speed:\|^fever:\|^score:" "$log"; then
                    echo "FAIL [$r]: Respect hooks active in original mode" >&2
                    exit 1
                fi
            fi
            echo "PASS [$r]: Arcade 2B gameplay with speed/fever/score=$mode"
            ;;
        respect_fever)
            # Auto Fever without the CE discount: the debug autoplay plays the first 4B song and the host POKEs the Fever gain table
            # (a measuring aid: x1 per hit is too slow for a short route) so the gauge fills at once; --fever respect must climb to x5
            # (level 4, gauge max 270) where the game's own Auto Fever (Fever+0x166) stops at x3. Addresses: CE-KR app 0x08003358 + 0x34824.
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            # the save of the prepared data, not boot_title's: with that one the route's menu keys land on a Fever-disabled mode (dis=1)
            if [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            elif [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            fi
            fv=$((0x08003358 + 0x34824))
            poke=$(printf '%X:1E0000:760;%X:32001E:760;%X:3C001E:760;%X:41011E:760;%X:46021E:760;%X:46041E:760' \
                $((fv + 0x28)) $((fv + 72)) $((fv + 0x5E)) $((fv + 0x74)) $((fv + 0x8A)) $((fv + 0xA0)))
            opt_args="--fever respect --speed original"
            EMOTIONALSENSE_METRO_AUTOPLAY=1 EMOTIONALSENSE_METRO_TRACE_RESPECT=1 EMOTIONALSENSE_METRO_POKE="$poke" \
                run_route "$r" 2300 "$sc" "" "$root/scripts/dump/play_4b.script"
            opt_args=""
            log="$tmp/$r.log"
            grep -q "fever: respect active (auto by trigger" "$log" || {
                echo "FAIL [$r]: the Fever Respect hook did not start" >&2
                exit 1
            }
            grep -q "fev(dis=0 auto=0 nos=1 rdy=[01] act=1 lvl=4 [0-9]*/270)" "$log" || {
                echo "FAIL [$r]: Fever did not reach x5 (level 4, gauge max 270)" >&2
                grep "respect_trace" "$log" | grep -o "fev([^)]*)" | sort -u | tail -n 8 >&2
                exit 1
            }
            if grep -q "auto=1" "$log"; then
                echo "FAIL [$r]: the native Auto Fever flag (the discounted path) was set" >&2
                exit 1
            fi
            echo "PASS [$r]: Auto Fever by trigger reached x5 (native flag would stop at x3)"
            ;;
        buttons_xbox|buttons_auto)
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            log="$tmp/$r.log"
            if [ "$r" = buttons_xbox ]; then
                opt_args="--buttons xbox"   # no --confirm cross: the route confirms with CIRCLE, which cross-confirm would make a cancel
                run_route buttons_xbox 700 "$sc" "" arcade_2b_play
            else
                # a faked controller kind (Xbox, then PlayStation at vblank 650): the symbols must follow
                opt_args="--buttons auto"
                export EMOTIONALSENSE_METRO_TEST_PAD="1@0,2@650"
                run_route buttons_auto 800 "$sc" "" buttons_auto
                unset EMOTIONALSENSE_METRO_TEST_PAD
            fi
            opt_args=""
            if [ "$r" = buttons_xbox ]; then
                grep -q "options: .*buttons=xbox confirm=circle" "$log" || {
                    echo "FAIL [$r]: host did not report buttons=xbox" >&2
                    exit 1
                }
                grep -q "buttons: style=xbox confirm=circle" "$log" || {
                    echo "FAIL [$r]: buttons hook did not apply" >&2
                    exit 1
                }
            else
                grep -q "options: .*buttons=auto" "$log" || {
                    echo "FAIL [$r]: host did not report buttons=auto" >&2
                    exit 1
                }
                xb=$(grep -n "buttons: style=xbox" "$log" | head -n 1 | cut -d: -f1)
                ps=$(grep -n "buttons: style=playstation" "$log" | tail -n 1 | cut -d: -f1)
                [ -n "$xb" ] && [ -n "$ps" ] && [ "$xb" -lt "$ps" ] || {
                    echo "FAIL [$r]: auto did not go Xbox -> PlayStation" >&2
                    grep "buttons:" "$log" >&2
                    exit 1
                }
            fi
            grep -q "\[TIME CHECK:FreeSelectMusic\]" "$log" || {
                echo "FAIL [$r]: did not reach [TIME CHECK:FreeSelectMusic]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            if [ "$renderer" = vulkan ]; then
                # the repaint is a Vulkan feature: the renderer logs its first repaints
                grep -q "glyph repaint: n=" "$log" || {
                    echo "FAIL [$r]: no glyph repaint in the log (the button rules did not act)" >&2
                    exit 1
                }
                echo "PASS [$r]: symbols repainted ($(grep -c 'glyph repaint: n=' "$log") logged)"
            else
                echo "PASS [$r]: hook ok (glyph repaint is checked only with METRO_RENDERER=vulkan)"
            fi
            ;;
        ce_gameover_pace|ce_pause_eq_pace)
            # R71: GAME OVER and the pause menu have no movie event flag and no vblank wait of their own: the main loop is paced by the pad read
            # (METRO_CTRL_READ_BLOCKS), 15..60 reads of the main guest thread per 30 vblanks from 90 vblanks into the song on
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            # the save of the prepared data, not boot_title's: with a brand-new one the route's menu keys do not reach GAME OVER
            if [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            elif [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            fi
            export EMOTIONALSENSE_METRO_HLE_THREAD=262144
            run_route "$r" 2300 "$sc" ""
            unset EMOTIONALSENSE_METRO_HLE_THREAD
            log="$tmp/$r.log"
            svb=$(sed -n 's/^scene: vb=\([0-9]*\) [0-9]* -> 25 .*/\1/p' "$log" | head -n 1)
            [ -n "$svb" ] || { echo "FAIL [$r]: the song did not start" >&2; exit 1; }
            if [ "$r" = ce_gameover_pace ]; then
                grep -q '^scene: vb=[0-9]* 25 -> 12 ' "$log" || { echo "FAIL [$r]: GAME OVER -> MUSIC SELECT did not happen" >&2; grep '^scene:' "$log" >&2; exit 1; }
            fi
            bad=$(grep '^hlethread: vb=' "$log" | awk -v v="$svb" '{split($2,a,"="); if (a[2] >= v + 90) { n = 0; for (i = 3; i <= NF; i++) if ($i ~ /^sceCtrlReadBufferPositive@40000=/) { split($i,b,"="); n = b[2] } if (n < 15 || n > 60) print a[2] ":" n } }' | head -n 3)
            [ -z "$bad" ] || { echo "FAIL [$r]: the main thread is not paced (vblank:reads per 30) $bad" >&2; exit 1; }
            echo "PASS [$r]: 15..60 pad reads per 30 vblanks"
            ;;
        hfps_120)
            sc="$tmp/sc_hfps_120"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            opt_args="--high-fps 120"
            run_route hfps_120 1300 "$sc" "" arcade_2b_play
            opt_args=""
            log="$tmp/hfps_120.log"
            grep -q "options: .*high_fps=on" "$log" || {
                echo "FAIL [hfps_120]: host did not report high_fps=on" >&2
                exit 1
            }
            grep -q "\[TIME CHECK:MainGame - Start\]" "$log" || {
                echo "FAIL [hfps_120]: did not reach [TIME CHECK:MainGame - Start]" >&2
                tail -n 30 "$log" >&2
                exit 1
            }
            echo "PASS [hfps_120]: Arcade 2B gameplay with --high-fps 120"
            ;;
        exit_dialog)
            sc="$tmp/sc_exit_dialog"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            # the route ends the game by itself (YES): run_route fails on any exit code but 0, which is the check
            run_route exit_dialog 800 "$sc" ""
            log="$tmp/exit_dialog.log"
            [ "$(grep -c '^exit: confirmation opened' "$log")" -eq 2 ] || {
                echo "FAIL [exit_dialog]: expected the box to open twice" >&2
                grep "^exit:\|^title:" "$log" >&2
                exit 1
            }
            grep -q '^exit: dialog closed, staying' "$log" && grep -q '^exit: yes, closing the game$' "$log" || {
                echo "FAIL [exit_dialog]: cancel did not close it, or YES did not close the game" >&2
                grep "^exit:" "$log" >&2
                exit 1
            }
            echo "PASS [exit_dialog]: Quit the game? opened, cancelled, opened, confirmed: exit code 0"
            ;;
        options_dialog)
            sc="$tmp/sc_options_dialog"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            run_route options_dialog 1100 "$sc" ""
            log="$tmp/options_dialog.log"
            for kv in 'speed": "respect' 'score": "respect' 'buttons": "xbox' 'audio_buf": "low'; do
                grep -q "\"$kv\"" "$sc/launcher.json" || {
                    echo "FAIL [options_dialog]: launcher.json lacks $kv" >&2
                    cat "$sc/launcher.json" >&2
                    exit 1
                }
            done
            grep -q '^options: speed = respect (live, saved)' "$log" && grep -q '^exit: yes, closing the game$' "$log" || {
                echo "FAIL [options_dialog]: the live change was not applied, or the game did not close" >&2
                grep "^options:\|^exit:" "$log" >&2
                exit 1
            }
            echo "PASS [options_dialog]: four options changed in three tabs, launcher.json updated, exit code 0"
            ;;
        options_restart)
            sc="$tmp/sc_options_restart"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            log="$tmp/options_restart.log"
            rc=0
            env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy EMOTIONALSENSE_METRO_LOG=1 EMOTIONALSENSE_LAUNCHER_BACK=1 \
                EMOTIONALSENSE_METRO_SCRIPT="@$routes_dir/options_restart.script" \
                "$game" --data "$sc" --renderer "$renderer" --frames 900 >"$log" 2>&1 || rc=$?
            [ "$rc" -eq 76 ] || {
                echo "FAIL [options_restart]: exit code $rc, expected 76 (Restart the game)" >&2
                grep "^options:\|^exit:" "$log" >&2
                exit 1
            }
            echo "PASS [options_restart]: Restart the game exits with code 76"
            ;;
        tex_upscale)
            sc="$tmp/sc_tex_upscale"
            mk_scratch "$sc"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then
                cp -a "$saved_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                cp -a "$abs_data/ms/." "$sc/ms/"
            fi
            opt_args="--tex-pack on --tex-filter lanczos"
            run_route tex_upscale 950 "$sc" "" boot_title
            opt_args=""
            log="$tmp/tex_upscale.log"
            grep -q "options: .*tex_pack=on tex_filter=lanczos" "$log" || {
                echo "FAIL [tex_upscale]: host did not report tex_pack=on tex_filter=lanczos" >&2
                exit 1
            }
            [ -d "$sc/texpack" ] && [ -d "$sc/texqueue" ] || {
                echo "FAIL [tex_upscale]: missing texpack/ or texqueue/ directory" >&2
                exit 1
            }
            echo "PASS [tex_upscale]: Title reached with --tex-pack on --tex-filter lanczos"
            ;;
        bs_boot_title|bs_arcade_2b_play)
            [ -n "$bs_data" ] || { echo "error: route $r needs METRO_CHECK_BS_DATA (a prepared bs_kr directory)" >&2; exit 2; }
            ce_abs="$abs_data"; ce_game="$game"; abs_data="$bs_abs"; game="$bs_game"
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            if [ "$r" = bs_boot_title ]; then
                # first run of the Black Square: no SD.BIN: scenes 0 (opening) -> 1 -> 2 (profile name) -> 29 (save) -> 3 (title)
                run_route bs_boot_title 1000 "$sc" "trace_io"
                log="$tmp/bs_boot_title.log"
                grep -q "^scene: vb=[0-9]* [0-9]* -> 3 " "$log" || {
                    echo "FAIL [bs_boot_title]: did not reach the title scene (3)" >&2
                    grep "^scene:" "$log" >&2
                    exit 1
                }
                if [ -d "$sc/ms/PSP/SAVEDATA" ]; then
                    mkdir -p "$tmp/saved_bs_ms"
                    cp -a "$sc/ms/." "$tmp/saved_bs_ms/"
                else
                    echo "FAIL [bs_boot_title]: no SD.BIN created" >&2
                    exit 1
                fi
                echo "PASS [bs_boot_title]: opening skipped, title reached, profile created (SD.BIN)"
            else
                if [ -d "$tmp/saved_bs_ms/PSP/SAVEDATA" ]; then
                    cp -a "$tmp/saved_bs_ms/." "$sc/ms/"
                elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then
                    cp -a "$abs_data/ms/." "$sc/ms/"
                else
                    echo "FAIL [bs_arcade_2b_play]: needs a profile: run bs_boot_title first or prepare ms/ in the bs_kr data" >&2
                    exit 1
                fi
                # ~100 s song: title -> mode list -> music select (12) -> MainGame (25) -> Result (26); the anti-copy check runs at the start
                run_route bs_arcade_2b_play 6900 "$sc" "trace_io"
                log="$tmp/bs_arcade_2b_play.log"
                for sc_id in 12 25 26; do
                    grep -q "^scene: vb=[0-9]* [0-9]* -> $sc_id " "$log" || {
                        echo "FAIL [bs_arcade_2b_play]: did not reach scene $sc_id" >&2
                        grep "^scene:" "$log" >&2
                        exit 1
                    }
                done
                grep -q "io: ioctl raw read lba=[0-9]* sectors=1" "$log" || {
                    echo "FAIL [bs_arcade_2b_play]: the anti-copy raw read did not run" >&2
                    exit 1
                }
                ! grep -q '^tribute:' "$log" || { echo "FAIL [bs_arcade_2b_play]: the tribute fired on another song" >&2; exit 1; }
                echo "PASS [bs_arcade_2b_play]: title, music select, a full 4B song and the Result screen (anti-copy read ok)"
            fi
            abs_data="$ce_abs"; game="$ce_game"
            ;;
        bs_exit_dialog|bs_options_dialog|bs_audio_offset|bs_supersonic|bs_speed_pause|bs_buttons_xbox|bs_buttons_footer|bs_buttons_cross|bs_analog_intro|bs_key_match|bs_green_notes|bs_opening_hit|bs_sos_full|bs_sos_full_free|bs_bga_end|bs_fever|bs_link_disc|bs_option_cancel)
            [ -n "$bs_data" ] || { echo "error: route $r needs METRO_CHECK_BS_DATA (a prepared bs_kr directory)" >&2; exit 2; }
            ce_abs="$abs_data"; ce_game="$game"; abs_data="$bs_abs"; game="$bs_game"
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            if [ -d "$tmp/saved_bs_ms/PSP/SAVEDATA" ]; then cp -a "$tmp/saved_bs_ms/." "$sc/ms/"
            elif [ -d "$abs_data/ms/PSP/SAVEDATA" ]; then cp -a "$abs_data/ms/." "$sc/ms/"
            else echo "FAIL [$r]: needs a profile: run bs_boot_title first or prepare ms/ in the bs_kr data" >&2; exit 1; fi
            case "$r" in
            bs_link_disc)
                # Link Disc (R75): the data folder laid out as a player's (<ce>/editions/bs_kr) so the game finds the Clazziquai disc.
                # The game installs ULKS46189LINK from its linkdata/, asks for the Clazziquai UMD (the host swaps disc0:), and a song
                # of that disc plays. Every installed file must be the disc's own (a truncating open once left zeros).
                mkdir -p "$sc/link/editions/bs_kr"
                ln -s "$ce_abs/disc" "$sc/link/disc"; cp "$ce_abs/disc_lba.txt" "$sc/link/disc_lba.txt"
                ln -s "$abs_data/disc" "$sc/link/editions/bs_kr/disc"; ln -s "$abs_data/module" "$sc/link/editions/bs_kr/module"
                cp "$abs_data/disc_lba.txt" "$sc/link/editions/bs_kr/disc_lba.txt"
                opt_args="--ms $sc/ms --confirm circle"; run_route bs_link_disc 3400 "$sc/link/editions/bs_kr" ""; opt_args=""
                log="$tmp/bs_link_disc.log"
                grep -q '^link disc: disc0: is now the Clazziquai disc$' "$log" || { echo "FAIL [bs_link_disc]: the disc was not swapped" >&2; grep '^scene:' "$log" >&2; exit 1; }
                grep -q '^scene: vb=[0-9]* [0-9]* -> 25 ' "$log" || { echo "FAIL [bs_link_disc]: no song started in Link Disc mode" >&2; grep '^scene:' "$log" >&2; exit 1; }
                n=0; bad=0
                for f in "$sc"/ms/PSP/SAVEDATA/ULKS46189LINK/*; do
                    num=$(basename "$f" | tr -cd '0-9'); n=$((n+1))
                    cmp -s "$f" "$sc/link/editions/bs_kr/disc/PSP_GAME/USRDIR/linkdata/linkdata$num.tpk" || bad=$((bad+1))
                done
                [ "$n" -eq 61 ] && [ "$bad" -eq 0 ] || { echo "FAIL [bs_link_disc]: $n files installed, $bad differ from the disc" >&2; exit 1; }
                echo "PASS [bs_link_disc]: 61 link files installed as on the disc, disc swapped, a Clazziquai song played"
                ;;
            bs_exit_dialog)
                # the options box and the quit box work on the title scene of the Black Square as in the CE (same routes)
                run_route bs_exit_dialog 800 "$sc" "" exit_dialog
                grep -q '^exit: yes, closing the game$' "$tmp/bs_exit_dialog.log" || { echo "FAIL [bs_exit_dialog]: the game did not close by itself" >&2; exit 1; }
                echo "PASS [bs_exit_dialog]: Black Square title -> quit box -> exit code 0"
                ;;
            bs_option_cancel)
                # the game's own OPTION screen runs inside the title scene: its back must not open our quit box (one box only, from the carousel)
                run_route bs_option_cancel 900 "$sc" "" bs_option_cancel
                [ "$(grep -c '^exit: confirmation opened' "$tmp/bs_option_cancel.log")" -eq 1 ] || { echo "FAIL [bs_option_cancel]: expected one quit box (carousel only)" >&2; grep '^exit:\|^title:' "$tmp/bs_option_cancel.log" >&2; exit 1; }
                echo "PASS [bs_option_cancel]: OPTION screen levels did not open the quit box; the carousel cancel off OPTION did"
                ;;
            bs_options_dialog)
                run_route bs_options_dialog 1100 "$sc" "" options_dialog
                for kv in 'speed": "respect' 'score": "respect' 'buttons": "xbox' 'audio_buf": "low'; do
                    grep -q "\"$kv\"" "$sc/launcher.json" || { echo "FAIL [bs_options_dialog]: launcher.json lacks $kv" >&2; exit 1; }
                done
                grep -q '^options: speed = respect (live, saved)' "$tmp/bs_options_dialog.log" && grep -q '^exit: yes, closing the game$' "$tmp/bs_options_dialog.log" || { echo "FAIL [bs_options_dialog]: the live change was not applied, or the game did not close" >&2; exit 1; }
                echo "PASS [bs_options_dialog]: options changed in the Black Square, launcher.json updated, exit code 0"
                ;;
            bs_audio_offset)
                # ScorePlayer tick (MainGame + 0x2E7B8 + 0x256C) at vblank 720 of the same song, offset 0 and 200 ms: 200 ms is 0.48 ticks/ms * 200 = 96 ticks at 150 BPM
                export EMOTIONALSENSE_METRO_PEEK='*1403D8+2E7B8+256C'
                opt_args="--audio-offset 0"; run_route bs_audio_offset0 760 "$sc" "" bs_supersonic_select
                opt_args="--audio-offset 200"; run_route bs_audio_offset200 760 "$sc" "" bs_supersonic_select
                opt_args=""; unset EMOTIONALSENSE_METRO_PEEK
                t0=$(sed -n 's/^peek: vb=750 .*=\([0-9A-F]*\)$/\1/p' "$tmp/bs_audio_offset0.log")
                t1=$(sed -n 's/^peek: vb=750 .*=\([0-9A-F]*\)$/\1/p' "$tmp/bs_audio_offset200.log")
                [ -n "$t0" ] && [ -n "$t1" ] || { echo "FAIL [bs_audio_offset]: no tick read at vblank 750" >&2; exit 1; }
                diff=$((0x$t0 - 0x$t1))   # SuperSonic, 156 BPM: 0.4992 ticks/ms * 200 ms = 99.8 ticks
                [ "$diff" -ge 94 ] && [ "$diff" -le 106 ] || { echo "FAIL [bs_audio_offset]: tick $t0 without, $t1 with 200 ms: difference $diff, expected ~100" >&2; exit 1; }
                echo "PASS [bs_audio_offset]: --audio-offset 200 delays the score by $diff ticks (expected 99.8 at 156 BPM = 200 ms)"
                ;;
            bs_analog_intro|bs_green_notes)
                # R42: ScorePlayer volume (MainGame + 0x2E7B8 + 0x257C) and the BREAK count (+ 0x343F8 + 0x168) of SuperSonic's first seconds, original then
                # with the option: the original starts muted (-5000) and the unplayed opening note is a BREAK at vblank ~786; with the option the music is not muted
                # (and for the analog opening the note is gone: no BREAK, the Judge's copy is skipped). The look of the lane is in docs/bs-play-options.md.
                unset m0 m1 t0 t1
                if [ "$r" = bs_analog_intro ]; then opt=--analog-intro; alt=skip; else opt=--green-notes; alt=normal; fi
                export EMOTIONALSENSE_METRO_PEEK='*1403D8+2E7B8+257C,*1403D8+343F8+168,*1403D8+2E7B8+256C'
                run_route ${r}_original 900 "$sc" "" bs_supersonic_select
                opt_args="$opt $alt"; run_route ${r}_option 900 "$sc" "" bs_supersonic_select; opt_args=""
                unset EMOTIONALSENSE_METRO_PEEK
                for n in original option; do
                    for vb in 810 900; do
                        l="$tmp/${r}_$n.log"
                        eval "${n}_vol_$vb=\$(grep '^peek: vb=$vb ' \"\$l\" | grep -o '2E7B8+257C=[0-9A-F]*' | cut -d= -f2)"
                        eval "${n}_brk_$vb=\$(grep '^peek: vb=$vb ' \"\$l\" | grep -o '343F8+168=[0-9A-F]*' | cut -d= -f2)"
                    done
                done
                [ "$original_vol_810" = FFFFEC78 ] && [ "$original_vol_900" = FFFFEC78 ] || { echo "FAIL [$r]: original not muted (volume $original_vol_810 / $original_vol_900, expected FFFFEC78)" >&2; exit 1; }
                [ "$original_brk_810" = 00000001 ] || { echo "FAIL [$r]: original: the unplayed opening note should be 1 BREAK, got $original_brk_810" >&2; exit 1; }
                # R44: with green_notes=normal nothing mutes the music, an unplayed opening (a BREAK, still judged) included
                want=00000000
                [ "$option_vol_810" = $want ] && [ "$option_vol_900" = $want ] || { echo "FAIL [$r]: with $opt $alt the volume is $option_vol_810 / $option_vol_900 (expected $want)" >&2; exit 1; }
                if [ "$r" = bs_analog_intro ]; then
                    [ "$option_brk_900" = 00000000 ] || { echo "FAIL [$r]: the opening note was still judged (BREAK $option_brk_900)" >&2; exit 1; }
                    grep -q '^bsplay: opening note skipped' "$tmp/${r}_option.log" || { echo "FAIL [$r]: the opening was not skipped (no log line)" >&2; exit 1; }
                    # the opening's silence: the BGM output and the score clock jump together (R42): the score tick at vblank 780 is ~1250 ticks (2.5 s) ahead
                    grep -q '^bsplay: BGM arrived at' "$tmp/${r}_option.log" || { echo "FAIL [$r]: no skip of the opening's silence (no 'BGM arrived' line)" >&2; exit 1; }
                    t0=$(grep '^peek: vb=780 ' "$tmp/${r}_original.log" | grep -o '2E7B8+256C=[0-9A-F]*' | cut -d= -f2)
                    t1=$(grep '^peek: vb=780 ' "$tmp/${r}_option.log" | grep -o '2E7B8+256C=[0-9A-F]*' | cut -d= -f2)
                    [ $((0x$t1 - 0x$t0)) -ge 1200 ] || { echo "FAIL [$r]: score tick at vblank 780: $t0 original, $t1 skipped (expected >= 1200 ahead)" >&2; exit 1; }
                else
                    # the greens in the middle of the song (R42): with the opening skipped, the first missed green mutes; with normal it does not
                    export EMOTIONALSENSE_METRO_PEEK='*1403D8+2E7B8+257C'
                    opt_args="--analog-intro skip"; run_route ${r}_mid_original 1300 "$sc" "" bs_supersonic_select
                    opt_args="--analog-intro skip $opt $alt"; run_route ${r}_mid_option 1300 "$sc" "" bs_supersonic_select; opt_args=""
                    unset EMOTIONALSENSE_METRO_PEEK
                    m0=$(grep '^peek: vb=1260 ' "$tmp/${r}_mid_original.log" | grep -o '257C=[0-9A-F]*' | cut -d= -f2)
                    m1=$(grep '^peek: vb=1260 ' "$tmp/${r}_mid_option.log" | grep -o '257C=[0-9A-F]*' | cut -d= -f2)
                    [ "$m0" = FFFFEC78 ] && [ "$m1" = 00000000 ] || { echo "FAIL [$r]: mid-song volume at vblank 1260: $m0 original (expected FFFFEC78), $m1 with $opt $alt (expected 0)" >&2; exit 1; }
                fi
                echo "PASS [$r]: original muted (BREAK $original_brk_810), with $opt $alt volume 0 and BREAK $option_brk_900${m0:+; mid-song green missed: $m0 -> $m1}${t1:+; score tick at vb 780: $t0 -> $t1}"
                ;;
            bs_opening_hit)
                # R44: with green_notes=normal the opening note ("Try your ability") stays what the game made it: hit with the analog stick it plays the voice
                # (one more SAS KeyOn than the same run without the hit) and is no BREAK. As the type-5 note it had no image and no voice.
                export EMOTIONALSENSE_METRO_AUTOPLAY=1 PSPRECOMP_TRACE_SAS=1 EMOTIONALSENSE_METRO_PEEK='*1403D8+343F8+168'
                opt_args="--green-notes normal"
                run_route bs_opening_hit_voice 830 "$sc" "" bs_opening_hit
                run_route bs_opening_hit_none 830 "$sc" "" bs_supersonic_select
                opt_args=""; unset EMOTIONALSENSE_METRO_AUTOPLAY PSPRECOMP_TRACE_SAS EMOTIONALSENSE_METRO_PEEK
                k1=$(grep -c '^sas: KeyOn' "$tmp/bs_opening_hit_voice.log" || true); k0=$(grep -c '^sas: KeyOn' "$tmp/bs_opening_hit_none.log" || true)
                [ "$k1" -eq $((k0 + 1)) ] || { echo "FAIL [bs_opening_hit]: SAS KeyOn $k1 with the hit, $k0 without (expected one more: the voice)" >&2; exit 1; }
                echo "PASS [bs_opening_hit]: with --green-notes normal the opening note's hit plays the voice (KeyOn $k0 -> $k1)"
                ;;
            bs_key_match)
                # R42: the first 14 taps of SuperSonic are pressed with the neighbouring column's button: the original BS-KR counts every one, in any tier from
                # 1% to MAX 100% (counts[2..12]; R74: a few vblanks of drift in the song start move the tier), strict gives none (BREAK, as in BS-JP). The route is generated from the running chart (gen_bs_wrongkeys.py, nothing stored).
                export EMOTIONALSENSE_METRO_MEMDUMP="80036A8:38000:845:$tmp/bs_mg.bin"
                run_route bs_key_match_dump 850 "$sc" "" bs_supersonic_select
                unset EMOTIONALSENSE_METRO_MEMDUMP
                [ -s "$tmp/bs_mg.bin" ] || { echo "FAIL [bs_key_match]: no MainGame dump" >&2; exit 1; }
                svb=$(sed -n 's/^scene: vb=\([0-9]*\) [0-9]* -> 25 (app 0x080036A8)$/\1/p' "$tmp/bs_key_match_dump.log" | head -n 1)
                [ -n "$svb" ] || { echo "FAIL [bs_key_match]: the song did not start" >&2; exit 1; }
                python3 "$routes_dir/gen_bs_wrongkeys.py" "$tmp/bs_mg.bin" "$svb" "$routes_dir/bs_supersonic_select.script" 14 > "$tmp/bs_wrongkeys.script"
                export EMOTIONALSENSE_METRO_PEEK="$(python3 -c "print(','.join('*1403D8+%X' % (0x343F8 + o) for o in range(0x16C, 0x198, 4)))")"
                run_route bs_key_match_original 1450 "$sc" "" "$tmp/bs_wrongkeys.script"
                opt_args="--key-match strict"; run_route bs_key_match_strict 1450 "$sc" "" "$tmp/bs_wrongkeys.script"; opt_args=""
                unset EMOTIONALSENSE_METRO_PEEK
                for n in original strict; do
                    line=$(grep '^peek: vb=1440 ' "$tmp/bs_key_match_$n.log") || { echo "FAIL [bs_key_match]: $n: no judgment counters at vb 1440" >&2; exit 1; }
                    eval "$(echo "$line" | grep -o '+[0-9A-F]*=[0-9A-F]*' | cut -d= -f2 | python3 -c 'import sys; v = [int(x, 16) for x in sys.stdin.read().split()]; print("hits_'"$n"'=%d max_'"$n"'=%d" % (sum(v), v[-1]) if len(v) == 11 else "false")')" \
                        || { echo "FAIL [bs_key_match]: $n: expected 11 judgment counters" >&2; exit 1; }
                done
                [ "$hits_original" -ge 10 ] || { echo "FAIL [bs_key_match]: original: wrong keys counted $hits_original notes, expected >= 10" >&2; exit 1; }
                [ "$hits_strict" -eq 0 ] || { echo "FAIL [bs_key_match]: strict: wrong keys still counted $hits_strict notes" >&2; exit 1; }
                echo "PASS [bs_key_match]: wrong keys: original counts $hits_original notes ($max_original at MAX 100%), strict counts $hits_strict (BREAK)"
                ;;
            bs_supersonic)
                # a whole SuperSonic (4B): the chart is read from the running game and played (gen_bs_hits.py, nothing stored), with Respect speed and score:
                # the Panamaman tribute (UI fade, held end, text), the Result screen and the Respect score; unlock-all applies
                export EMOTIONALSENSE_METRO_MEMDUMP="80036A8:38000:845:$tmp/bs_mg.bin"
                run_route bs_supersonic_dump 850 "$sc" "" bs_supersonic_select
                unset EMOTIONALSENSE_METRO_MEMDUMP
                [ -s "$tmp/bs_mg.bin" ] || { echo "FAIL [bs_supersonic]: no MainGame dump" >&2; exit 1; }
                svb=$(sed -n 's/^scene: vb=\([0-9]*\) [0-9]* -> 25 (app 0x080036A8)$/\1/p' "$tmp/bs_supersonic_dump.log" | head -n 1)
                [ -n "$svb" ] || { echo "FAIL [bs_supersonic]: the song did not start (scene 25 at 0x080036A8)" >&2; exit 1; }
                python3 "$routes_dir/gen_bs_hits.py" "$tmp/bs_mg.bin" "$svb" "$routes_dir/bs_supersonic_select.script" > "$tmp/bs_hits.script"
                opt_args="--speed respect --score respect"
                run_route bs_supersonic 7500 "$sc" "" "$tmp/bs_hits.script"
                opt_args=""
                log="$tmp/bs_supersonic.log"
                for pat in 'unlock: applied' 'speed: song start AV' 'tribute: UI fade started (fixed tick)' 'tribute: stage ended, holding' 'tribute: hold over' '^scene: vb=[0-9]* 25 -> 26 '; do
                    grep -q -- "$pat" "$log" || { echo "FAIL [bs_supersonic]: missing '$pat'" >&2; grep "^tribute:\|^scene:\|^score:" "$log" >&2; exit 1; }
                done
                sc_line=$(grep '^score: respect result ' "$log" | tail -n 1)
                [ -n "$sc_line" ] || { echo "FAIL [bs_supersonic]: no Respect result score" >&2; exit 1; }
                echo "PASS [bs_supersonic]: whole SuperSonic: tribute fade, held end, text, Result; $sc_line"
                ;;
            bs_fever)
                # R71: SuperSonic played from its own chart, with the Fever effector x5 (0x1ACDF4 = 1; a new save has it OFF: no Fever at all)
                # and the gauge target shrunk to 4 (test aids, POKE). original + CROSS presses: the Fever starts; respect, no press: it starts
                # by itself and the lane speed stays; original, no press: it never starts.
                # The speed check does not tell the hook apart: with this effector the game keeps NO_SPEEDUP = 1 under original Fever too.
                export EMOTIONALSENSE_METRO_MEMDUMP="80036A8:38000:845:$tmp/bs_fv.bin"
                run_route bs_fever_dump 850 "$sc" "" bs_supersonic_select
                unset EMOTIONALSENSE_METRO_MEMDUMP
                svb=$(sed -n 's/^scene: vb=\([0-9]*\) [0-9]* -> 25 (app 0x080036A8)$/\1/p' "$tmp/bs_fever_dump.log" | head -n 1)
                [ -n "$svb" ] && [ -s "$tmp/bs_fv.bin" ] || { echo "FAIL [bs_fever]: the song did not start" >&2; exit 1; }
                python3 "$routes_dir/gen_bs_hits.py" "$tmp/bs_fv.bin" "$svb" "$routes_dir/bs_supersonic_select.script" > "$tmp/bs_fv_hits.script"
                { cat "$tmp/bs_fv_hits.script"; for v in $(seq 1100 90 2900); do echo "$v:4000:4"; done; } > "$tmp/bs_fv_cross.script"
                export EMOTIONALSENSE_METRO_TRACE_RESPECT=1 EMOTIONALSENSE_METRO_POKE="1ACDF4:1:560:*;8037F98:4:900:*"
                opt_args="--fever original"; run_route bs_fever_button 3000 "$sc" "" "$tmp/bs_fv_cross.script"
                opt_args="--fever respect"; run_route bs_fever_auto 3000 "$sc" "" "$tmp/bs_fv_hits.script"
                opt_args="--fever original"; run_route bs_fever_none 3000 "$sc" "" "$tmp/bs_fv_hits.script"
                export EMOTIONALSENSE_METRO_POKE="1ACDF4:3:560:*;8037F98:4:900:*"
                opt_args="--fever respect"; run_route bs_fever_x7 3000 "$sc" "" "$tmp/bs_fv_hits.script"
                grep -q ' act=1 lvl=[2-9] ' "$tmp/bs_fever_x7.log" || { echo "FAIL [bs_fever]: the x7 effector did not start and level up under --fever respect" >&2; exit 1; }
                # the AUTO x5 effector (2) keeps the game's own auto: the level must climb (a hand-fired trigger left it at 0)
                export EMOTIONALSENSE_METRO_POKE="1ACDF4:2:560:*;8037F98:4:900:*"
                opt_args="--fever respect"; run_route bs_fever_auto5 3000 "$sc" "" "$tmp/bs_fv_hits.script"
                opt_args=""; unset EMOTIONALSENSE_METRO_TRACE_RESPECT EMOTIONALSENSE_METRO_POKE
                grep -q ' act=1 ' "$tmp/bs_fever_button.log" || { echo "FAIL [bs_fever]: CROSS with a full gauge did not start the Fever" >&2; exit 1; }
                grep -q ' act=1 ' "$tmp/bs_fever_auto.log" || { echo "FAIL [bs_fever]: --fever respect did not start the Fever by itself" >&2; exit 1; }
                ! grep -q ' act=1 ' "$tmp/bs_fever_none.log" || { echo "FAIL [bs_fever]: the Fever started with --fever original and no press" >&2; exit 1; }
                n=$(sed -n 's/^respect_trace: .* tgt=\([0-9.]*\) .*/\1/p' "$tmp/bs_fever_auto.log" | grep -vx '1.0000' | sort -u | wc -l)
                [ "$n" -eq 1 ] || { echo "FAIL [bs_fever]: the lane speed changed under --fever respect ($n values)" >&2; exit 1; }
                grep -q ' act=1 lvl=[2-9] ' "$tmp/bs_fever_auto5.log" || { echo "FAIL [bs_fever]: the AUTO x5 effector did not level up under --fever respect" >&2; exit 1; }
                echo "PASS [bs_fever]: CROSS starts the Fever, respect starts it by itself at the same lane speed, original alone does not, AUTO x5 and x7 level up"
                ;;
            bs_bga_end)
                # R50: after the background video ends the main loop must stay paced (sceCtrlReadBufferPositive waits for the vblank sample, as on the
                # firmware): ~1 read per vblank. Before the fix Judge::Update ran ~600x per vblank and the hold ticks exploded the combo. Plays the
                # SON OF SUN full version (the BGA ends ~108 s into the song, the notes go on to 185 s) with hits generated from the running chart, the
                # life held at 150 by POKE (test aid, BS-KR MainGame+0x34554/+0x320B4) and looks at the main guest thread's reads per 30 vblanks.
                export EMOTIONALSENSE_METRO_MEMDUMP="80036A8:38000:1550:$tmp/bs_bga.bin"
                run_route bs_bga_end_dump 1560 "$sc" "" bs_sos_full_free
                unset EMOTIONALSENSE_METRO_MEMDUMP
                [ -s "$tmp/bs_bga.bin" ] || { echo "FAIL [bs_bga_end]: no MainGame dump" >&2; exit 1; }
                svb=$(sed -n 's/^scene: vb=\([0-9]*\) [0-9]* -> 25 (app 0x080036A8)$/\1/p' "$tmp/bs_bga_end_dump.log" | head -n 1)
                [ -n "$svb" ] || { echo "FAIL [bs_bga_end]: the song did not start" >&2; exit 1; }
                python3 "$routes_dir/gen_bs_hits.py" "$tmp/bs_bga.bin" "$svb" "$routes_dir/bs_sos_full_free.script" > "$tmp/bs_bga_hits.script"
                export EMOTIONALSENSE_METRO_TRACE_MPEG=1 EMOTIONALSENSE_METRO_HLE_THREAD=262144 EMOTIONALSENSE_METRO_PEEK='*1403D8+3453C'
                export EMOTIONALSENSE_METRO_POKE="8037BFC:43160000:1600:*;803575C:43160000:1600:*"
                run_route bs_bga_end 9300 "$sc" "" "$tmp/bs_bga_hits.script"
                unset EMOTIONALSENSE_METRO_TRACE_MPEG EMOTIONALSENSE_METRO_HLE_THREAD EMOTIONALSENSE_METRO_PEEK EMOTIONALSENSE_METRO_POKE
                log="$tmp/bs_bga_end.log"
                last=$(grep '^mpegrate\[' "$log" | grep -v 'avcau=0 ' | tail -n 1 | sed 's/^mpegrate\[\([0-9]*\)\].*/\1/')
                [ -n "$last" ] && [ "$last" -gt 3000 ] || { echo "FAIL [bs_bga_end]: no background video decoded (last avcau at '$last')" >&2; exit 1; }
                [ "$last" -lt 8800 ] || { echo "FAIL [bs_bga_end]: the video did not end before vblank 8800 (last $last)" >&2; exit 1; }
                bad=$(grep '^hlethread: vb=' "$log" | awk -v v="$last" '{split($2,a,"="); if (a[2] >= v + 90 && a[2] <= 9200) { n = 0; for (i = 3; i <= NF; i++) if ($i ~ /^sceCtrlReadBufferPositive@40000=/) { split($i,b,"="); n = b[2] } if (n < 15 || n > 60) print a[2] ":" n } }' | head -n 3)
                [ -z "$bad" ] || { echo "FAIL [bs_bga_end]: the main thread is not paced after the video end (vblank:reads per 30) $bad" >&2; exit 1; }
                mx=$(grep '^peek: vb=' "$log" | awk -v v="$last" '{split($2,a,"="); if (a[2] >= v) { c = strtonum("0x" substr($3, index($3, "=") + 1)); if (c > m) m = c } } END { print m + 0 }')
                [ "$mx" -lt 400 ] || { echo "FAIL [bs_bga_end]: combo $mx after the video end (the hold ticks ran away)" >&2; exit 1; }
                echo "PASS [bs_bga_end]: video ends at vblank $last, the main thread keeps 15..60 pad reads per 30 vblanks and the combo peaks at $mx (< 400)"
                ;;
            bs_sos_full|bs_sos_full_free)
                # Son of Sun (full version) in the Arcade (R43): 4B FX Stage I, 5 DOWNs reach the original, one more the full version (its own title,
                # level 13, the original's disc art), CIRCLE plays it. The song byte (0x1A9B89) must read 48 while scene 25 runs. With METRO_SHOT_DIR
                # set (and METRO_RENDERER=software) the two select screens are captured.
                # bs_sos_full_free: the same in FREESTYLE 4B (R43 fix; the game leaves the full out of that list): 23 DOWNs, CIRCLE
                scr=bs_sos_full; [ "$r" = bs_sos_full_free ] && scr=bs_sos_full_free
                export EMOTIONALSENSE_METRO_PEEK="1a9b89"
                if [ -n "${METRO_SHOT_DIR:-}" ]; then export EMOTIONALSENSE_METRO_SHOT="840,980" EMOTIONALSENSE_METRO_SHOT_DIR="$METRO_SHOT_DIR/$r"; mkdir -p "$METRO_SHOT_DIR/$r"; fi
                run_route "$r" 1600 "$sc" "trace_io" "$scr"
                unset EMOTIONALSENSE_METRO_PEEK EMOTIONALSENSE_METRO_SHOT EMOTIONALSENSE_METRO_SHOT_DIR
                log="$tmp/$r.log"
                grep -q "^scene: vb=[0-9]* [0-9]* -> 25 " "$log" || { echo "FAIL [$r]: no song started (scene 25)" >&2; grep "^scene:" "$log" >&2; exit 1; }
                song=$(grep "^peek: vb=1[2-5][0-9][0-9] " "$log" | tail -n 1 | sed 's/.*1a9b89=\([0-9a-f]*\).*/\1/')
                grep -q "^son of sun full: song [0-9]* after [0-9]* in [1-9][0-9]* lists" "$log" || { echo "FAIL [$r]: no 'son of sun full:' line" >&2; grep "son of sun" "$log" >&2; exit 1; }
                grep -q -- "-> virtual" "$log" || { echo "FAIL [$r]: data.tpa was not served by the overlay" >&2; exit 1; }
                [ "$(printf '%s' "$song" | tail -c 2)" = 30 ] || { echo "FAIL [$r]: the song byte is '$song', expected ..30 (48 = the full version)" >&2; exit 1; }
                echo "PASS [$r]: $(grep '^son of sun full:' "$log" | cut -c1-110); the full version (song 48) plays from the $([ "$r" = bs_sos_full_free ] && echo Freestyle || echo Arcade) list"
                ;;
            bs_speed_pause)
                # the pause slider in Respect, as speed_pause (the BS's widget: update 0x71C28, step 0x718A4)
                opt_args="--speed respect"; run_route bs_speed_pause 1300 "$sc" ""; opt_args=""
                LOG="$tmp/bs_speed_pause.log"
                grep "^speed: \(song start\|pause\)" "$LOG" | tail -n 5 | sed 's/.*AV \([0-9]*\)\.\([0-9]\).*/\1\2/' | awk 'NR>1{printf "%d ", $1-p} {p=$1}' | grep -q '^1 1 1 -1 $' || { echo "FAIL [bs_speed_pause]: the pause slider did not step +0.1 +0.1 +0.1 -0.1 from the song's AV" >&2; grep "^speed:" "$LOG" >&2; exit 1; }
                echo "PASS [bs_speed_pause]: pause slider in steps of 0.1 (R R R L = +0.1 +0.1 +0.1 -0.1)"
                ;;
            bs_buttons_xbox)
                # Club Tour map and the club's music select with the Xbox symbols (R34: rules of game/editions/bs_kr_glyphs.inc); the repaint is Vulkan only
                opt_args="--buttons xbox"; run_route bs_buttons_xbox 780 "$sc" ""; opt_args=""
                log="$tmp/bs_buttons_xbox.log"
                grep -q "buttons: style=xbox confirm=circle" "$log" || { echo "FAIL [bs_buttons_xbox]: buttons hook did not apply" >&2; exit 1; }
                grep -q "^scene: vb=[0-9]* [0-9]* -> 17 " "$log" || { echo "FAIL [bs_buttons_xbox]: did not reach the club's music select (17)" >&2; grep "^scene:" "$log" >&2; exit 1; }
                if [ "$renderer" = vulkan ]; then
                    grep -q "glyph repaint: n=" "$log" || { echo "FAIL [bs_buttons_xbox]: no glyph repaint in the log" >&2; exit 1; }
                    echo "PASS [bs_buttons_xbox]: symbols repainted ($(grep -c 'glyph repaint: n=' "$log") logged)"
                else
                    echo "PASS [bs_buttons_xbox]: hook ok (glyph repaint is checked only with METRO_RENDERER=vulkan)"
                fi
                ;;
            bs_buttons_footer)
                # R51: the Freestyle select footer (scene 12) is its own texture (0x7c7bf6a9c73e5e82); a frame with --buttons steamdeck must differ from the
                # PlayStation one over the footer (bottom right fifth), and the log must name that texture in a glyph repaint. Vulkan only (the repaint is there).
                if [ "$renderer" != vulkan ]; then echo "PASS [bs_buttons_footer]: skipped (the glyph repaint is checked only with METRO_RENDERER=vulkan)"; abs_data="$ce_abs"; game="$ce_game"; continue; fi
                for st in playstation steamdeck; do
                    export EMOTIONALSENSE_METRO_SHOT=860 EMOTIONALSENSE_METRO_SHOT_DIR="$tmp/footer_$st"; mkdir -p "$tmp/footer_$st"
                    opt_args="--buttons $st"; run_route bs_buttons_footer_$st 870 "$sc" "" bs_buttons_footer; opt_args=""
                done
                unset EMOTIONALSENSE_METRO_SHOT EMOTIONALSENSE_METRO_SHOT_DIR
                grep -q "glyph repaint: n=.* key=7c7bf6a9c73e5e82" "$tmp/bs_buttons_footer_steamdeck.log" || { echo "FAIL [bs_buttons_footer]: the footer texture was not repainted" >&2; grep "glyph repaint" "$tmp/bs_buttons_footer_steamdeck.log" >&2; exit 1; }
                python3 -I - "$tmp/footer_playstation/frame_860.ppm" "$tmp/footer_steamdeck/frame_860.ppm" <<'PY' || { echo "FAIL [bs_buttons_footer]: the footer looks the same with steamdeck and playstation" >&2; exit 1; }
import sys
def rd(f):
    d = open(f, 'rb').read(); i = 0; t = []
    for _ in range(4):
        while d[i:i+1].isspace(): i += 1
        j = i
        while not d[j:j+1].isspace(): j += 1
        t.append(d[i:j]); i = j
    return int(t[1]), int(t[2]), d[i+1:]
w, h, a = rd(sys.argv[1]); w2, h2, b = rd(sys.argv[2])
assert (w, h) == (w2, h2)
y0, x0 = h * 7 // 8, w // 2
n = sum(1 for y in range(y0, h) for x in range(x0, w) if sum(abs(a[(y*w+x)*3+c] - b[(y*w+x)*3+c]) for c in range(3)) > 60)
print("footer pixels that changed:", n)
sys.exit(0 if n > (w // 2) * (h // 8) // 40 else 1)
PY
                # R51: the View pill must not carry a flat streak (a row of equal grey across it: the row blend picked up the bright rim); 1x frame, pill at x 241..270, y 256..266
                python3 -I - "$tmp/footer_steamdeck/frame_860.ppm" <<'PY' || { echo "FAIL [bs_buttons_footer]: a flat streak crosses the View pill" >&2; exit 1; }
import sys
d = open(sys.argv[1], 'rb').read(); i = 0; t = []
for _ in range(4):
    while d[i:i+1].isspace(): i += 1
    j = i
    while not d[j:j+1].isspace(): j += 1
    t.append(d[i:j]); i = j
w, p = int(t[1]), d[i+1:]
bad = 0
for y in range(256, 267):
    l = [sum(p[(y*w+x)*3:(y*w+x)*3+3]) // 3 for x in range(241, 271)]
    run = best = 1
    for a, b in zip(l, l[1:]):
        run = run + 1 if abs(a - b) <= 2 and 45 <= a <= 100 else 1
        best = max(best, run)
    bad += best >= 8
print("flat streak rows over the pill:", bad)
sys.exit(1 if bad else 0)
PY
                echo "PASS [bs_buttons_footer]: the Freestyle select footer is repainted (steamdeck differs from playstation)"
                ;;
            bs_buttons_cross)
                # --confirm cross: the swap is on in the menus (the route confirms with CROSS and still reaches the song), off while the song plays, on in the pause
                opt_args="--buttons xbox --confirm cross"; run_route bs_buttons_cross 1800 "$sc" ""; opt_args=""
                log="$tmp/bs_buttons_cross.log"
                grep -q "^scene: vb=[0-9]* [0-9]* -> 25 " "$log" || { echo "FAIL [bs_buttons_cross]: CROSS did not confirm (no song)" >&2; grep "^scene:" "$log" >&2; exit 1; }
                seq=$(grep "^buttons: style=xbox" "$log" | sed 's/.*confirm=\([a-z]*\).*/\1/' | tr '\n' ' ')
                [ "$seq" = "cross circle cross circle " ] || { echo "FAIL [bs_buttons_cross]: swap sequence '$seq', expected 'cross circle cross circle' (menus, song, pause, song)" >&2; exit 1; }
                echo "PASS [bs_buttons_cross]: confirm swap: menus on, song off, pause on, song off"
                ;;
            esac
            abs_data="$ce_abs"; game="$ce_game"
            ;;
        bs_shared_ms)
            # one Memory Stick for both editions (--ms): the Black Square saves beside the other saves, which stay byte for byte
            [ -n "$bs_data" ] || { echo "error: route $r needs METRO_CHECK_BS_DATA (a prepared bs_kr directory)" >&2; exit 2; }
            ce_abs="$abs_data"; ce_game="$game"; abs_data="$bs_abs"; game="$bs_game"
            sc="$tmp/sc_$r"; shared="$tmp/shared/ms"
            mk_scratch "$sc"
            mkdir -p "$shared"
            if [ -d "$saved_ms/PSP/SAVEDATA" ]; then cp -a "$saved_ms/." "$shared/"
            elif [ -d "$ce_abs/ms/PSP/SAVEDATA" ]; then cp -a "$ce_abs/ms/." "$shared/"; fi
            others() { (cd "$shared" && find . -type f -not -path "*ULKS46189*" | sort | xargs -r md5sum | md5sum); }
            before=$(others)
            opt_args="--ms $shared"
            run_route bs_shared_ms 1000 "$sc" "" bs_boot_title
            opt_args=""
            log="$tmp/bs_shared_ms.log"
            ls "$shared"/PSP/SAVEDATA | grep -q "^ULKS46189" || { echo "FAIL [bs_shared_ms]: no Black Square save in the shared ms" >&2; exit 1; }
            [ -z "$(find "$sc/ms" -type f 2>/dev/null)" ] || { echo "FAIL [bs_shared_ms]: the edition's own ms was written" >&2; exit 1; }
            [ "$(others)" = "$before" ] || { echo "FAIL [bs_shared_ms]: the other saves changed" >&2; exit 1; }
            echo "PASS [bs_shared_ms]: the Black Square wrote ULKS46189* into the shared ms/, beside the other saves"
            abs_data="$ce_abs"; game="$ce_game"
            ;;
        link_nobs|link_off|link_4b_mx|link_4b_hd|link_5b_mx|link_5b_rd|link_6b_mx|link_6b_hd|link_fx_hd|link_season2)
            # Link Charts (R41): the CE with the Black Square prepared next to it (editions/bs_kr) gets the Link Disc's HD/MX/RD charts
            # and levels from the BS disc, with no Link Disc save. The routes start the chart and check that the song package was read
            # from the overlay (a read of the virtual data.tpa past the original file's end). link_nobs: no BS, the original read.
            sc="$tmp/sc_$r"
            mk_scratch "$sc"
            [ -d "$abs_data/ms/PSP/SAVEDATA" ] && cp -a "$abs_data/ms/." "$sc/ms/"   # the cursor of the music select depends on this save
            frames=1250; script_name=$r; env_extra=""
            case "$r" in
                link_nobs|link_off) script_name=link_4b_hd; frames=700 ;;
                link_4b_mx) frames=1250 ;;
                link_4b_hd) frames=1350 ;;
                link_5b_mx) frames=1380 ;;
                link_5b_rd) frames=1740 ;;
                link_6b_mx) frames=1420 ;;
                link_6b_hd) frames=1560 ;;
                link_fx_hd) frames=1460 ;;
                link_season2) script_name=link_4b_mx; frames=1250 ;;
            esac
            if [ "$r" != link_nobs ]; then
                [ -n "$bs_data" ] || { echo "error: route $r needs METRO_CHECK_BS_DATA (a prepared bs_kr directory)" >&2; exit 2; }
                mkdir -p "$sc/editions"; ln -s "$bs_abs" "$sc/editions/bs_kr"
            fi
            if [ "$r" = link_off ]; then export EMOTIONALSENSE_METRO_LINK_CHARTS=0; fi
            if [ "$r" = link_season2 ]; then
                [ -f "$s2_src/DATA.TPA" ] || { echo "FAIL [link_season2]: missing Season 2 DATA.TPA in $s2_src" >&2; exit 1; }
                mkdir -p "$sc/ms/PSP/SAVEDATA/ULKS46190DAT"
                cp -a "$s2_src/." "$sc/ms/PSP/SAVEDATA/ULKS46190DAT/"
            fi
            run_route "$r" "$frames" "$sc" "trace_io" "$script_name"
            unset EMOTIONALSENSE_METRO_LINK_CHARTS
            log="$tmp/$r.log"
            case "$r" in
                link_nobs)
                    grep -q "link charts:" "$log" && { echo "FAIL [link_nobs]: Link Charts logged without a Black Square" >&2; exit 1; }
                    grep -q 'io: open ".*data.tpa" -> ".*" flags 0x1: ok' "$log" && ! grep -q -- "-> virtual" "$log" \
                        || { echo "FAIL [link_nobs]: data.tpa/common_script.tpk were not read from the disc as before" >&2; exit 1; }
                    echo "PASS [link_nobs]: no Black Square: no overlay, data.tpa and common_script.tpk read from the disc files"
                    ;;
                link_off)
                    grep -q "link charts: off (EMOTIONALSENSE_METRO_LINK_CHARTS=0)" "$log" && ! grep -q -- "-> virtual" "$log" \
                        || { echo "FAIL [link_off]: EMOTIONALSENSE_METRO_LINK_CHARTS=0 did not switch it off" >&2; exit 1; }
                    echo "PASS [link_off]: EMOTIONALSENSE_METRO_LINK_CHARTS=0 reads the disc files with the BS prepared"
                    ;;
                *)
                    grep -q "^link charts: [0-9]* songs, +[1-9][0-9]* charts" "$log" || { echo "FAIL [$r]: no 'link charts:' line" >&2; grep "link charts" "$log" >&2; exit 1; }
                    grep -q "^scene: vb=[0-9]* [0-9]* -> 25 " "$log" || { echo "FAIL [$r]: the chart did not start (scene 25)" >&2; grep "^scene:" "$log" >&2; exit 1; }
                    # 4B FX HD of "Come to me" already is in the CE's package (only the list's levels change): no read past the original end to wait for
                    [ "$r" = link_fx_hd ] || awk '/^io: open ".*data.tpa" -> virtual/ { if (match($0, /fd [0-9]+/)) fd[substr($0, RSTART + 3, RLENGTH - 3)] = 1 }
                         /^io: read fd [0-9]+ at [0-9]+ size/ { if (($4 in fd) && $6 + 0 >= 330253529) { ok = 1 } }
                         END { exit ok ? 0 : 1 }' "$log" \
                        || { echo "FAIL [$r]: the song package was not read from the overlay (virtual data.tpa past its original end)" >&2; exit 1; }
                    if [ "$r" = link_season2 ]; then
                        grep -q "season 2: yes (.*NM restored" "$log" && grep -q 'io: open "ms0:psp/savedata/ulks46190dat/data.tpa" -> virtual' "$log" \
                            || { echo "FAIL [link_season2]: Season 2 overlay missing" >&2; grep "link charts" "$log" >&2; exit 1; }
                    fi
                    echo "PASS [$r]: $(grep '^link charts:' "$log" | head -n 1 | cut -c1-120); chart started from the overlay"
                    ;;
            esac
            ;;
        *)
            echo "error: unknown route '$r' (known: boot_title unlock_off arcade_2b_play speed_pause season2_smoke respect_original respect_respect respect_fever buttons_xbox buttons_auto hfps_120 ce_gameover_pace ce_pause_eq_pace tex_upscale exit_dialog options_dialog options_restart bs_boot_title bs_arcade_2b_play bs_speed_pause bs_shared_ms bs_exit_dialog bs_options_dialog bs_audio_offset bs_supersonic bs_buttons_xbox bs_buttons_footer bs_buttons_cross link_nobs link_off link_4b_mx link_4b_hd link_5b_mx link_5b_rd link_6b_mx link_6b_hd link_fx_hd link_season2 bs_analog_intro bs_key_match bs_green_notes bs_opening_hit bs_sos_full bs_sos_full_free bs_bga_end bs_fever bs_link_disc)" >&2
            exit 2
            ;;
    esac
done

echo "ALL ROUTES PASSED ($routes)"
