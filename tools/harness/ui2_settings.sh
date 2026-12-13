#!/bin/sh
# Checks the native toggles on a fresh ui1_session run: title screen Settings > General, then the
# pause menu Settings > General, the game's own items and a minute of play. Shots go to out/ui2/.
# Leaves skip_intro off in giantsrecomp.toml (it is toggled off on the title screen, on and off again in the pause menu).
cd "$(dirname "$0")/../.."
S=tools/harness/ui1_send.sh
state() { $S 'exec tools/harness/ui1_page.py' | tail -1; }
page() { echo "$1: $(state)"; }
press() { $S "input $1 4" >/dev/null; $S "sleep ${2:-1.5}" >/dev/null; }
shot() { $S "png $1" >/dev/null; mkdir -p out/ui2; cp "out/ui1/shots/$1.png" out/ui2/; }
# focus <text> <key>: presses <key> until the focused item's text or key contains <text>.
# open <page key>: presses A until that page is on screen.
open() { i=0; until state | grep -q "'page': '$1'"; do i=$((i+1)); [ $i -gt 6 ] && { echo "no page $1"; return 1; }; press a 2; done; }
focus() { i=0; until state | grep -q "$1"; do i=$((i+1)); [ $i -gt 8 ] && { echo "no focus $1"; return 1; }; press "$2" 1; done; }
$S "sleep 20" >/dev/null; until state | grep -q "Explain_Autosave"; do press a 3; done
press a 4; press dright; focus "UI_Paused_Options" ddown
open Options_PlayMenu_Title; open Options_Item_General; page "title settings"; shot fe_general
focus "Skip intro" ddown; page "title focus"; shot fe_skip
press dleft; shot fe_skip_left
press b 2; press b 2; focus "Kingdom Adventure" dleft; press a 4; page "save slots"; press a 30
# A new save plays the opening scenes first: start skips them, then opens the pause menu.
i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 30 ] && break; press start 5; done
focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft
open Options_PlayMenu_Title; open Options_Item_General; page "pause settings"; shot ig_general
focus "Skip intro" ddown; page "pause focus"; shot ig_skip
press dright; shot ig_skip_right
press dleft; shot ig_skip_left
focus "Visiting" dup; press dright; shot ig_nicknames_right; press dleft
focus "Difficulty" ddown; press a 2; page "difficulty"; shot ig_difficulty
press b 2; page "after back"
for k in 1 2 3 4; do state | grep -q "Game Paused" && break; press b 2; done
press start 2; page "closed"
for d in up right down left up right; do $S "input $d 240" >/dev/null; $S 'sleep 8' >/dev/null; press a 1; done

shot ig_gameplay_end; $S end >/dev/null
