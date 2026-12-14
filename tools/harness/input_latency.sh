#!/bin/sh
# Runs input_latency.py against Level 213 gameplay at one frame rate.
# Usage: tools/harness/input_latency.sh <figure.dump> <out-dir> <fps> [button ...]
# Waits 80 game seconds (80 x fps guest frames) for gameplay. Counts guest frames, so it is a functional run.
# Each run gets its own save folder, seeded from ~/.local/share/giantsrecomp.
set -e
cd "$(dirname "$0")/../.."
fig=$1 out=$2 fps=$3
shift 3
mkdir -p "$out"
cp "$fig" "$out/figure.dump"
sock="$out/harness.sock"
rm -f "$sock"
rm -rf "$out/userdata"; cp -a "$HOME/.local/share/giantsrecomp" "$out/userdata"
python3 tools/harness/input_latency.py "$sock" "$out" $((fps * 80)) "$@" > "$out/latency.txt" 2>&1 &
tools/harness/gamelock.sh systemd-run --user --scope -q -p MemoryMax=8G \
  env SDL_VIDEODRIVER=x11 LD_LIBRARY_PATH=thirdparty/rexglue-sdk/out/linux-amd64:out/build/rel \
  gamescope --backend headless -W 1280 -H 720 -- out/build/rel/giantsrecompiled --audio_mute --physical_input=false --portal_mode=software --user_data_root="$out/userdata" \
  --portal_figure="$out/figure.dump" --harness_socket="$sock" --frame_rate_limit="$fps" \
  --resolution_scale=1 --harness_fps="$fps" --harness_exit=200 > "$out/log.txt" 2>&1 || true
wait
cat "$out/latency.txt"
