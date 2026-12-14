#!/bin/sh
# On a live ui1_session started with UI_LEVEL=1 (Level 213, portal prompt): counts the button presses from the pause
# menu to change Rumble in Settings > Controls and back out of the pause menu, and shows the tiles and pages in a level, and
# opens the game's Adjust Difficulty from General 1/2.
# Shots go to out/ui7/pause/ (UI3_OUT).
UI3_OUT=${UI3_OUT:-out/ui7/pause}
. "$(dirname "$0")/ui3_lib.sh"
N=0
press() { N=$((N + 1)); $S "input $1 4" >/dev/null; $S "sleep ${2:-1.5}" >/dev/null; }
$S "sleep 40" >/dev/null
i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 30 ] && break; press start 5; done
page "pause menu"; shot pause_menu
N=0
focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft
open Options_PlayMenu_Title; shot tiles
group Controls; focus "'focus_text': 'Rumble" ddown; press dright; page "rumble changed"; shot controls_rumble
echo "PRESSES IN: $N"
N=0
for k in 1 2 3 4; do state | grep -q "Game Paused" && break; press b 2; done
press start 3; page "pause closed"; shot playing
echo "PRESSES OUT: $N"
press start 3; focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft
open Options_PlayMenu_Title
for t in General Audio Graphics; do group $t; page "pause $t"; shot "pause_$t"; press b 2; done
# The game's own link on General 1/2 in a level: it opens its page, and B comes back to General 1/2.
group General; focus "'focus_text': 'Adjust Difficulty'" ddown; press a 3; page "difficulty"; shot pause_difficulty
press b 2; page "back from difficulty"; press b 2; page "back to tiles"
$S end >/dev/null
