#!/bin/sh
# Every PC Settings page on a live ui1_session (title screen), with one change on each new row, and F3/F4 pressed
# through the window to show F4 opens nothing. Shots go to out/ui6/ (UI3_OUT); win_*.png are the presented window.
UI3_OUT=${UI3_OUT:-out/ui6}
. "$(dirname "$0")/ui3_lib.sh"
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
more() { focus "'focus_text': 'More'" ddown && open_text "$1"; }
change() { focus "'focus_text': '$1" ddown && press "$2" && echo "$1 $2: $(state)"; }
# Keys go to the game window through its own X display; gamescopectl saves what gamescope shows.
pid=""
for p in $(pgrep -f out/build/rel/giantsrecompiled); do [ "$(readlink /proc/$p/cwd)" = "$(pwd)" ] && pid=$p; done
genv() { tr '\0' '\n' < /proc/$pid/environ | grep -E '^(DISPLAY|GAMESCOPE_WAYLAND_DISPLAY|XDG_RUNTIME_DIR|WAYLAND_DISPLAY)='; }
key() { env $(genv) xdotool key "$1"; sleep 2; }
winshot() { mkdir -p "$OUT"; env $(genv) gamescopectl screenshot "$PWD/$OUT/win_$1.png" >/dev/null 2>&1; sleep 2; }

title_settings; focus "'PC Settings'" ddown; open_text "PC Settings"; page "pc"; shot pc
group Display; page "display"; shot display_1
more "Display 2"; page "display 2"; shot display_2
change "Window size" dright; change "Full screen" dleft; change "VSync" dleft; shot display_2_changed
press b 2; press b 2
group Graphics; page "graphics"; shot graphics_1
press b 2
group Controls; page "controls"; shot controls_1
more "Controls 2"; page "controls 2"; shot controls_2
change "Rumble" dleft; change "Stick deadzone" dright; shot controls_2_changed
group Buttons; page "buttons"; shot buttons_1
change "Y button" dright; shot buttons_1_changed
more "Buttons 2"; shot buttons_2
more "Buttons 3"; shot buttons_3
more "Buttons 4"; shot buttons_4
press b 2; press b 2; press b 2; press b 2; press b 2; press b 2
group Game; page "game"; shot game_1
change "Language" dright; shot game_1_changed
more "Game 2"; page "game 2"; shot game_2
change "Fix motion" dleft; shot game_2_changed
press b 2; press b 2
group "Sound and portal"; page "sound"; shot sound_1
change "Surround" dright; change "Portal (" dright; change "Portal sound" dright; change "Portal volume" dleft
shot sound_1_changed
winshot keys_before; key F4; winshot keys_f4; key F4; key F3; winshot keys_f3; key F3
$S end >/dev/null
