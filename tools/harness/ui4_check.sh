#!/bin/sh
# PC Settings rows added by UI4, on a live ui1_session (title screen, giantsrecomp.toml as shipped): the PC Settings tile, the
# five-row Display page, the frame rate limit set to Off and the new movie and startup rows. Shots go to
# out/ui4/ (UI3_OUT). Changes in giantsrecomp.toml: frame_rate_limit 1000, perf_overlay on,
# cutscene_skip_always on, movie_skip_with_a off, fast_boot off. ui4_restart.sh checks they come back.
. "$(dirname "$0")/ui3_lib.sh"
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
title_settings; page "title settings"; shot fe_settings
focus "'PC Settings'" ddown; shot fe_settings_pc_focus; open_text "PC Settings"; page "title pc"; shot fe_pc
group Display; page "title display"; shot fe_display
focus "FPS limit" ddown; for k in 1 2 3 4 5 6 7; do press dright 1; done; page "fps right x7"; shot fe_fps_unlimited
focus "3D res" ddown; shot fe_display_scene
focus "More" ddown; open_text "Display 2"; focus "Show performance" ddown; press dright
press b 2; press b 2; group Controls; page "title controls"; shot fe_controls
focus "A skips" ddown; press dleft; focus "any cutscene" ddown; press dright; shot fe_controls_changed
press b 2; group Game; page "title game"; focus "Faster startup" ddown; press dleft; focus "More" ddown; open_text "Game 2"; focus "Fix speed" ddown; shot fe_game_changed
press b 2; press b 2; group Graphics; shot fe_graphics
$S end >/dev/null
