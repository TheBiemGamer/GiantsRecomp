#!/bin/sh
# Level 213 idle frames in lockstep: two runs with the game's own depth-of-field shader, one with
# the ambient occlusion override at strength 0 (must match the game's) and one with it on.
#   gfx5_ao_check.sh [out-dir]   (default out/gfx5), then compare.py --dirs on the run folders.
set -u
cd "$(dirname "$0")/../.."
O="${1:-out/gfx5}"
mkdir -p "$O"
cap() {
  n="$1"; shift
  chrt -i 0 nice -n 19 python3 tools/harness/capture.py --script= --frames 2250,3000,3750,4500 --out "$O/$n" "$@" > "$O/$n.log" 2>&1
  echo "$n rc=$?"
}
cap cap_off1
cap cap_off2
cap cap_ao0 --extra "--ambient_occlusion=true --debug_pixel_constant_override=1ABE8431B29F3C7A:1:3=0"
cap cap_ao1 --extra "--ambient_occlusion=true"
