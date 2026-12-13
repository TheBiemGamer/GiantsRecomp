#!/bin/sh
# Usage: uw1_shots.sh <binary> <width> <height> <out_prefix> <times> [game options...]
# Runs the game headless at a window size and saves a frame at each game time (seconds, comma list)
# as <out_prefix>_<time>.ppm. Holds the machine-wide game lock for the run.
set -e
bin=$1 w=$2 h=$3 prefix=$4 times=$5
shift 5
cd "$(dirname "$0")/../.."
shots=""
last=0
for t in $(echo "$times" | tr ',' ' '); do
  shots="${shots:+$shots,}$t:${prefix}_$t.ppm"
  last=$t
done
exec flock "$XDG_RUNTIME_DIR/giants-recomp.lock" \
  systemd-run --user --scope -q -p MemoryMax=8G \
  env SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH="$(dirname "$bin"):thirdparty/rexglue-sdk/out/linux-amd64" \
  gamescope --backend headless -W "$w" -H "$h" -- \
  "$bin" --audio_mute --harness_shots "$shots" --harness_exit $((last + 3)) "$@"
