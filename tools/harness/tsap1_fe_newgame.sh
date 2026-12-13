#!/bin/sh
# Front end to a new game on a fresh save, through the harness socket: tsap1_fe_newgame.sh <out-dir> [game options...]
# Needs out/fe/rom (rom/ with startLevel="Title" in alchemy.xml). Shots: title, difficulty menu, 10 s and 20 s after accepting.
set -e
cd "$(dirname "$0")/../.."
out=$1; shift
rm -rf "$out/ud"; mkdir -p "$out/ud"; rm -f "$out/fe.sock"
tools/harness/tsap1_run.sh "$out/run.log" --game_data_root out/fe/rom --user_data_root "$PWD/$out/ud" \
  --log_file="$PWD/$out/game.log" --harness_socket "$out/fe.sock" --harness_exit 300 "$@" &
S="python3 tools/harness/tsap1_sock.py $out/fe.sock"
until [ -S "$out/fe.sock" ]; do sleep 2; done
frame() { $S status | sed 's/.*"frame":\([0-9]*\).*/\1/'; }
until [ "$(frame)" -ge 2100 ]; do sleep 2; done
$S shot "$PWD/$out/title.ppm" 480 >/dev/null
for i in 1 2 3 4; do $S input a 6 >/dev/null; sleep 6; done
$S shot "$PWD/$out/difficulty.ppm" 480 >/dev/null
$S input a 6 >/dev/null
echo "accept $(frame)"
sleep 10; $S shot "$PWD/$out/after10.ppm" 480 >/dev/null; echo "10s $(frame)"
sleep 10; $S shot "$PWD/$out/after20.ppm" 480 >/dev/null; echo "20s $(frame)"
$S quit >/dev/null
wait
