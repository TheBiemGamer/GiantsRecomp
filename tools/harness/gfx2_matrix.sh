#!/bin/sh
# Captures the same idle Level 213 frames under the four 3D resolution set-ups at one window size:
# A console 1x, B console 2x, C native 1x, D native 2x (resolution_scale). Writes <out>/<A..D>/.
# Usage: gfx2_matrix.sh WxH out-dir [configs, default "A B C D"] [frames, default 4500,4650]
set -e
size=$1 out=$2 configs=${3:-A B C D} frames=${4:-4500,4650}
here=$(dirname "$0")
for c in $configs; do
  case $c in
    A) opts="--scene_resolution=console --resolution_scale=1" ;;
    B) opts="--scene_resolution=console --resolution_scale=2" ;;
    C) opts="--scene_resolution=native --resolution_scale=1" ;;
    D) opts="--scene_resolution=native --resolution_scale=2" ;;
  esac
  mkdir -p "$out/logs"
  python3 "$here/capture.py" --out "$out/$c" --size "$size" --frames "$frames" --script= \
    --extra "$opts --log_file=$(realpath "$out")/logs/$c.log" | tail -1 | cut -c1-120
  grep -h "Scene size:\|EDRAM tiles" "$out/logs/$c.log" | head -2
done
