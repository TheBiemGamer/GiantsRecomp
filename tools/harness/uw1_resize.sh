#!/bin/sh
# Usage: uw1_resize.sh <binary> <out_prefix> <start_w> <start_h> <new_w> <new_h>
# Starts the game headless at one window size, resizes the window after the 45 s frame, and
# saves frames at 20, 45 and 60 s, as uw1_shots.sh does.
UW1_RESIZE="45:$5x$6" exec "$(dirname "$0")/uw1_shots.sh" "$1" "$3" "$4" "$2" 20,45,60
