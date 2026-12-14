#!/bin/sh
# Every PC Settings page on a live ui1_session (title screen, giantsrecomp.toml as shipped), with the first and the last
# row in focus and the longest values shown, to check that no label or value is squeezed. Shots go to out/ui5/ (UI3_OUT).
. "$(dirname "$0")/ui3_lib.sh"
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
title_settings; focus "'PC Settings'" ddown; open_text "PC Settings"; page "title pc"; shot pc
group Display; page "display"; shot display_first
focus "FPS limit" ddown; for k in 1 2 3 4 5 6 7; do press dright 1; done; page "fps right x7"; shot display_fps
focus "More" ddown; open_text "Display 2"; focus "Show performance" ddown; shot display_last
press b 2; press b 2; group Graphics; page "graphics"; shot graphics_first
for k in 1 2 3 4 5; do press dleft 1; done; page "filter left x5"; shot graphics_filter
focus "Wide HUD" ddown; shot graphics_last
press b 2; group Controls; page "controls"; shot controls_first
focus "Movie skip button" ddown; press dright; shot controls_skip_start
press dright; press dright; page "skip button right x3"; shot controls_skip_both
focus "Skip any cutscene" ddown; shot controls_last
press b 2; group Game; page "game"; shot game_first
focus "More" ddown; open_text "Game 2"; focus "Nightmare" ddown; shot game_last
$S end >/dev/null
