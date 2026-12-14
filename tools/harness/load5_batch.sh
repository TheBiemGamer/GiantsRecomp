#!/bin/sh
# LOAD5 timing batch: direct level loads, an in-game Chapter Select reload and a new game from the
# title, with the game's own LZMA decoder (guest) and the native one (native), interleaved per rep.
# Each rep and variant is one timing hold of about 5 minutes (gamelock.sh --timing).
# Usage: tools/harness/load5_batch.sh <reps> [out folder] [binary]
# Rep 0 warms the shader cache and is not counted. A run folder with threads.json is skipped.
set -e
cd "$(dirname "$0")/../.."
reps=$1; out=${2:-out/load5/batch}; bin=${3:-out/build/rel/giantsrecompiled}
if [ "$4" = "--set" ]; then
  v=$5; i=$6; x=--native_decompress=true
  [ "$v" = guest ] && x=--native_decompress=false
  run() {
    name=$1; shift
    [ -f "$out/$name/threads.json" ] && return 0
    GAME_SLOT_HELD=1 python3 tools/harness/load5_run.py --bin "$bin" --out "$out/$name" --cache "$out/cache" "$@" > /dev/null
  }
  for L in Level_213_Tutotial Level_Hub_2_Stage_1 Level_208_Ice Arena_Challenge_200_001; do
    run direct-$L-$v-$i --level $L --seconds 20 --extra=$x
  done
  run chapter-$v-$i --flow chapter --seconds 95 --extra=$x
  run newgame-$v-$i --front-end --flow new_game --seconds 60 --extra="$x --skip_opening_movie=true"
  exit 0
fi
for i in $(seq 0 "$reps"); do
  for v in guest native; do
    tools/harness/gamelock.sh --timing "$0" "$reps" "$out" "$bin" --set "$v" "$i"
  done
done
echo BATCH_DONE
