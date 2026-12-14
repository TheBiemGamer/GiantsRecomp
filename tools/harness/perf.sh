#!/bin/sh
# Level 213 frame times: the walk_attack.txt run with no frame cap, measured for 60 s from guest
# frame 2250 (75 harness seconds, in gameplay). Writes <out-dir>/frametimes.csv and log.txt.
# Usage: tools/harness/perf.sh <figure.dump> <out-dir> [game options...]
set -e
here=$(cd "$(dirname "$0")" && pwd)
fig=$1 out=$(realpath -m "$2")
shift 2
mkdir -p "$out"
cp "$fig" "$out/figure.dump"
rm -f "$out/ctl.sock"
# Uncapped the guest outruns the 257 s script, so the walk/attack part repeats to cover 60 s.
cycle=$(sed 's/^none:72,//; s/,none:5$//' "$here/walk_attack.txt")
script="none:72"
for i in 1 2 3 4 5 6; do script="$script,$cycle"; done
# frame_rate_limit 1000 is the cvar's maximum; 0 would cap the guest at 30 Hz.
GIANTS_TIMING=1 "$here/run.sh" --portal_figure "$out/figure.dump" --harness_script "$script" \
  --harness_socket "$out/ctl.sock" --harness_exit 3000 --frame_rate_limit 1000 "$@" \
  > "$out/log.txt" 2>&1 &
python3 "$here/frametimes.py" "$out/ctl.sock" 2250 60 "$out/frametimes.csv"
wait
