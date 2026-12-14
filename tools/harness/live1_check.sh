#!/bin/sh
# Live settings (LIVE1), on a live ui1_session with a story save in slot 1, started windowed:
#   cp out/figure.src.dump out/live1/fig.dump
#   UI_RUN_NAME=live1 python3 tools/harness/ui1_session.py 1500 --fullscreen=false --portal_figure out/live1/fig.dump &
# Changes each live PC Settings row in the pause menu and plays on: frame rate, RSS, VRAM and the
# window after each change (live1_stats.py), and shots in out/live1/ (UI3_OUT). Each part fits one
# 10-minute game slot: LIVE1_PART=video (frame rate, filter, window), audio (sound and portal rows and
# 10 changes of each in a row); empty runs both.
UI3_OUT=${UI3_OUT:-out/live1}
. "$(dirname "$0")/ui3_lib.sh"
pc() { focus "'PC Settings'" ddown && open_text "PC Settings"; }
group() { { focus "'focus_text': '$1'" ddown || focus "'focus_text': '$1'" dup; } && open_text "$1"; }
unpause() { for k in 1 2 3 4 5 6; do state | grep -q "Game Paused" && break; press b 2; done; press start 3; }
settings_again() {
  i=0; until state | grep -q "Game Paused"; do i=$((i+1)); [ $i -gt 4 ] && break; press start 3; done
  focus "UI_Paused_Options" dright || focus "UI_Paused_Options" dleft; open Options_PlayMenu_Title; pc; }
stats() { echo "$1: $($S 'exec tools/harness/live1_stats.py' | tail -1)"; }
# row <group> <row text> <key> <count> [more]: sets a row from play and goes back to play.
row() {
  settings_again; group "$1"; [ -n "$5" ] && { focus "More" ddown; open_text "$1 2"; }
  focus "$2" ddown; i=0; while [ $i -lt "$4" ]; do press "$3" 1; i=$((i+1)); done
  shot "menu_$(echo "$2" | tr ' ' _)_$3$4"; unpause
}
mkdir -p out/ui1/shots
pause_settings; unpause; press a 3; $S "sleep 5" >/dev/null
stats before; shot gp_before
if [ "${LIVE1_PART:-video}" = video ]; then
row Display "FPS limit" dright 1; $S "sleep 3" >/dev/null; stats fps60
row Display "FPS limit" dright 5; $S "sleep 3" >/dev/null; stats fps240
row Display "FPS limit" dleft 6; $S "sleep 3" >/dev/null; stats fps30
shot gp_aniso16
row Graphics "Filtering" dleft 4; $S "sleep 2" >/dev/null; shot gp_aniso_off; stats aniso_off
row Graphics "Filtering" dright 4; $S "sleep 2" >/dev/null; shot gp_aniso16_again; stats aniso16
row Display "Window size" dright 2 more; $S "sleep 2" >/dev/null; stats win1080; shot gp_win1080
row Display "Full screen" dright 1 more; $S "sleep 2" >/dev/null; stats full_on; shot gp_full_on
row Display "Full screen" dleft 1 more; $S "sleep 2" >/dev/null; stats full_off
row Display "Window size" dleft 1 more; $S "sleep 2" >/dev/null; stats win720; shot gp_win720
fi
if [ "${LIVE1_PART:-audio}" = audio ]; then
row "Sound and portal" "Surround" dright 1; stats stereo
row "Sound and portal" "Surround" dleft 1; stats surround_auto
row "Sound and portal" "Portal volume" dleft 2; stats vol50
row "Sound and portal" "Portal sound" dright 1; stats portal_sound_off
row "Sound and portal" "Portal sound" dleft 1; stats portal_sound_on
row "Sound and portal" "Portal" dright 1; $S "sleep 3" >/dev/null; stats portal_virtual; shot gp_portal_virtual
row "Sound and portal" "Portal" dleft 1; $S "sleep 3" >/dev/null; stats portal_both; shot gp_portal_both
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
press a 3; $S "sleep 10" >/dev/null; stats after; shot gp_after
$S end >/dev/null
