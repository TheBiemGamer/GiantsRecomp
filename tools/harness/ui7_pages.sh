#!/bin/sh
# Every page of the four Settings tiles on a live ui1_session (title screen), with one change per page, the page
# flips (down past the last row, up past the first) and the B presses back to the tiles. Shots go to out/ui7/ (UI3_OUT).
UI3_OUT=${UI3_OUT:-out/ui7}
. "$(dirname "$0")/ui3_lib.sh"
# tile <tile key> <tile text>: from the Settings tiles, focuses a tile and opens it.
tile() {
  for k in dleft dup dright ddown dleft dup; do state | grep -q "'focus': '$1'" && break; press $k 1; done
  open_text "$2"
}
# go <row text>: presses down (across page flips) until that row has focus.
go() { focus "'focus_text': '$1" ddown; }
change() { go "$1" && press "$2" && echo "$1 $2: $(state)"; }
# back <expected page text>: one B, then prints where it landed.
back() { press b 2; echo "B -> $(state)"; state | grep -q "'page_text': '$1'" || echo "CHECK FAIL: B did not reach $1"; }
expect() { state | grep -q "'page_text': '$1'" && echo "CHECK PASS: on $1" || echo "CHECK FAIL: not on $1: $(state)"; }

title_settings; page settings; shot tiles

tile Options_Item_General "General 1/2"; shot general_1
change "Skip intro" dright; shot general_1_changed
go "Faster startup"; expect "General 2/2"; shot general_2
change "Nightmare" dright; shot general_2_changed
back Settings

tile Options_AV_Controls "Audio 1/2"; shot audio_1
change "Music Volume" dleft; change "Surround" dright; shot audio_1_changed
change "Portal (" ddown; expect "Audio 2/2"; shot audio_2
change "Portal sound" dright; shot audio_2_changed
press dup; press dup; press dup 2; expect "Audio 1/2"; page "up from first row"
back Settings
press b 2; focus "UI_Paused_Options" ddown; open Options_PlayMenu_Title
tile Options_AV_Controls "Audio 1/2"; shot audio_1_revisit
back Settings

tile Options_Controller_TitleButton "Controls 1/2"; shot controls_1
# Swap A-B swaps the harness's A and B too, so the layout goes back to Standard at once.
change "Button layout" dright; shot controls_1_changed; press dleft; page "layout back to standard"
go "A skips"; expect "Controls 2/2"; shot controls_2
change "Skip any cutscene" dright; shot controls_2_changed
go "Show controller"; press a 3; page "picture"; shot controller_picture
back "Controls 2/2"
back Settings

tile Loading_Text "Graphics 1/3"; shot graphics_1
change "Full screen" dleft; shot graphics_1_changed
go "VSync"; expect "Graphics 2/3"; shot graphics_2
change "VSync" dleft; shot graphics_2_changed
go "Glow"; expect "Graphics 3/3"; shot graphics_3
change "Wide HUD" dleft; shot graphics_3_changed
press dup; press dup; press dup 2; page "up flip"; expect "Graphics 2/3"
back Settings
$S end >/dev/null
