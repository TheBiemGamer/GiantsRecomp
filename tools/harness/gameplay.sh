#!/bin/sh
# Level 213 regression run: boots with a figure on the portal, waits 72 s, then walks and attacks
# for 180 s (walk_attack.txt), saving frames every 15 harness seconds into <out-dir>.
# Usage: tools/harness/gameplay.sh <figure.dump> <out-dir> [game options...]
# The game writes to the figure, so each run gets a fresh copy of it.
set -e
here=$(cd "$(dirname "$0")" && pwd)
fig=$1 out=$2
shift 2
mkdir -p "$out"
cp "$fig" "$out/figure.dump"
shots=$(for s in 20 40 60 75 90 105 120 135 150 165 180 195 210 225 240 252; do
  printf "%s:%s/s%03d.ppm," "$s" "$out" "$s"; done)
"$here/run.sh" --portal_figure "$out/figure.dump" --harness_script "$(cat "$here/walk_attack.txt")" \
  --harness_shots "$shots" --harness_exit 254 "$@" > "$out/log.txt" 2>&1
echo "exit $?"
grep -cE "invalid or unregistered|FATAL|Segmentation|Aborted" "$out/log.txt" || true
