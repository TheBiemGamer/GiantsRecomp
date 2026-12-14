#!/bin/sh
# On a fresh ui1_session run started with --perf_overlay=true: opens the title screen's Settings > PC Settings > Display,
# turns "Show performance" off and on again, starts the story from save slot 1, and saves a shot of each state to out/perfhud/menu/.
cd "$(dirname "$0")/../.."
S=tools/harness/ui1_send.sh
state() { $S 'exec tools/harness/ui1_page.py' | tail -1; }
press() { $S "input $1 4" >/dev/null; $S "sleep ${2:-1.5}" >/dev/null; }
D="$PWD/out/perfhud/${PERFHUD_SHOTS:-menu}"; mkdir -p "$D"
shot() { $S "shot $D/$1.ppm" >/dev/null; python3 tools/harness/ppm2png.py "$D/$1.ppm" && rm "$D/$1.ppm"; echo "$1: $(state)"; }
open() { i=0; until state | grep -q "'page': '$1'"; do i=$((i+1)); [ $i -gt 6 ] && { echo "no page $1"; return 1; }; press a 2; done; }
focus() { i=0; until state | grep -q "$1"; do i=$((i+1)); [ $i -gt 8 ] && { echo "no focus $1"; return 1; }; press "$2" 1; done; }
$S "sleep 20" >/dev/null; until state | grep -q "Explain_Autosave"; do press a 3; done
press a 4; shot title
press dright; focus "UI_Paused_Options" ddown
open Options_PlayMenu_Title
focus "'focus_text': 'PC Settings'" ddown; press a 2; focus "'focus_text': 'Display'" ddown; press a 2
focus "Show performance" ddown; shot menu_on
press dleft 2; shot menu_off
press dright 2; shot menu_on_again
# Into the story (needs a save in slot 1 of the run's user data): the readout must survive the level load.
press b 2; press b 2; press b 2; focus "Kingdom Adventure" dleft; press a 4; press a 30
i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 30 ] && break; press start 5; done
shot paused
press start 2; $S "sleep 10" >/dev/null; shot gameplay
$S end >/dev/null
