#!/bin/sh
# After ui4_check.sh: on a new run, the saved values come back in PC Settings, and the title screen
# shows the frame rate readout with no frame rate limit. Shots go to out/ui4/ (UI3_OUT).
. "$(dirname "$0")/ui3_lib.sh"
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
title_settings; focus "'PC Settings'" ddown; open_text "PC Settings"
group Display; page "restart display"; shot re_display
press b 2; group Controls; page "restart controls"; shot re_controls
press b 2; group Game; page "restart game"; shot re_game
$S "sleep 5" >/dev/null; shot re_fps1; $S "sleep 5" >/dev/null; shot re_fps2
$S end >/dev/null
