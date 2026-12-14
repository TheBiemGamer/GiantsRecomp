#!/bin/sh
# On a live ui1_session (title screen): shots of Settings > Graphics pages 1 to 3, then Ambient occlusion set to Yes.
#   python3 tools/harness/ui1_session.py 600 &
# Shots go to out/gfx5/menu/ (UI3_OUT). The menu saves the change to out/build/rel/giantsrecomp.toml; delete it after.
UI3_OUT=${UI3_OUT:-out/gfx5/menu}
. "$(dirname "$0")/ui3_lib.sh"
title_settings
group Graphics; page "graphics 1"; shot graphics_1
focus "'focus_text': 'Colour'" ddown; page "graphics 3"; shot graphics_3
focus "'focus_text': 'Ambient occlusion'" ddown; press dright; page "ambient occlusion on"; shot graphics_3_ao_on
$S end >/dev/null
