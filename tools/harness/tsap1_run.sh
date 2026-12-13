#!/bin/sh
# Runs the game headless and muted under the machine-wide game lock: tsap1_run.sh <log> [game options...]
set -e
cd "$(dirname "$0")/../.."
log="$1"; shift
mkdir -p "$(dirname "$log")"
LD_LIBRARY_PATH=thirdparty/rexglue-sdk/out/linux-amd64 SDL_VIDEODRIVER=x11 \
  flock "$XDG_RUNTIME_DIR/giants-recomp.lock" timeout 590 \
  gamescope --backend headless -W 1280 -H 720 -- \
  ./out/build/rel/giantsrecompiled --audio_mute "$@" > "$log" 2>&1 || true
