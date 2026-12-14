#!/bin/sh
# On a live ui1_session with a story save (see ui3_lib.sh): counts the button presses from the pause menu to change
# Rumble in Settings > Controls and back to play, and shows the four tiles and their first pages in the pause menu.
# Shots go to out/ui7/pause/ (UI3_OUT).
UI3_OUT=${UI3_OUT:-out/ui7/pause}
. "$(dirname "$0")/ui3_lib.sh"
N=0
press() { N=$((N + 1)); $S "input $1 4" >/dev/null; $S "sleep ${2:-1.5}" >/dev/null; }
pause_settings; press b 2; page "pause menu"; shot pause_menu
N=0
focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft
open Options_PlayMenu_Title; shot tiles
group Controls; focus "'focus_text': 'Rumble" ddown; press dright; page "rumble changed"; shot controls_rumble
echo "PRESSES IN: $N"
N=0
for k in 1 2 3 4; do state | grep -q "Game Paused" && break; press b 2; done
press start 3; page "playing"; shot playing
echo "PRESSES OUT: $N"
press start 3; focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft
open Options_PlayMenu_Title
for t in General Audio Graphics; do group $t; page "pause $t"; shot "pause_$t"; press b 2; done
$S end >/dev/null
