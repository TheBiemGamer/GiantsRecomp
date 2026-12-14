#!/bin/sh
# Alternating off/on timing runs, one lock hold each (gfx_run.py takes the exclusive lock).
cd "$(dirname "$0")/../.."
W=$(cat tools/harness/gfx1_walk.txt)
for r in 1 2; do for m in off on; do
  python3 tools/harness/gfx_run.py --label t_${m}_r$r --scale 2 --out 2560x1440 --seconds 331 \
    "--script=$W" --shots 329:end --skip-frames 8500 --end-frame 9800 --timeout 900 \
    --build out/build/rel --figure out/figure.src.dump --outroot out/gfx4 "--extra=--ssao_probe=$m"
done; done
