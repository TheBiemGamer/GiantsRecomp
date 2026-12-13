#!/bin/sh
# Timed boot runs for LOAD1: direct Level 213 boot and the front-end path, cold and warm shader cache.
# Usage: tools/harness/load1_batch.sh <warm cache folder> <runs> [out folder]
# A run whose folder already has threads.json (written at the end) is skipped, so the batch can resume.
set -e
cd "$(dirname "$0")/../.."
warm=$1; n=$2; out=${3:-out/load1/batch}
move="57:up:180:8:117,61:right:120:8:117"
fe="1:a:3:0.5:16.5,19:start:3,25:back:3:3:40,50:a:3:1:70,75:up:180:8:135,79:right:120:8:135"
run() {
  name=$1; shift
  [ -f "$out/$name/threads.json" ] && return 0
  python3 tools/harness/load1_run.py --out "$out/$name" --shot-every 0.5 "$@"
}
for i in $(seq 1 "$n"); do
  run direct-cold-$i --cache $out/cache-direct-cold-$i --cold-cache --seconds 125 --press "$move"
  run direct-warm-$i --cache "$warm" --seconds 125 --press "$move"
  run fe-cold-$i --front-end --cache $out/cache-fe-cold-$i --cold-cache --seconds 140 --press "$fe"
  run fe-warm-$i --front-end --cache "$warm" --seconds 140 --press "$fe"
done
echo BATCH_DONE
