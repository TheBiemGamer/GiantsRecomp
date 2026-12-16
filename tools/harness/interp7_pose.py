#!/usr/bin/env python3
"""INTERP7: how evenly the player's skeleton pose changes per drawn frame, from INTERP_POSE log lines.
interp7_pose.py <mode dir>... [--last N]   (mode dirs from interp2_shots.py; N defaults to 40)
Per frame d = mean bone move in the model since the last frame (mm). Prints mean d, CV (stdev / mean),
still = share of frames with d under 15 % of the mean, max / mean, and jitter = mean |d[i] - (d[i-1] + d[i+1]) / 2|
over the mean (frame-to-frame unevenness; slow changes of animation speed do not count). 30 Hz poses at 120 FPS
move on one frame in four (still about 0.75, jitter about 2); smooth poses move every frame (still 0, low jitter)."""
import os, statistics, sys

args, last = sys.argv[1:], 40
if "--last" in args:
    i = args.index("--last"); last = int(args[i + 1]); del args[i:i + 2]
for d in args:
    rows = [dict(p.split("=", 1) for p in l.split("INTERP_POSE", 1)[1].split())
            for l in open(os.path.join(d, "game.log"), errors="replace") if "INTERP_POSE " in l][-last:]
    ds = [float(r["d"]) for r in rows]
    if len(ds) < 4 or not statistics.mean(ds):
        print(d, "no pose rows"); continue
    m = statistics.mean(ds)
    jit = statistics.mean(abs(ds[i] - (ds[i - 1] + ds[i + 1]) / 2) for i in range(1, len(ds) - 1)) / m
    print(f"{d}: frames {len(ds)} mean {m:.3f} mm  CV {statistics.pstdev(ds) / m:.2f}  jitter {jit:.2f}  "
          f"still {sum(x < 0.15 * m for x in ds) / len(ds):.2f}  max/mean {max(ds) / m:.2f}  "
          f"blended {sum(r['blended'] == 'true' for r in rows)}/{len(rows)}")
    print("  d:", " ".join(f"{x:.2f}" for x in ds))
