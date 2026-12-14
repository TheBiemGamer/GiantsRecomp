#!/bin/sh
# After ui3_check.sh: on a new run, shows that the values saved in giantsrecomp.toml come back in
# the title screen's Settings pages. Shots go to out/ui3/ (UI3_OUT).
. "$(dirname "$0")/ui3_lib.sh"
title_settings; 
group Graphics; page "restart display"; shot re_display
press b 2; group Graphics; page "restart graphics"; shot re_graphics
press b 2; group General; page "restart game"; shot re_game
$S end >/dev/null
