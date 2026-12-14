#!/bin/sh
# Fresh save, front end to gameplay with a figure on the portal, logging every file event in the save folder:
#   save1_fe.sh <out-dir> <seconds> [game options...]   (needs out/fe/rom; SAVE1_SEED=<dir> copies a save folder in first;
#   SAVE1_KILL="DELETE Save_Slot_1.xsg" kills the game at that file event; SAVE1_ROM=rom boots Level 213 instead of the title)
# Presses A every 5 s; shots every 20 s. Writes <out>/events.log (save1_watch.py), game.log, shots.
set -e
cd "$(dirname "$0")/../.."
out=$1; secs=$2; shift 2
rm -rf "$out"; mkdir -p "$out/ud/figures"
[ -n "$SAVE1_SEED" ] && cp -a "$SAVE1_SEED/." "$out/ud/"
[ -f "$out/ud/figures/spyro.dump" ] || cp ../GiantsRecomp-coord/out/figure.src.dump "$out/ud/figures/spyro.dump"
python3 tools/harness/save1_watch.py "$PWD/$out/ud" "$out/events.log" $SAVE1_KILL & W=$!
tools/harness/tsap1_run.sh "$out/run.log" --game_data_root "${SAVE1_ROM:-out/fe/rom}" --user_data_root "$PWD/$out/ud" \
  --log_file="$PWD/$out/game.log" --harness_socket "$out/fe.sock" --harness_exit "$secs" \
  --portal_mode software --portal_figure "$PWD/$out/ud/figures/spyro.dump" "$@" &
S="python3 tools/harness/tsap1_sock.py $out/fe.sock"
until [ -S "$out/fe.sock" ]; do sleep 1; done
t=0
while [ -S "$out/fe.sock" ] && [ $t -lt "$secs" ]; do
  [ $((t % 20)) -eq 0 ] && $S shot "$PWD/$out/t$t.ppm" 360 >/dev/null 2>&1
  [ $t -ge 20 ] && $S input a 6 >/dev/null 2>&1
  sleep 5; t=$((t + 5))
done
wait %2 2>/dev/null || true
kill $W
