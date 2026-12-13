#!/bin/sh
# PC Settings check on a live ui1_session (seeded save, see ui2_settings.sh): title screen and pause
# menu pages, each item type, a live setting (glow) in play, the game's own General items, then play.
# Shots go to out/ui3/ (UI3_OUT). Changes in giantsrecomp.toml: resolution_scale +1, ultrawide_hud
# off, bloom_strength 3, movie_skip_button "start".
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
focus "Wide HUD" ddown; press dleft; shot fe_widehud_left
press b 2; group Graphics; focus "Glow" ddown; press dright; press dright; shot fe_glow
press b 2; group Game; focus "Movie skip" ddown; press dright; shot fe_skip_button
press b 2; group Controls; shot fe_controls
press b 2; press b 2; page "title back"; shot fe_settings_again
general; page "title general"; shot fe_general
press b 2; press b 2
pause_settings; page "pause settings"; shot ig_settings
pc; shot ig_pc
group Display; page "pause display"; shot ig_display
press b 2; group Graphics; shot ig_graphics
focus "Glow" ddown; for i in 1 2 3 4; do press dleft 1; done; shot ig_glow_off
unpause; shot gp_glow_off
settings_again; pc; group Graphics; focus "Glow" ddown
for i in 1 2 3 4 5 6; do press dright 1; done; shot ig_glow_max
unpause; shot gp_glow_max
settings_again; general; shot ig_general
focus "Visiting" dup; press dright; shot ig_nicknames_right; press dleft
focus "Difficulty" ddown; press a 2; page "difficulty"; shot ig_difficulty
unpause; page "closed"
for d in up right down left up right; do $S "input $d 240" >/dev/null; $S 'sleep 8' >/dev/null; press a 1; done
shot gp_end; $S end >/dev/null
