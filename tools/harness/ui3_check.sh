#!/bin/sh
# PC Settings check on the title screen, on a live ui1_session: each page and item type, a live
# setting (Show performance), the game's own General page. Shots go to out/ui3/ (UI3_OUT).
# Changes in giantsrecomp.toml: resolution_scale +1, perf_overlay on, bloom_strength 3,
# ultrawide_hud off, movie_skip_button "start". ui3_pause.sh checks the pause menu.
. "$(dirname "$0")/ui3_lib.sh"
pc() { focus "'PC Settings'" ddown && open_text "PC Settings"; }
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
# general: from the Settings page into the game's own General page.
general() { { focus "'focus_text': 'General'" dup || focus "'focus_text': 'General'" dleft; } && open_text General; }
# unpause: back out of every menu page and resume play.
unpause() { for k in 1 2 3 4 5; do state | grep -q "Game Paused" && break; press b 2; done; press start 3; }
# settings_again: from play to the pause menu's Settings page.
settings_again() { press start 3; focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft; open Options_PlayMenu_Title; }
title_settings; page "title settings"; shot fe_settings
pc; page "title pc"; shot fe_pc
group Display; page "title display"; shot fe_display
focus "Render scale" ddown; press dright; shot fe_scale_right
focus "Show performance" ddown; press dright; shot fe_perf_on
press b 2; group Graphics; focus "Glow" ddown; press dright; press dright; shot fe_glow
focus "Wide HUD" ddown; press dleft; shot fe_widehud_left
press b 2; group Game; focus "Movie skip" ddown; press dright; shot fe_skip_button
press b 2; group Controls; shot fe_controls
press b 2; press b 2; page "title back"; shot fe_settings_again
general; page "title general"; shot fe_general
$S end >/dev/null
