#!/bin/sh
# Usage: uw1_shots.sh <binary> <width> <height> <out_prefix> <times> [game options...]
# Runs the game headless at a window size and saves a frame at each game time (seconds, comma list)
# as <out_prefix>_<time>.ppm (the game's frame) and <out_prefix>_<time>_win.png (the presented
# window, from gamescope). Holds a functional game slot (gamelock.sh) for the run.
# With UW1_RESIZE=<time>:<w>x<h>, resizes the game window after the frame at that time.
set -e
if [ "$1" = --inside-gamescope ]; then
  bin=$2 prefix=$3 times=$4
  shift 4
  case $prefix in /*) out=$prefix ;; *) out=$PWD/$prefix ;; esac
  "$bin" "$@" &
  game=$!
  if [ -n "$UW1_RESIZE" ]; then
    size=${UW1_RESIZE#*:}
    python3 -I "$(dirname "$0")/uw1_resize.py" "${prefix}_${UW1_RESIZE%%:*}.ppm" "${size%x*}" "${size#*x}" &
  fi
  for t in $(echo "$times" | tr ',' ' '); do
    while [ ! -f "${prefix}_$t.ppm" ] && kill -0 "$game" 2>/dev/null; do sleep 0.1; done
    [ -f "${prefix}_$t.ppm" ] && gamescopectl screenshot "${out}_${t}_win.png" >/dev/null
  done
  wait "$game"
  exit
fi
bin=$1 w=$2 h=$3 prefix=$4 times=$5
shift 5
# A real portal on this machine must not join a test run: software portal unless the options name a mode.
case " $* " in *" --portal_mode"*) ;; *) set -- "$@" --portal_mode=software ;; esac
self="$(cd "$(dirname "$0")" && pwd)/$(basename "$0")"
cd "$(dirname "$0")/../.."
rm -f "${prefix}"_*.ppm "${prefix}"_*_win.png
shots=""
last=0
for t in $(echo "$times" | tr ',' ' '); do
  shots="${shots:+$shots,}$t:${prefix}_$t.ppm"
  last=$t
done
exec tools/harness/gamelock.sh \
  systemd-run --user --scope -q -p MemoryMax=8G \
  env SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH="$(dirname "$bin"):thirdparty/rexglue-sdk/out/linux-amd64" \
  gamescope --backend headless -W "$w" -H "$h" -- \
  "$self" --inside-gamescope "$bin" "$prefix" "$times" \
  --audio_mute --physical_input=false --harness_shots "$shots" --harness_exit $((last + 3)) "$@"
