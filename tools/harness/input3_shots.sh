#!/bin/sh
# Button icon shots on a live ui1_session with a story save (see ui3_lib.sh): title screen, the PC Settings
# Controls page, the in-game pause menu and a gameplay hint. INPUT3_CYCLE=1 also steps the "Button icons"
# row through its values and saves a shot of each. Shots go to UI3_OUT with the prefix INPUT3_PREFIX.
. "$(dirname "$0")/ui3_lib.sh"
P=${INPUT3_PREFIX:-}
# The session can repeat a png command; wait until the last copy is written before taking it.
shot() { $S "png $1" >/dev/null; sleep 3; mkdir -p "$OUT"; cp "out/ui1/shots/$1.png" "$OUT/"; }
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
title; page "title"; shot "${P}title"
press dright; focus "UI_Paused_Options" ddown; open Options_PlayMenu_Title
focus "'PC Settings'" ddown; open_text "PC Settings"; group Controls; focus "Button icons" ddown
page "controls"; shot "${P}controls"
if [ -n "$INPUT3_CYCLE" ]; then
  for v in 1 2 3 4; do press dright 2; shot "${P}controls_$v"; done
fi
for i in 1 2 3 4 5 6; do state | grep -q "Kingdom Adventure" && break; press b 2; done
focus "Kingdom Adventure" dleft; press a 4; $S "sleep 25" >/dev/null; shot "${P}loading"
press a 6; shot "${P}hint1"; press a 6; shot "${P}hint2"
i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 30 ] && break; press start 5; done
page "pause"; shot "${P}pause"
$S end >/dev/null
