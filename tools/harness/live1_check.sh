#!/bin/sh
# Live settings (LIVE1), on a live ui1_session in Level 213 with a figure on the portal, started windowed:
#   cp out/figure.src.dump out/live1/fig.dump
#   UI_LEVEL=1 UI_RUN_NAME=live1 python3 tools/harness/ui1_session.py 900 --fullscreen=false --portal_figure out/live1/fig.dump &
# Changes each live row of Settings > Graphics and Audio in the pause menu and plays on: frame rate, RSS, VRAM and
# the window after each change (live1_stats.py), and shots in out/live1/ (UI3_OUT). Each part fits one 10-minute
# game slot: LIVE1_PART=fps (frame rate), picture (filter, window size, full screen), audio (sound and portal rows,
# then 10 changes of each live setting in a row); empty runs all three.
UI3_OUT=${UI3_OUT:-out/live1}
. "$(dirname "$0")/ui3_lib.sh"
# focus as in ui3_lib.sh, with room for the third page of Graphics.
focus() { i=0; until state | grep -q "$1"; do i=$((i+1)); [ $i -gt 20 ] && { echo "no focus $1"; return 1; }; press "$2" 1; done; }
unpause() { for k in 1 2 3 4 5 6; do state | grep -q "Game Paused" && break; press b 2; done; press start 3; }
settings() {
  i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 4 ] && break; press start 3; done
  focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft; open Options_PlayMenu_Title
}
stats() { echo "$1: $($S 'exec tools/harness/live1_stats.py' | tail -1)"; }
# row <tile> <row text> <key> <count>: sets a row from play and goes back to play.
row() {
  settings; group "$1"; focus "'focus_text': '$2'" ddown
  i=0; while [ $i -lt "$4" ]; do press "$3" 1; i=$((i+1)); done
  shot "menu_$(echo "$2" | tr ' ' _)_$3$4"; unpause
}
mkdir -p out/ui1/shots
$S "sleep 75" >/dev/null; press a 3; $S "sleep 5" >/dev/null
stats before; shot gp_before
if [ "${LIVE1_PART:-fps}" = fps ]; then
row Graphics "FPS limit" dright 1; $S "sleep 3" >/dev/null; stats fps60
row Graphics "FPS limit" dright 5; $S "sleep 3" >/dev/null; stats fps_off
row Graphics "FPS limit" dleft 6; $S "sleep 3" >/dev/null; stats fps30
fi
if [ "${LIVE1_PART:-picture}" = picture ]; then
shot gp_aniso16
row Graphics "Filtering" dleft 4; $S "sleep 2" >/dev/null; shot gp_aniso_off; stats aniso_off
row Graphics "Filtering" dright 4; $S "sleep 2" >/dev/null; shot gp_aniso16_again; stats aniso16
row Graphics "Window size" dright 2; $S "sleep 2" >/dev/null; stats win1080; shot gp_win1080
row Graphics "Full screen" dright 1; $S "sleep 2" >/dev/null; stats full_on; shot gp_full_on
row Graphics "Full screen" dleft 1; $S "sleep 2" >/dev/null; stats full_off
row Graphics "Window size" dleft 1; $S "sleep 2" >/dev/null; stats win720; shot gp_win720
fi
if [ "${LIVE1_PART:-audio}" = audio ]; then
row Audio "Surround" dright 1; stats stereo
row Audio "Surround" dleft 1; stats surround_auto
row Audio "Portal volume" dleft 2; stats vol50
row Audio "Portal sound" dright 1; stats portal_sound_off
row Audio "Portal sound" dleft 1; stats portal_sound_on
row Audio "Portal" dright 1; $S "sleep 3" >/dev/null; stats portal_virtual; shot gp_portal_virtual
row Audio "Portal" dleft 1; $S "sleep 3" >/dev/null; stats portal_both; shot gp_portal_both
# Ten changes in a row of each kind (socket), for leaks.
for i in 1 2 3 4 5 6 7 8 9 10; do
  for v in 60 0; do $S "set frame_rate_limit $v" >/dev/null; done
  for v in 0 5; do $S "set anisotropic_override $v" >/dev/null; done
  for v in 1920x1080 1280x720; do
    $S "set resolution $v" >/dev/null; $S "sleep 1" >/dev/null; [ $i = 1 ] && stats "loop 1 resolution $v"
  done
  for v in true false; do
    $S "set fullscreen $v" >/dev/null; $S "sleep 1" >/dev/null; [ $i = 1 ] && stats "loop 1 fullscreen $v"
  done
  for v in stereo auto; do $S "set audio_channels $v" >/dev/null; done
  for v in 0.5 1; do $S "set portal_speaker_volume $v" >/dev/null; done
  for v in off auto; do $S "set portal_audio $v" >/dev/null; done
  stats "loop $i"
done
fi
$S "sleep 10" >/dev/null; stats after; shot gp_after
$S end >/dev/null
