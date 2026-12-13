#!/bin/sh
# Timed runs for LOAD2: LOAD1's direct and front-end paths with LOAD1's presses (before) and with
# the faster presses (after: Y skips the Level 213 intro, A skips FMV01), plus FMV01 A-press checks.
# Usage: tools/harness/load2_batch.sh <warm cache folder> <runs> [out folder]
# A run whose folder already has threads.json is skipped, so the batch can resume.
set -e
cd "$(dirname "$0")/../.."
warm=$1; n=$2; out=${3:-out/load2/batch}
move="57:up:180:8:117,61:right:120:8:117"
fe="1:a:3:0.5:16.5,19:start:3,25:back:3:3:40,50:a:3:1:70,75:up:180:8:135,79:right:120:8:135"
direct_fast="6:y:3,$move"
fe_fast="1:a:3:0.5:16.5,19:a:3,26:y:3,30:a:3:1:50,75:up:180:8:135,79:right:120:8:135"
run() {
  name=$1; shift
  [ -f "$out/$name/threads.json" ] && return 0
  python3 tools/harness/load1_run.py --out "$out/$name" --cache "$warm" --shot-every 0.5 "$@"
}
run fmv-a-noshots --front-end --seconds 80 --shot-every 0 --press "1:a:3:0.5:16.5,19:a:3" --extra=--movie_skip_with_a=false
run fmv-a-shots --front-end --seconds 80 --shot-every 1 --press "1:a:3:0.5:16.5,19:a:3" --extra=--movie_skip_with_a=false
for i in $(seq 1 "$n"); do
  run direct-before-$i --seconds 125 --press "$move"
  run direct-after-$i --seconds 125 --press "$direct_fast"
  run fe-before-$i --front-end --seconds 140 --press "$fe"
  run fe-after-$i --front-end --seconds 140 --press "$fe_fast"
done
echo BATCH_DONE
