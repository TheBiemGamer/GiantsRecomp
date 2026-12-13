#!/bin/sh
# Usage: uw1_resize.sh <binary> <out_prefix> <start_w> <start_h> <new_w> <new_h> [game options...]
# Runs the game windowed at start_w x start_h inside a new_w x new_h (or larger) gamescope output,
# resizes the window after the 45 s frame, and saves frames at 20, 45 and 60 s like uw1_shots.sh.
bin=$1 prefix=$2 w=$3 h=$4 nw=$5 nh=$6
shift 6
[ "$nw" -gt "$w" ] && ow=$nw || ow=$w
[ "$nh" -gt "$h" ] && oh=$nh || oh=$h
UW1_RESIZE="45:${nw}x$nh" exec "$(dirname "$0")/uw1_shots.sh" "$bin" "$ow" "$oh" "$prefix" 20,45,60 \
  --fullscreen=false --window_width "$w" --window_height "$h" "$@"
