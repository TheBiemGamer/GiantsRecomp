#!/bin/sh
# Usage: uw1_resize.sh <binary> <out_prefix> <start_w> <start_h> <new_w> <new_h>
# Starts the game headless at one window size, resizes the window after the 45 s shot, and
# saves frames at 20, 45 and 60 s as <out_prefix>_<time>.ppm.
set -e
bin=$1 prefix=$2 w=$3 h=$4 nw=$5 nh=$6
cd "$(dirname "$0")/../.."
rm -f "${prefix}"_*.ppm
exec flock "$XDG_RUNTIME_DIR/giants-recomp.lock" \
  systemd-run --user --scope -q -p MemoryMax=8G \
  env SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH="$(dirname "$bin"):thirdparty/rexglue-sdk/out/linux-amd64" \
  gamescope --backend headless -W "$w" -H "$h" -- sh -c '
    "$1" --audio_mute --harness_shots "20:$2_20.ppm,45:$2_45.ppm,60:$2_60.ppm" --harness_exit 63 &
    python3 -I tools/harness/uw1_resize.py "$2_45.ppm" "$3" "$4"
    wait' sh "$bin" "$prefix" "$nw" "$nh"
